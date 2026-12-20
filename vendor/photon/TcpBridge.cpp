#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <vector>
#include <atomic>
#include <cstdint>
#include <cstdio>

#pragma comment(lib, "Ws2_32.lib")

void LogMain(const char* msg);

// Use raw winsock calls (bypassing hooks) for bridge I/O.
// We load them directly from ws2_32.dll to avoid recursion through our own hooks.
typedef int (WSAAPI *RawSend_t)(SOCKET, const char*, int, int);
typedef int (WSAAPI *RawRecv_t)(SOCKET, char*, int, int);
typedef int (WSAAPI *RawConnect_t)(SOCKET, const struct sockaddr*, int);

static RawSend_t   pRawSend   = nullptr;
static RawRecv_t   pRawRecv   = nullptr;
static RawConnect_t pRawConnect = nullptr;

static void InitRawWinsock() {
    HMODULE h = GetModuleHandleA("ws2_32.dll");
    if (!h) h = LoadLibraryA("ws2_32.dll");
    if (!h) return;
    // Get the actual (potentially hooked) addresses — but since we call these
    // from within the DLL before hooks are installed on the listen/bridge sockets,
    // the IAT jump targets are the real functions (MinHook patches the function
    // prologues, so GetProcAddress still returns the hooked entry point).
    // Instead, use the saved originals from the hook setup.
    // For now, just mark them; Payload.cpp sets them after hook install.
    pRawSend = (RawSend_t)GetProcAddress(h, "send");
    pRawRecv = (RawRecv_t)GetProcAddress(h, "recv");
    pRawConnect = (RawConnect_t)GetProcAddress(h, "connect");
}

// These get set by Payload.cpp after hooks are installed, so we use the trampolines
extern "C" {
    extern RawSend_t   g_bridge_original_send;
    extern RawRecv_t   g_bridge_original_recv;
    extern RawConnect_t g_bridge_original_connect;
}

static int BridgeSend(SOCKET s, const char* buf, int len, int flags) {
    if (g_bridge_original_send) return g_bridge_original_send(s, buf, len, flags);
    if (pRawSend) return pRawSend(s, buf, len, flags);
    return send(s, buf, len, flags);
}

static int BridgeRecv(SOCKET s, char* buf, int len, int flags) {
    if (g_bridge_original_recv) return g_bridge_original_recv(s, buf, len, flags);
    if (pRawRecv) return pRawRecv(s, buf, len, flags);
    return recv(s, buf, len, flags);
}

static int BridgeConnect(SOCKET s, const struct sockaddr* name, int namelen) {
    if (g_bridge_original_connect) return g_bridge_original_connect(s, name, namelen);
    if (pRawConnect) return pRawConnect(s, name, namelen);
    return connect(s, name, namelen);
}

static volatile LONG g_bridgeRunning = 0;
static HANDLE g_listenThreadHandles[3] = {NULL, NULL, NULL};
static SOCKET g_listenSocks[3] = {INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET};
static const uint16_t kPorts[] = {5058, 5055, 5056};

static bool RecvExact(SOCKET s, uint8_t* buf, int len) {
    int got = 0;
    while (got < len) {
        int r = BridgeRecv(s, (char*)buf + got, len - got, 0);
        if (r <= 0) return false;
        got += r;
    }
    return true;
}

// Parse one ENet packet from the TCP stream.
// Returns the total packet size, or 0 on error.
// The caller must have at least 4 bytes available to peek at the header.
static int ParseEnetPacketFromStream(SOCKET tcpSock, std::vector<uint8_t>& packet) {
    // Read the 12-byte ENet packet header:
    // [peer_id:2] [type:1] [cmd_count:1] [sent_time:4] [challenge:4]
    uint8_t hdr[12];
    if (!RecvExact(tcpSock, hdr, 12)) return 0;

    uint8_t type = hdr[2];
    uint8_t cmdCount = hdr[3];

    // Start building the packet
    packet.clear();
    packet.insert(packet.end(), hdr, hdr + 12);

    // If CRC mode (0xCC), read 4 extra bytes for CRC
    if (type == 0xCC) {
        uint8_t crc[4];
        if (!RecvExact(tcpSock, crc, 4)) return 0;
        packet.insert(packet.end(), crc, crc + 4);
    }

    // Read each command
    for (uint8_t i = 0; i < cmdCount; i++) {
        // Command header: [type:1][channel:1][flags:1][reserved:1][length:4][reliable_seq:4]
        uint8_t cmdHdr[12];
        if (!RecvExact(tcpSock, cmdHdr, 12)) return 0;

        uint32_t cmdLen = ((uint32_t)cmdHdr[4] << 24) | ((uint32_t)cmdHdr[5] << 16) |
                          ((uint32_t)cmdHdr[6] << 8)  | (uint32_t)cmdHdr[7];

        if (cmdLen < 12 || cmdLen > 65536) return 0;

        packet.insert(packet.end(), cmdHdr, cmdHdr + 12);

        // Read remaining command payload
        uint32_t payloadLen = cmdLen - 12;
        if (payloadLen > 0) {
            size_t prevSize = packet.size();
            packet.resize(prevSize + payloadLen);
            if (!RecvExact(tcpSock, packet.data() + prevSize, (int)payloadLen)) return 0;
        }
    }

    return (int)packet.size();
}

struct BridgeParams { SOCKET tcpSock; uint16_t port; };

// Bridge one TCP connection to LuxonCore's UDP port
static DWORD WINAPI BridgeConnectionThread(LPVOID param) {
    BridgeParams* bp = (BridgeParams*)param;
    SOCKET tcpSock = bp->tcpSock;
    uint16_t port = bp->port;
    delete bp;

    char msg[128];
    sprintf_s(msg, "[TCP-BRIDGE] New connection on port %u", port);
    LogMain(msg);

    // Create UDP socket to LuxonCore
    SOCKET udpSock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udpSock == INVALID_SOCKET) {
        LogMain("[TCP-BRIDGE] Failed to create UDP socket");
        closesocket(tcpSock);
        return 0;
    }

    // Set up LuxonCore address
    sockaddr_in luxonAddr = {};
    luxonAddr.sin_family = AF_INET;
    luxonAddr.sin_port = htons(port);
    luxonAddr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    // "Connect" the UDP socket so we can use send/recv instead of sendto/recvfrom
    if (BridgeConnect(udpSock, (sockaddr*)&luxonAddr, sizeof(luxonAddr)) != 0) {
        LogMain("[TCP-BRIDGE] Failed to connect UDP socket to LuxonCore");
        closesocket(udpSock);
        closesocket(tcpSock);
        return 0;
    }

    // Set UDP recv timeout (100ms) for the polling loop
    DWORD timeout = 100;
    setsockopt(udpSock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));

    // Set TCP recv timeout (100ms)
    setsockopt(tcpSock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeout, sizeof(timeout));

    // Disable Nagle for low latency
    int one = 1;
    setsockopt(tcpSock, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof(one));

    sprintf_s(msg, "[TCP-BRIDGE] Bridge active on port %u (tcp=%llu, udp=%llu)",
              port, (unsigned long long)tcpSock, (unsigned long long)udpSock);
    LogMain(msg);

    static volatile LONG pktLogCount = 0;

    // Use select() to multiplex TCP and UDP reads
    while (g_bridgeRunning) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(tcpSock, &readSet);
        FD_SET(udpSock, &readSet);

        timeval tv = {0, 50000}; // 50ms
        int sel = select(0, &readSet, nullptr, nullptr, &tv);
        if (sel < 0) break;
        if (sel == 0) continue;

        // TCP → UDP: read ENet packets from TCP, forward as UDP datagrams
        if (FD_ISSET(tcpSock, &readSet)) {
            std::vector<uint8_t> packet;
            int pktSize = ParseEnetPacketFromStream(tcpSock, packet);
            if (pktSize <= 0) {
                sprintf_s(msg, "[TCP-BRIDGE] TCP read failed on port %u, closing", port);
                LogMain(msg);
                break;
            }

            int sent = BridgeSend(udpSock, (const char*)packet.data(), pktSize, 0);
            if (sent != pktSize) {
                sprintf_s(msg, "[TCP-BRIDGE] UDP send failed on port %u (sent=%d, expected=%d, err=%d)",
                          port, sent, pktSize, WSAGetLastError());
                LogMain(msg);
                break;
            }

            if (InterlockedCompareExchange(&pktLogCount, 0, 0) < 30) {
                sprintf_s(msg, "[TCP-BRIDGE] TCP->UDP port=%u %d bytes", port, pktSize);
                LogMain(msg);
                InterlockedIncrement(&pktLogCount);
            }
        }

        // UDP → TCP: read datagrams from LuxonCore, forward over TCP
        if (FD_ISSET(udpSock, &readSet)) {
            uint8_t buf[4096];
            int recvd = BridgeRecv(udpSock, (char*)buf, sizeof(buf), 0);
            if (recvd <= 0) {
                if (WSAGetLastError() == WSAETIMEDOUT || WSAGetLastError() == WSAEWOULDBLOCK)
                    continue;
                sprintf_s(msg, "[TCP-BRIDGE] UDP recv failed on port %u, closing", port);
                LogMain(msg);
                break;
            }

            // Send the raw ENet datagram over TCP
            int sent = 0;
            while (sent < recvd) {
                int r = BridgeSend(tcpSock, (const char*)buf + sent, recvd - sent, 0);
                if (r <= 0) {
                    sprintf_s(msg, "[TCP-BRIDGE] TCP send failed on port %u", port);
                    LogMain(msg);
                    goto done;
                }
                sent += r;
            }

            if (InterlockedCompareExchange(&pktLogCount, 0, 0) < 30) {
                sprintf_s(msg, "[TCP-BRIDGE] UDP->TCP port=%u %d bytes", port, recvd);
                LogMain(msg);
                InterlockedIncrement(&pktLogCount);
            }
        }
    }

done:
    sprintf_s(msg, "[TCP-BRIDGE] Closing bridge on port %u", port);
    LogMain(msg);
    closesocket(udpSock);
    closesocket(tcpSock);
    return 0;
}

struct ListenParams { uint16_t port; int idx; };

static DWORD WINAPI ListenThread(LPVOID param) {
    ListenParams* lp = (ListenParams*)param;
    uint16_t port = lp->port;
    int idx = lp->idx;
    delete lp;

    char msg[128];
    sprintf_s(msg, "[TCP-BRIDGE] ListenThread started for port %u", port);
    LogMain(msg);

    WSADATA wsaData;
    int wsaErr = WSAStartup(MAKEWORD(2, 2), &wsaData);
    if (wsaErr != 0) {
        sprintf_s(msg, "[TCP-BRIDGE] WSAStartup failed for port %u (err=%d)", port, wsaErr);
        LogMain(msg);
        return 0;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        sprintf_s(msg, "[TCP-BRIDGE] socket() failed for port %u (err=%d)", port, WSAGetLastError());
        LogMain(msg);
        return 0;
    }

    int reuse = 1;
    setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(listenSock, (sockaddr*)&addr, sizeof(addr)) != 0) {
        sprintf_s(msg, "[TCP-BRIDGE] bind failed on port %u (err=%d)", port, WSAGetLastError());
        LogMain(msg);
        closesocket(listenSock);
        return 0;
    }

    if (listen(listenSock, 4) != 0) {
        sprintf_s(msg, "[TCP-BRIDGE] listen() failed on port %u (err=%d)", port, WSAGetLastError());
        LogMain(msg);
        closesocket(listenSock);
        return 0;
    }

    g_listenSocks[idx] = listenSock;
    sprintf_s(msg, "[TCP-BRIDGE] Listening on TCP 127.0.0.1:%u", port);
    LogMain(msg);

    while (g_bridgeRunning) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listenSock, &readSet);
        timeval tv = {1, 0};
        int sel = select(0, &readSet, nullptr, nullptr, &tv);
        if (sel <= 0) continue;

        SOCKET clientSock = accept(listenSock, nullptr, nullptr);
        if (clientSock == INVALID_SOCKET) continue;

        BridgeParams* bp = new BridgeParams{clientSock, port};
        HANDLE hThread = CreateThread(nullptr, 0, BridgeConnectionThread, bp, 0, nullptr);
        if (hThread) CloseHandle(hThread);
        else { delete bp; closesocket(clientSock); }
    }

    closesocket(listenSock);
    g_listenSocks[idx] = INVALID_SOCKET;
    return 0;
}

void TcpBridge_Start() {
    if (InterlockedCompareExchange(&g_bridgeRunning, 1, 0) != 0) return;

    InitRawWinsock();
    LogMain("[TCP-BRIDGE] Starting TCP-to-ENet bridge on ports 5058, 5055, 5056");

    for (int i = 0; i < 3; i++) {
        ListenParams* lp = new ListenParams{kPorts[i], i};
        g_listenThreadHandles[i] = CreateThread(nullptr, 0, ListenThread, lp, 0, nullptr);
        if (!g_listenThreadHandles[i]) {
            char msg[128];
            sprintf_s(msg, "[TCP-BRIDGE] CreateThread failed for port %u (err=%lu)", kPorts[i], GetLastError());
            LogMain(msg);
            delete lp;
        }
    }
}

void TcpBridge_Stop() {
    if (InterlockedCompareExchange(&g_bridgeRunning, 0, 1) != 1) return;

    LogMain("[TCP-BRIDGE] Stopping TCP bridge");

    for (int i = 0; i < 3; i++) {
        if (g_listenSocks[i] != INVALID_SOCKET)
            closesocket(g_listenSocks[i]);
    }

    for (int i = 0; i < 3; i++) {
        if (g_listenThreadHandles[i]) {
            WaitForSingleObject(g_listenThreadHandles[i], 5000);
            CloseHandle(g_listenThreadHandles[i]);
            g_listenThreadHandles[i] = NULL;
        }
    }
}
