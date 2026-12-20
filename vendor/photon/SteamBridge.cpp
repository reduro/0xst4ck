// ============================================================================
// SteamBridge.exe — Transparent UDP proxy + Steam P2P tunnel
//
// Sits between the game and LuxonCore as a transparent UDP proxy.
//
// Architecture:
//   Game <-> SteamBridge (5058/5055/5056) <-> LuxonCore (15058/15055/15056)
//                  or (if joining)
//   Game <-> SteamBridge (5058/5055/5056) <-P2P-> Host SteamBridge <-> Host LuxonCore
// ============================================================================

#include "SteamBridge.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <atomic>
#include <mutex>
#include <mmsystem.h>

// Forward-declare the Mono thread attach helper; implemented in
// vendor/natives/src/mono_thread_guard.cpp and linked into the fused
// ClemtoutHook.dll build only. The standalone SteamBridge.exe runs in its own
// process (loader.rs fallback) so no Unity Mono runtime is in scope — the call
// is compiled out there.
#ifdef CLEMTOUT_FUSED_BUILD
namespace clemtout { void attach_current_thread_to_mono_if_present(); }
#endif

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")

// ============================================================================
// Port mapping
// ============================================================================
static uint16_t GAME_PORTS[]  = { 5058,  5055,  5056  };
static const uint16_t LUXON_PORTS[] = { 15058, 15055, 15056 };
static const int NUM_PORTS = 3;

// ============================================================================
// Logging
// ============================================================================
static void Log(const char* fmt, ...) {
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    printf("[SteamBridge] %s\n", buf);
    fflush(stdout);

    FILE* f = nullptr;
    fopen_s(&f, "C:\\Users\\Public\\SteamBridge_log.txt", "a");
    if (f) {
        fprintf(f, "[SteamBridge] %s\n", buf);
        fclose(f);
    }
}

// ============================================================================
// Dynamic Steam API
// ============================================================================
static HMODULE g_hSteam = nullptr;

typedef bool  (*fn_Init_t)();
typedef void  (*fn_Shutdown_t)();
typedef void  (*fn_RunCallbacks_t)();
typedef void* (*fn_Accessor_t)();

static struct {
    fn_Init_t         Init;
    fn_Shutdown_t     Shutdown;
    fn_RunCallbacks_t RunCallbacks;
    fn_Accessor_t     User;
    fn_Accessor_t     Networking;
    fn_Accessor_t     Matchmaking;
    fn_Accessor_t     Utils;
} API = {};

static void* g_pUser        = nullptr;
static void* g_pNetworking  = nullptr;
static void* g_pMatchmaking = nullptr;
static void* g_pUtils       = nullptr;

typedef uint64_t (*fn_GetSteamID_t)(void* self);
typedef bool (*fn_SendP2PPacket_t)(void*, uint64_t, const void*, uint32_t, int, int);
typedef bool (*fn_IsP2PPacketAvailable_t)(void*, uint32_t*, int);
typedef bool (*fn_ReadP2PPacket_t)(void*, void*, uint32_t, uint32_t*, uint64_t*, int);
typedef bool (*fn_AcceptP2PSession_t)(void*, uint64_t);
typedef bool (*fn_CloseP2PSession_t)(void*, uint64_t);
typedef uint64_t (*fn_MM_CreateLobby_t)(void*, int, int);
typedef uint64_t (*fn_MM_RequestLobbyList_t)(void*);
typedef void (*fn_MM_AddStringFilter_t)(void*, const char*, const char*, int);
typedef uint64_t (*fn_MM_GetLobbyByIndex_t)(void*, int);
typedef uint64_t (*fn_MM_GetLobbyOwner_t)(void*, uint64_t);
typedef uint64_t (*fn_MM_JoinLobby_t)(void*, uint64_t);
typedef const char* (*fn_MM_GetLobbyData_t)(void*, uint64_t, const char*);
typedef void (*fn_MM_AddDistanceFilter_t)(void*, int);
typedef bool (*fn_MM_SetLobbyData_t)(void*, uint64_t, const char*, const char*);
typedef void (*fn_MM_LeaveLobby_t)(void*, uint64_t);
typedef bool (*fn_IsAPICallCompleted_t)(void*, uint64_t, bool*);
typedef bool (*fn_GetAPICallResult_t)(void*, uint64_t, void*, int, int, bool*);
typedef void (*fn_RegisterCallback_t)(void*, int);

static struct {
    fn_GetSteamID_t           User_GetSteamID;
    fn_SendP2PPacket_t        P2P_Send;
    fn_IsP2PPacketAvailable_t P2P_IsAvailable;
    fn_ReadP2PPacket_t        P2P_Read;
    fn_AcceptP2PSession_t     P2P_Accept;
    fn_CloseP2PSession_t      P2P_Close;
    fn_RegisterCallback_t     RegisterCallback;
    fn_MM_CreateLobby_t       MM_CreateLobby;
    fn_MM_JoinLobby_t         MM_JoinLobby;
    fn_MM_RequestLobbyList_t  MM_RequestLobbyList;
    fn_MM_AddStringFilter_t   MM_AddStringFilter;
    fn_MM_AddDistanceFilter_t MM_AddDistanceFilter;
    fn_MM_GetLobbyByIndex_t   MM_GetLobbyByIndex;
    fn_MM_GetLobbyOwner_t     MM_GetLobbyOwner;
    fn_MM_GetLobbyData_t      MM_GetLobbyData;
    fn_MM_SetLobbyData_t      MM_SetLobbyData;
    fn_MM_LeaveLobby_t        MM_LeaveLobby;
    fn_IsAPICallCompleted_t   Utils_IsCallCompleted;
    fn_GetAPICallResult_t     Utils_GetCallResult;
} Flat = {};

// ============================================================================
// P2P callbacks
// ============================================================================
struct P2PSessionRequest_t { uint64_t m_steamIDRemote; };
struct P2PSessionConnectFail_t { uint64_t m_steamIDRemote; uint8_t m_eP2PSessionError; };

class P2PRequestCallback {
public:
    virtual void Run(void* p) {
        auto* req = (P2PSessionRequest_t*)p;
        if (Flat.P2P_Accept && g_pNetworking) {
            Flat.P2P_Accept(g_pNetworking, req->m_steamIDRemote);
            Log("P2P session accepted from %llu", req->m_steamIDRemote);
        }
    }
    virtual void Run(void*, bool, uint64_t) {}
    virtual int GetCallbackSizeBytes() { return sizeof(P2PSessionRequest_t); }
    uint8_t m_nCallbackFlags = 0;
    int m_iCallback = 1202;
};

class P2PFailCallback {
public:
    virtual void Run(void* p) {
        auto* info = (P2PSessionConnectFail_t*)p;
        Log("P2P FAILED with %llu error=%d", info->m_steamIDRemote, (int)info->m_eP2PSessionError);
    }
    virtual void Run(void*, bool, uint64_t) {}
    virtual int GetCallbackSizeBytes() { return sizeof(P2PSessionConnectFail_t); }
    uint8_t m_nCallbackFlags = 0;
    int m_iCallback = 1203;
};

static void SwitchToJoinMode(uint64_t targetHost, uint64_t targetLobby);

struct GameLobbyJoinRequested_t {
    uint64_t m_steamIDLobby;
    uint64_t m_steamIDFriend;
};

class LobbyJoinRequestCallback {
public:
    virtual void Run(void* p) {
        auto* req = (GameLobbyJoinRequested_t*)p;
        Log("GameLobbyJoinRequested callback: friend=%llu lobby=0x%llX",
            (unsigned long long)req->m_steamIDFriend, (unsigned long long)req->m_steamIDLobby);
        if (req->m_steamIDFriend) {
            SwitchToJoinMode(req->m_steamIDFriend, req->m_steamIDLobby);
        }
    }
    virtual void Run(void*, bool, uint64_t) {}
    virtual int GetCallbackSizeBytes() { return sizeof(GameLobbyJoinRequested_t); }
    uint8_t m_nCallbackFlags = 0;
    int m_iCallback = 333;
};

static P2PRequestCallback       g_p2pRequestCb;
static P2PFailCallback          g_p2pFailCb;
static LobbyJoinRequestCallback g_lobbyJoinReqCb;

// ============================================================================
// In-process mode state (when linked into ClemtoutHook.dll)
// ============================================================================
static std::atomic<bool> g_inprocMode{false};
static std::atomic<bool> g_inprocStop{false};
static std::string       g_runtimeRoot;

static std::string BridgeReadyPath() {
    if (g_runtimeRoot.empty()) return "bridge_ready.txt";
    std::string p = g_runtimeRoot;
    if (p.back() != '\\' && p.back() != '/') p.push_back('\\');
    p += "bridge_ready.txt";
    return p;
}

// ============================================================================
// Load steam_api64.dll
// ============================================================================
static bool LoadSteam() {
    const bool inproc = g_inprocMode.load();
    if (inproc) {
        // In-process: never change CWD, never overwrite steam_appid.txt, and never
        // LoadLibrary a second steam_api64.dll or call SteamAPI_Init() ahead of the game.
        // Wait for the game itself to load and initialize steam_api64.dll, then reuse it.
        typedef int32_t (*fn_GetHandle_t)();
        for (int i = 0; i < 300 && !g_inprocStop.load(); ++i) {
            HMODULE h = GetModuleHandleA("steam_api64.dll");
            if (!h) h = GetModuleHandleA("steam_api.dll");
            if (h) {
                auto getUser = (fn_GetHandle_t)GetProcAddress(h, "SteamAPI_GetHSteamUser");
                auto getPipe = (fn_GetHandle_t)GetProcAddress(h, "SteamAPI_GetHSteamPipe");
                if (getUser && getPipe && getUser() != 0 && getPipe() != 0) {
                    g_hSteam = h;
                    break;
                }
            }
            Sleep(100);
        }
        if (!g_hSteam) {
            Log("ERROR: timed out waiting for game to initialize steam_api64.dll");
            return false;
        }
        char modPath[MAX_PATH] = {};
        GetModuleFileNameA(g_hSteam, modPath, MAX_PATH);
        Log("Attached to game's initialized steam_api64.dll: %s", modPath);
    } else {
        FILE* f = fopen("steam_appid.txt", "w");
        if (f) { fprintf(f, "480"); fclose(f); }

        g_hSteam = LoadLibraryA("steam_api64.dll");
        if (!g_hSteam) { Log("ERROR: steam_api64.dll not found"); return false; }
    }

    API.Init         = (fn_Init_t)GetProcAddress(g_hSteam, "SteamAPI_Init");
    API.Shutdown     = (fn_Shutdown_t)GetProcAddress(g_hSteam, "SteamAPI_Shutdown");
    API.RunCallbacks = (fn_RunCallbacks_t)GetProcAddress(g_hSteam, "SteamAPI_RunCallbacks");

    typedef int (*fn_InitFlat_t)(char*);
    fn_InitFlat_t initFlat = nullptr;
    if (!API.Init)
        initFlat = (fn_InitFlat_t)GetProcAddress(g_hSteam, "SteamAPI_InitFlat");

    const char* userNames[] = { "SteamAPI_SteamUser_v023", "SteamAPI_SteamUser_v021",
                                "SteamAPI_SteamUser_v020", "SteamUser", nullptr };
    for (int i = 0; userNames[i] && !API.User; i++)
        API.User = (fn_Accessor_t)GetProcAddress(g_hSteam, userNames[i]);

    const char* netNames[] = { "SteamAPI_SteamNetworking_v006", "SteamAPI_SteamNetworking_v005",
                               "SteamNetworking", nullptr };
    for (int i = 0; netNames[i] && !API.Networking; i++)
        API.Networking = (fn_Accessor_t)GetProcAddress(g_hSteam, netNames[i]);

    const char* mmNames[] = { "SteamAPI_SteamMatchmaking_v009", "SteamMatchmaking", nullptr };
    for (int i = 0; mmNames[i] && !API.Matchmaking; i++)
        API.Matchmaking = (fn_Accessor_t)GetProcAddress(g_hSteam, mmNames[i]);

    const char* utNames[] = { "SteamAPI_SteamUtils_v010", "SteamAPI_SteamUtils_v009",
                              "SteamUtils", nullptr };
    for (int i = 0; utNames[i] && !API.Utils; i++)
        API.Utils = (fn_Accessor_t)GetProcAddress(g_hSteam, utNames[i]);

    if (!inproc) {
        if ((!API.Init && !initFlat) || !API.RunCallbacks) {
            Log("ERROR: missing core Steam API exports");
            return false;
        }

        bool initOk = false;
        if (API.Init) {
            initOk = API.Init();
        } else {
            char errMsg[1024] = {};
            initOk = (initFlat(errMsg) == 0);
            if (!initOk) Log("InitFlat error: %s", errMsg);
        }
        if (!initOk) { Log("ERROR: SteamAPI_Init failed"); return false; }
    }

    if (API.User) g_pUser = API.User();
    if (API.Networking) g_pNetworking = API.Networking();
    if (API.Matchmaking) g_pMatchmaking = API.Matchmaking();
    if (API.Utils) g_pUtils = API.Utils();

    // Fallback for older steam_api.dll / steam_api64.dll builds that only export
    // SteamInternal_FindOrCreateUserInterface instead of versioned accessors.
    if (!g_pNetworking || !g_pMatchmaking || !g_pUser || !g_pUtils) {
        typedef int32_t (*fn_GetHSteamUser_t)();
        typedef void* (*fn_FindUserIface_t)(int32_t hUser, const char* version);
        auto getUserH = (fn_GetHSteamUser_t)GetProcAddress(g_hSteam, "SteamAPI_GetHSteamUser");
        auto findIface = (fn_FindUserIface_t)GetProcAddress(g_hSteam, "SteamInternal_FindOrCreateUserInterface");
        if (getUserH && findIface) {
            int32_t hUser = getUserH();
            if (hUser != 0) {
                if (!g_pUser) {
                    for (const char* v : { "SteamUser023", "SteamUser021", "SteamUser020", "SteamUser019", "SteamUser018" }) {
                        g_pUser = findIface(hUser, v);
                        if (g_pUser) break;
                    }
                }
                if (!g_pNetworking) {
                    for (const char* v : { "SteamNetworking006", "SteamNetworking005" }) {
                        g_pNetworking = findIface(hUser, v);
                        if (g_pNetworking) break;
                    }
                }
                if (!g_pMatchmaking) {
                    for (const char* v : { "SteamMatchmaking009", "SteamMatchmaking008" }) {
                        g_pMatchmaking = findIface(hUser, v);
                        if (g_pMatchmaking) break;
                    }
                }
                if (!g_pUtils) {
                    for (const char* v : { "SteamUtils010", "SteamUtils009", "SteamUtils008" }) {
                        g_pUtils = findIface(hUser, v);
                        if (g_pUtils) break;
                    }
                }
            }
        }
    }

    if (!g_pNetworking) { Log("ERROR: ISteamNetworking not available"); return false; }

    #define RESOLVE(field, name) Flat.field = (decltype(Flat.field))GetProcAddress(g_hSteam, name)
    RESOLVE(User_GetSteamID,       "SteamAPI_ISteamUser_GetSteamID");
    RESOLVE(P2P_Send,              "SteamAPI_ISteamNetworking_SendP2PPacket");
    RESOLVE(P2P_IsAvailable,       "SteamAPI_ISteamNetworking_IsP2PPacketAvailable");
    RESOLVE(P2P_Read,              "SteamAPI_ISteamNetworking_ReadP2PPacket");
    RESOLVE(P2P_Accept,            "SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser");
    RESOLVE(P2P_Close,             "SteamAPI_ISteamNetworking_CloseP2PSessionWithUser");
    RESOLVE(RegisterCallback,      "SteamAPI_RegisterCallback");
    RESOLVE(MM_CreateLobby,        "SteamAPI_ISteamMatchmaking_CreateLobby");
    RESOLVE(MM_JoinLobby,          "SteamAPI_ISteamMatchmaking_JoinLobby");
    RESOLVE(MM_RequestLobbyList,   "SteamAPI_ISteamMatchmaking_RequestLobbyList");
    RESOLVE(MM_AddStringFilter,    "SteamAPI_ISteamMatchmaking_AddRequestLobbyListStringFilter");
    RESOLVE(MM_AddDistanceFilter,  "SteamAPI_ISteamMatchmaking_AddRequestLobbyListDistanceFilter");
    RESOLVE(MM_GetLobbyByIndex,    "SteamAPI_ISteamMatchmaking_GetLobbyByIndex");
    RESOLVE(MM_GetLobbyOwner,      "SteamAPI_ISteamMatchmaking_GetLobbyOwner");
    RESOLVE(MM_GetLobbyData,       "SteamAPI_ISteamMatchmaking_GetLobbyData");
    RESOLVE(MM_SetLobbyData,       "SteamAPI_ISteamMatchmaking_SetLobbyData");
    RESOLVE(MM_LeaveLobby,         "SteamAPI_ISteamMatchmaking_LeaveLobby");
    RESOLVE(Utils_IsCallCompleted, "SteamAPI_ISteamUtils_IsAPICallCompleted");
    RESOLVE(Utils_GetCallResult,   "SteamAPI_ISteamUtils_GetAPICallResult");
    #undef RESOLVE

    if (!Flat.P2P_Send || !Flat.P2P_Read) {
        Log("ERROR: ISteamNetworking P2P not available");
        return false;
    }

    if (g_pUser && Flat.User_GetSteamID)
        Log("Local SteamID: %llu", Flat.User_GetSteamID(g_pUser));

    if (Flat.RegisterCallback) {
        Flat.RegisterCallback(&g_p2pRequestCb, 1202);
        Flat.RegisterCallback(&g_p2pFailCb, 1203);
        Flat.RegisterCallback(&g_lobbyJoinReqCb, 333);
    }

    return true;
}

// ============================================================================
// Async API call helper
// ============================================================================
static bool WaitForCall(uint64_t hCall, void* pResult, int resultSize,
                        int callbackID, int timeoutMs) {
    if (!hCall || !g_pUtils || !Flat.Utils_IsCallCompleted || !Flat.Utils_GetCallResult)
        return false;
    auto start = GetTickCount64();
    while (GetTickCount64() - start < (uint64_t)timeoutMs) {
        if (!g_inprocMode.load() && API.RunCallbacks) API.RunCallbacks();
        bool failed = false;
        if (Flat.Utils_IsCallCompleted(g_pUtils, hCall, &failed)) {
            if (failed) return false;
            bool failed2 = false;
            return Flat.Utils_GetCallResult(g_pUtils, hCall, pResult,
                                            resultSize, callbackID, &failed2) && !failed2;
        }
        Sleep(10);
    }
    return false;
}

// ============================================================================
// Lobby management
// ============================================================================
static uint64_t g_lobbyID = 0;

static void WriteBridgeLobbyFile(uint64_t lobbyId, bool isHost, uint64_t hostSteamId) {
    FILE* f = nullptr;
    fopen_s(&f, "C:\\Users\\Public\\bridge_lobby.txt", "w");
    if (!f) return;
    fprintf(f, "LOBBY=0x%016llX\n", (unsigned long long)lobbyId);
    fprintf(f, "ROLE=%s\n", isHost ? "HOST" : "JOIN");
    if (hostSteamId) fprintf(f, "HOST_STEAMID=%llu\n", (unsigned long long)hostSteamId);
    fclose(f);
}

static bool CreateHostLobby() {
    if (!g_pMatchmaking || !Flat.MM_CreateLobby) return false;

    uint64_t hCall = Flat.MM_CreateLobby(g_pMatchmaking, 2 /*public*/, 8);
    struct { int m_eResult; uint64_t m_ulSteamIDLobby; } result = {};
    if (!WaitForCall(hCall, &result, sizeof(result), 513, 3000)) {
        Log("Lobby creation timeout");
        return false;
    }
    if (result.m_eResult != 1) {
        Log("Lobby creation failed (result=%d)", result.m_eResult);
        return false;
    }
    g_lobbyID = result.m_ulSteamIDLobby;
    uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
    if (Flat.MM_SetLobbyData) {
        Flat.MM_SetLobbyData(g_pMatchmaking, g_lobbyID, "SteamBridge", "1");
        char hostIdStr[32];
        sprintf_s(hostIdStr, "%llu", myID);
        Flat.MM_SetLobbyData(g_pMatchmaking, g_lobbyID, "HostSteamID", hostIdStr);
    }
    Log("Lobby created: %llu (0x%016llX)",
        (unsigned long long)g_lobbyID, (unsigned long long)g_lobbyID);
    WriteBridgeLobbyFile(g_lobbyID, /*isHost*/ true, myID);
    return true;
}

// ============================================================================
// State
// ============================================================================
static std::atomic<bool> g_running{false};
static std::atomic<bool> g_isHost{true};
static bool g_forcedHost = false;
static uint64_t g_hostSteamID = 0;

static SOCKET g_proxySock[3] = { INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET };
static sockaddr_in g_gameAddr[3] = {};
static std::atomic<bool> g_hasGameAddr[3] = { false, false, false };
static std::map<uint16_t, sockaddr_in> g_joinerAddrs[3];

// Optional local UDP P2P simulation sockets (--udp-p2p <myPort>:<peerPort>) for verification
static SOCKET g_simP2PSock[3] = { INVALID_SOCKET, INVALID_SOCKET, INVALID_SOCKET };
static uint16_t g_simPeerBasePort = 0;

// ============================================================================
// UDP helpers
// ============================================================================
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

static void ConfigureUdpSocket(SOCKET s) {
    if (s == INVALID_SOCKET) return;
    DWORD dwBytesReturned = 0;
    BOOL bNewBehavior = FALSE;
    WSAIoctl(s, SIO_UDP_CONNRESET, &bNewBehavior, sizeof(bNewBehavior), NULL, 0, &dwBytesReturned, NULL, NULL);

    int bufSize = 1024 * 1024;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char*)&bufSize, sizeof(bufSize));
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char*)&bufSize, sizeof(bufSize));

    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
}

static SOCKET BindUdpLocal(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;

    int excl = 1;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));

    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    if (bind(s, (sockaddr*)&a, sizeof(a)) != 0) {
        Log("ERROR: bind 127.0.0.1:%d failed (err=%d)", port, WSAGetLastError());
        closesocket(s);
        return INVALID_SOCKET;
    }
    ConfigureUdpSocket(s);
    return s;
}

static SOCKET ConnectUdpLocal(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;

    ConfigureUdpSocket(s);

    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port);
    if (connect(s, (sockaddr*)&a, sizeof(a)) != 0) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    return s;
}

// ============================================================================
// P2P send / recv abstraction (supports real Steam P2P and --udp-p2p test mode)
// ============================================================================
static bool P2PSend(uint64_t remoteSteamID, const void* data, uint32_t size, int channel) {
    if (g_simP2PSock[channel] != INVALID_SOCKET && g_simPeerBasePort != 0) {
        sockaddr_in dst = {};
        dst.sin_family = AF_INET;
        dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        dst.sin_port = htons((uint16_t)(g_simPeerBasePort + channel));
        int r = sendto(g_simP2PSock[channel], (const char*)data, (int)size, 0, (sockaddr*)&dst, sizeof(dst));
        return r == (int)size;
    }
    if (!Flat.P2P_Send || !g_pNetworking || !remoteSteamID) return false;
    return Flat.P2P_Send(g_pNetworking, remoteSteamID, data, size, k_EP2PSendReliable, channel);
}

static bool P2PReadNext(int channel, char* buf, uint32_t bufCap, uint32_t* outBytes, uint64_t* outRemoteSteamID) {
    if (g_simP2PSock[channel] != INVALID_SOCKET) {
        sockaddr_in from = {};
        int fromLen = sizeof(from);
        int n = recvfrom(g_simP2PSock[channel], buf, (int)bufCap, 0, (sockaddr*)&from, &fromLen);
        if (n > 0) {
            *outBytes = (uint32_t)n;
            *outRemoteSteamID = 0x110000100000001ULL + ntohs(from.sin_port) - channel;
            if (g_simPeerBasePort == 0) {
                g_simPeerBasePort = (uint16_t)(ntohs(from.sin_port) - channel);
            }
            return true;
        }
        return false;
    }
    if (!Flat.P2P_IsAvailable || !Flat.P2P_Read || !g_pNetworking) return false;
    uint32_t msgSize = 0;
    if (!Flat.P2P_IsAvailable(g_pNetworking, &msgSize, channel)) return false;
    return Flat.P2P_Read(g_pNetworking, buf, bufCap, outBytes, outRemoteSteamID, channel);
}

// ============================================================================
// Host: per-remote-client-socket state (multiplexed by steamID + portIdx + clientPort)
// ============================================================================
struct RemoteClient {
    uint64_t steamID;
    int portIdx;
    uint16_t clientPort;
    SOCKET luxonSock;
    uint64_t lastActiveMs;
};
static std::vector<RemoteClient*> g_remoteClients;

static RemoteClient* GetOrCreateRemoteClient(uint64_t steamID, int portIdx, uint16_t clientPort) {
    for (auto* rc : g_remoteClients) {
        if (rc->steamID == steamID && rc->portIdx == portIdx && rc->clientPort == clientPort) {
            rc->lastActiveMs = GetTickCount64();
            return rc;
        }
    }
    SOCKET s = ConnectUdpLocal(LUXON_PORTS[portIdx]);
    if (s == INVALID_SOCKET) {
        Log("ERROR: failed to connect UDP socket to Luxon port %u for remote %llu clientPort %u",
            (unsigned)LUXON_PORTS[portIdx], (unsigned long long)steamID, (unsigned)clientPort);
        return nullptr;
    }
    auto* rc = new RemoteClient();
    rc->steamID = steamID;
    rc->portIdx = portIdx;
    rc->clientPort = clientPort;
    rc->luxonSock = s;
    rc->lastActiveMs = GetTickCount64();
    g_remoteClients.push_back(rc);
    if (Flat.P2P_Accept && g_pNetworking)
        Flat.P2P_Accept(g_pNetworking, steamID);
    Log("Remote client created: steamID=%llu portIdx=%d (game port %u) clientPort=%u -> Luxon port %u (sock=%llu)",
        (unsigned long long)steamID, portIdx, (unsigned)GAME_PORTS[portIdx],
        (unsigned)clientPort, (unsigned)LUXON_PORTS[portIdx], (unsigned long long)s);
    return rc;
}

// ============================================================================
// Host: per-local-game-client state (Game Realtime, Voice, etc.)
// ============================================================================
struct LocalClient {
    int portIdx;
    uint16_t clientPort; // ntohs(gameAddr.sin_port)
    sockaddr_in gameAddr;
    SOCKET luxonSock;
    uint64_t lastActiveMs;
};
static std::mutex g_localClientsMtx;
static std::vector<LocalClient*> g_localClients;

static LocalClient* GetOrCreateLocalClient(int portIdx, const sockaddr_in& from) {
    uint16_t cport = ntohs(from.sin_port);
    std::lock_guard<std::mutex> lk(g_localClientsMtx);
    for (auto* c : g_localClients) {
        if (c->portIdx == portIdx && c->clientPort == cport) {
            c->gameAddr = from;
            c->lastActiveMs = GetTickCount64();
            return c;
        }
    }
    SOCKET s = ConnectUdpLocal(LUXON_PORTS[portIdx]);
    if (s == INVALID_SOCKET) {
        Log("ERROR: failed to connect UDP socket to Luxon port %u for local client port %u",
            (unsigned)LUXON_PORTS[portIdx], (unsigned)cport);
        return nullptr;
    }
    auto* c = new LocalClient();
    c->portIdx = portIdx;
    c->clientPort = cport;
    c->gameAddr = from;
    c->luxonSock = s;
    c->lastActiveMs = GetTickCount64();
    g_localClients.push_back(c);
    Log("Local client created: portIdx=%d (game port %u) clientPort=%u -> Luxon port %u (sock=%llu)",
        portIdx, (unsigned)GAME_PORTS[portIdx], (unsigned)cport, (unsigned)LUXON_PORTS[portIdx], (unsigned long long)s);
    return c;
}

static void CloseAllLocalClients() {
    std::lock_guard<std::mutex> lk(g_localClientsMtx);
    for (auto* c : g_localClients) {
        if (c->luxonSock != INVALID_SOCKET) closesocket(c->luxonSock);
        delete c;
    }
    g_localClients.clear();
}

static void CloseAllRemoteClients() {
    for (auto* rc : g_remoteClients) {
        if (rc->luxonSock != INVALID_SOCKET) closesocket(rc->luxonSock);
        delete rc;
    }
    g_remoteClients.clear();
}

// ============================================================================
// Signal file for Loader
// ============================================================================
static void WriteReady() {
    std::string path = BridgeReadyPath();
    FILE* f = fopen(path.c_str(), "w");
    if (f) { fprintf(f, "READY\n"); fclose(f); }
}

static void SwitchToJoinMode(uint64_t targetHost, uint64_t targetLobby) {
    uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
    if (myID != 0 && targetHost == myID) {
        Log("Ignoring JOIN command for my own SteamID %llu", targetHost);
        return;
    }
    if (targetHost != 0 && (targetHost != g_hostSteamID || g_isHost)) {
        Log(">>> Bridge dynamic switch to JOIN mode -> Host SteamID: %llu (lobby 0x%llX)",
            targetHost, targetLobby);
        g_isHost = false;
        g_hostSteamID = targetHost;
        if (targetLobby) g_lobbyID = targetLobby;
        WriteBridgeLobbyFile(g_lobbyID, /*isHost*/ false, targetHost);

        CloseAllLocalClients();
        for (int i = 0; i < NUM_PORTS; i++) g_joinerAddrs[i].clear();

        if (Flat.P2P_Accept && g_pNetworking) {
            Flat.P2P_Accept(g_pNetworking, g_hostSteamID);
        }
        char ping[4] = {'P','I','N','G'};
        P2PSend(g_hostSteamID, ping, 4, 0);
        Log("P2P session initiated with host %llu", g_hostSteamID);
    }
}

static void SwitchToHostMode() {
    uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
    if (!g_isHost) {
        Log(">>> Bridge dynamic switch to HOST mode");
        g_isHost = true;
        g_hostSteamID = 0;
        for (int i = 0; i < NUM_PORTS; i++) g_joinerAddrs[i].clear();
        WriteBridgeLobbyFile(g_lobbyID, /*isHost*/ true, myID);
    }
}

// ============================================================================
// Dynamic switch to JOIN/HOST command from Payload
// ============================================================================
static void CheckBridgeCmd() {
    if (g_forcedHost) return;
    FILE* f = nullptr;
    fopen_s(&f, "C:\\Users\\Public\\bridge_cmd.txt", "r");
    if (!f) return;
    char cmd[32] = {};
    uint64_t targetHost = 0;
    uint64_t targetLobby = 0;
    int parsed = fscanf_s(f, "%31s %llu %llu", cmd, (unsigned)sizeof(cmd), &targetHost, &targetLobby);
    fclose(f);

    if (parsed >= 2) {
        if (_stricmp(cmd, "JOIN") == 0) {
            SwitchToJoinMode(targetHost, targetLobby);
        } else if (_stricmp(cmd, "HOST") == 0) {
            SwitchToHostMode();
        }
    }
    // Delete command file AFTER state transition completes so Payload's synchronous wait
    // only unblocks once SteamBridge is ready in the new mode.
    DeleteFileA("C:\\Users\\Public\\bridge_cmd.txt");
}

// ============================================================================
// Main loop
// ============================================================================
static void MainLoop() {
    char buf[65536];

    static int fwdCounts[NUM_PORTS][2] = {}; // [port][0=g->l, 1=l->g]
    auto logPacket = [&](int portIdx, int dir, const char* data, int n) {
        if (fwdCounts[portIdx][dir]++ > 8) return;
        char hex[128] = {}; int off = 0;
        for (int k = 0; k < n && k < 16; k++) off += sprintf_s(hex + off, sizeof(hex)-off, "%02X ", (uint8_t)data[k]);
        Log("fwd %s:%u %s %d bytes: %s",
            dir == 0 ? (g_isHost ? "GAME->LUXON" : "GAME->P2P") : (g_isHost ? "LUXON->GAME" : "P2P->GAME"),
            (unsigned)GAME_PORTS[portIdx], dir == 0 ? ">" : "<", n, hex);
    };

    uint64_t lastPingMs = 0;

    while (g_running) {
        bool didWork = false;

        CheckBridgeCmd();
        if (!g_inprocMode.load() && API.RunCallbacks) API.RunCallbacks();

        // Keep P2P NAT channel warm while in JOIN mode
        if (!g_isHost && g_hostSteamID != 0) {
            uint64_t now = GetTickCount64();
            if (now - lastPingMs > 2000) {
                lastPingMs = now;
                char ping[4] = {'P','I','N','G'};
                P2PSend(g_hostSteamID, ping, 4, 0);
            }
        }

        for (int i = 0; i < NUM_PORTS; i++) {
            if (g_proxySock[i] == INVALID_SOCKET) continue;

            // 1. Game -> Backend (drain up to 64 packets per port per tick)
            for (int drain = 0; drain < 64; drain++) {
                sockaddr_in from = {};
                int fromLen = sizeof(from);
                int n = recvfrom(g_proxySock[i], buf + 4, sizeof(buf) - 4, 0, (sockaddr*)&from, &fromLen);
                if (n <= 0) break;

                didWork = true;
                uint16_t clientPort = ntohs(from.sin_port);
                g_gameAddr[i] = from;
                g_hasGameAddr[i] = true;
                logPacket(i, 0, buf + 4, n);

                if (g_isHost) {
                    auto* c = GetOrCreateLocalClient(i, from);
                    if (c && c->luxonSock != INVALID_SOCKET) {
                        int s = send(c->luxonSock, buf + 4, n, 0);
                        if (s != n) Log("fwd ERR GAME->LUXON:%u send ret=%d wsaerr=%d",
                                        (unsigned)GAME_PORTS[i], s, WSAGetLastError());
                    }
                } else {
                    g_joinerAddrs[i][clientPort] = from;
                    buf[0] = 'S';
                    buf[1] = 'B';
                    buf[2] = (char)(uint8_t)(clientPort >> 8);
                    buf[3] = (char)(uint8_t)(clientPort & 0xFF);
                    if (!P2PSend(g_hostSteamID, buf, (uint32_t)(n + 4), i)) {
                        Log("fwd ERR GAME->P2P:%u P2PSend failed to host %llu",
                            (unsigned)GAME_PORTS[i], (unsigned long long)g_hostSteamID);
                    }
                }
            }

            // 2. LuxonCore -> Local Game (Host only)
            if (g_isHost) {
                for (auto* c : g_localClients) {
                    if (!c || c->portIdx != i || c->luxonSock == INVALID_SOCKET) continue;
                    for (int drain = 0; drain < 64; drain++) {
                        int n = recv(c->luxonSock, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        didWork = true;
                        c->lastActiveMs = GetTickCount64();
                        logPacket(i, 1, buf, n);
                        sendto(g_proxySock[i], buf, n, 0, (sockaddr*)&c->gameAddr, sizeof(c->gameAddr));
                    }
                }

                // 3. LuxonCore -> Remote P2P Joiners (Host only)
                for (auto* rc : g_remoteClients) {
                    if (!rc || rc->portIdx != i || rc->luxonSock == INVALID_SOCKET) continue;
                    for (int drain = 0; drain < 64; drain++) {
                        int n = recv(rc->luxonSock, buf + 4, sizeof(buf) - 4, 0);
                        if (n <= 0) break;
                        didWork = true;
                        rc->lastActiveMs = GetTickCount64();
                        buf[0] = 'S';
                        buf[1] = 'B';
                        buf[2] = (char)(uint8_t)(rc->clientPort >> 8);
                        buf[3] = (char)(uint8_t)(rc->clientPort & 0xFF);
                        P2PSend(rc->steamID, buf, (uint32_t)(n + 4), rc->portIdx);
                    }
                }
            }
        }

        // 4. P2P Receive polling (Host receives from Joiners; Joiner receives from Host)
        for (int ch = 0; ch < NUM_PORTS; ch++) {
            for (int drain = 0; drain < 64; drain++) {
                uint32_t bytesRead = 0;
                uint64_t remoteSteamID = 0;
                if (!P2PReadNext(ch, buf, sizeof(buf), &bytesRead, &remoteSteamID))
                    break;

                didWork = true;
                if (bytesRead == 4 && memcmp(buf, "PING", 4) == 0) {
                    if (Flat.P2P_Accept && g_pNetworking)
                        Flat.P2P_Accept(g_pNetworking, remoteSteamID);
                    char pong[4] = {'P','O','N','G'};
                    P2PSend(remoteSteamID, pong, 4, 0);
                    continue;
                }
                if (bytesRead == 4 && memcmp(buf, "PONG", 4) == 0) {
                    continue;
                }

                uint16_t clientPort = 0;
                const char* payload = buf;
                int payloadLen = (int)bytesRead;
                if (bytesRead > 4 && (uint8_t)buf[0] == 'S' && (uint8_t)buf[1] == 'B') {
                    clientPort = ((uint16_t)(uint8_t)buf[2] << 8) | (uint16_t)(uint8_t)buf[3];
                    payload = buf + 4;
                    payloadLen = (int)bytesRead - 4;
                }

                if (g_isHost) {
                    auto* rc = GetOrCreateRemoteClient(remoteSteamID, ch, clientPort);
                    if (rc && rc->luxonSock != INVALID_SOCKET) {
                        send(rc->luxonSock, payload, payloadLen, 0);
                    }
                } else {
                    logPacket(ch, 1, payload, payloadLen);
                    auto it = g_joinerAddrs[ch].find(clientPort);
                    if (it != g_joinerAddrs[ch].end()) {
                        sendto(g_proxySock[ch], payload, payloadLen, 0,
                               (sockaddr*)&it->second, sizeof(sockaddr_in));
                    } else if (g_hasGameAddr[ch]) {
                        sendto(g_proxySock[ch], payload, payloadLen, 0,
                               (sockaddr*)&g_gameAddr[ch], sizeof(g_gameAddr[ch]));
                    }
                }
            }
        }

        if (!didWork) {
            Sleep(1);
        }
    }
}

// ============================================================================
// Cleanup
// ============================================================================
static void Cleanup() {
    g_running = false;

    if (g_lobbyID && g_pMatchmaking && Flat.MM_LeaveLobby)
        Flat.MM_LeaveLobby(g_pMatchmaking, g_lobbyID);

    if (g_pNetworking && Flat.P2P_Close) {
        if (g_hostSteamID)
            Flat.P2P_Close(g_pNetworking, g_hostSteamID);
        for (auto* rc : g_remoteClients)
            Flat.P2P_Close(g_pNetworking, rc->steamID);
    }

    CloseAllLocalClients();
    CloseAllRemoteClients();

    for (int i = 0; i < NUM_PORTS; i++) {
        if (g_proxySock[i] != INVALID_SOCKET) { closesocket(g_proxySock[i]); g_proxySock[i] = INVALID_SOCKET; }
        if (g_simP2PSock[i] != INVALID_SOCKET) { closesocket(g_simP2PSock[i]); g_simP2PSock[i] = INVALID_SOCKET; }
    }

    DeleteFileA(BridgeReadyPath().c_str());
    if (!g_inprocMode.load() && API.Shutdown) API.Shutdown();
    Log("Shutdown complete");
}

static BOOL WINAPI ConsoleHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_CLOSE_EVENT) { g_running = false; return TRUE; }
    return FALSE;
}

// ============================================================================
// Public API stubs
// ============================================================================
bool SteamBridge_Init(uint16_t) { return LoadSteam(); }
uint64_t SteamBridge_HostLobby() { return 0; }
bool SteamBridge_JoinLobby(uint64_t) { return false; }
void SteamBridge_Tick() {}
void SteamBridge_Shutdown() { Cleanup(); }
bool SteamBridge_IsConnected() { return g_hostSteamID != 0 || !g_remoteClients.empty(); }
uint16_t SteamBridge_GetLocalPort() { return GAME_PORTS[0]; }

// ============================================================================
// Core run — shared by the standalone exe main() and the in-process starter.
// Returns 0 on clean shutdown, 1 on fatal bind failure.
// ============================================================================
static int RunBridge(bool forceHost, uint64_t forceJoinTarget, uint16_t simMyBasePort) {
    timeBeginPeriod(1);

    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    Log("=== SteamBridge — Transparent P2P Proxy ===");

    DeleteFileA("C:\\Users\\Public\\bridge_lobby.txt");
    DeleteFileA("C:\\Users\\Public\\bridge_cmd.txt");
    DeleteFileA("C:\\Users\\Public\\bridge_cmd.tmp");

    if (forceHost) g_forcedHost = true;

    for (int i = 0; i < NUM_PORTS; i++) {
        g_proxySock[i] = BindUdpLocal(GAME_PORTS[i]);
        if (g_proxySock[i] == INVALID_SOCKET) {
            Log("FATAL: cannot bind 127.0.0.1:%d", GAME_PORTS[i]);
            Cleanup();
            return 1;
        }
        if (simMyBasePort != 0) {
            g_simP2PSock[i] = BindUdpLocal((uint16_t)(simMyBasePort + i));
        }
    }
    Log("Proxy bound on %d/%d/%d -> Luxon %d/%d/%d",
        GAME_PORTS[0], GAME_PORTS[1], GAME_PORTS[2],
        LUXON_PORTS[0], LUXON_PORTS[1], LUXON_PORTS[2]);

    WriteReady();

    bool steamOk = false;
    if (simMyBasePort == 0) {
        steamOk = LoadSteam();
        if (!steamOk) {
            Log("WARNING: LoadSteam failed; running in local HOST proxy mode only.");
        }
    }

    if (forceJoinTarget != 0) {
        uint64_t actualHost = forceJoinTarget;
        uint64_t lobbyId = 0;
        if (steamOk && Flat.MM_GetLobbyOwner && g_pMatchmaking) {
            uint64_t owner = Flat.MM_GetLobbyOwner(g_pMatchmaking, forceJoinTarget);
            if (owner != 0) {
                actualHost = owner;
                lobbyId = forceJoinTarget;
                Log("Resolved lobby 0x%llX to host SteamID %llu", lobbyId, actualHost);
            }
            if (Flat.MM_JoinLobby) {
                Flat.MM_JoinLobby(g_pMatchmaking, forceJoinTarget);
            }
        }
        g_isHost = false;
        g_hostSteamID = actualHost;
        if (lobbyId) g_lobbyID = lobbyId;
        Log("Mode: JOIN (forced) -> host %llu", g_hostSteamID);
        WriteBridgeLobbyFile(g_lobbyID ? g_lobbyID : forceJoinTarget, false, g_hostSteamID);
    } else {
        uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
        bool foundFriendHost = false;

        if (steamOk && !g_forcedHost && Flat.MM_RequestLobbyList && g_pMatchmaking) {
            Log("Auto-Discovery: Checking Steam for active host lobbies...");
            if (Flat.MM_AddStringFilter)
                Flat.MM_AddStringFilter(g_pMatchmaking, "SteamBridge", "1", 0);
            if (Flat.MM_AddDistanceFilter)
                Flat.MM_AddDistanceFilter(g_pMatchmaking, 3);

            uint64_t hCall = Flat.MM_RequestLobbyList(g_pMatchmaking);
            struct { uint32_t m_nLobbiesMatching; } listRes = {};
            if (WaitForCall(hCall, &listRes, sizeof(listRes), 510, 1500) && listRes.m_nLobbiesMatching > 0) {
                Log("Auto-Discovery: Found %u candidate SteamBridge lobbies", listRes.m_nLobbiesMatching);
                for (uint32_t li = 0; li < listRes.m_nLobbiesMatching; li++) {
                    uint64_t lId = Flat.MM_GetLobbyByIndex ? Flat.MM_GetLobbyByIndex(g_pMatchmaking, li) : 0;
                    if (!lId) continue;
                    uint64_t owner = Flat.MM_GetLobbyOwner ? Flat.MM_GetLobbyOwner(g_pMatchmaking, lId) : 0;
                    if (owner != 0 && owner != myID) {
                        Log("Auto-Discovery: Found active host %llu (lobby 0x%llX)!", owner, lId);
                        if (Flat.MM_JoinLobby) Flat.MM_JoinLobby(g_pMatchmaking, lId);
                        g_isHost = false;
                        g_hostSteamID = owner;
                        g_lobbyID = lId;
                        foundFriendHost = true;
                        WriteBridgeLobbyFile(g_lobbyID, false, g_hostSteamID);
                        break;
                    }
                }
            }
        }

        if (!foundFriendHost) {
            g_isHost = true;
            Log("Mode: HOST (default)");
            if (steamOk) {
                CreateHostLobby();
            }
            WriteBridgeLobbyFile(g_lobbyID, true, myID);
        }
    }

    Log("Ready.");

    g_running = true;
    MainLoop();

    Cleanup();
    WSACleanup();
    timeEndPeriod(1);
    return 0;
}

// ============================================================================
// In-process API: lets the fused DLL run SteamBridge inside the game's own
// process via a background thread instead of spawning SteamBridge.exe.
// ============================================================================
static std::thread g_bridgeThread;
static std::atomic<bool> g_inprocRunning{false};

bool SteamBridge_StartInProcess(const SteamBridgeInProcessConfig* cfg) {
    if (!cfg || g_inprocRunning.load()) return false;

    g_inprocMode.store(true);
    g_inprocStop.store(false);
    if (cfg->runtime_root && cfg->runtime_root[0]) {
        g_runtimeRoot = cfg->runtime_root;
    } else {
        g_runtimeRoot.clear();
    }
    for (int i = 0; i < NUM_PORTS; i++) {
        if (cfg->game_ports[i] != 0) {
            GAME_PORTS[i] = cfg->game_ports[i];
        }
    }
    if (cfg->sim_peer_base_port != 0) {
        g_simPeerBasePort = cfg->sim_peer_base_port;
    }

    bool  forceHost  = cfg->force_host;
    uint64_t joinTgt = cfg->join_target;
    uint16_t simMy   = cfg->sim_my_base_port;

    g_inprocRunning.store(true);
    g_bridgeThread = std::thread([forceHost, joinTgt, simMy]() {
#ifdef CLEMTOUT_FUSED_BUILD
        // Attach to Mono so Boehm's conservative stack scan doesn't trip over
        // this worker thread — no-op on IL2CPP / native games. Only relevant
        // when running inside the target game process (fused DLL build).
        clemtout::attach_current_thread_to_mono_if_present();
#endif
        RunBridge(forceHost, joinTgt, simMy);
        g_inprocRunning.store(false);
    });
    return true;
}

void SteamBridge_StopInProcess() {
    g_inprocStop.store(true);
    g_running = false;
    if (g_bridgeThread.joinable()) {
        g_bridgeThread.join();
    }
}

// ============================================================================
// main
// ============================================================================
#ifndef STEAMBRIDGE_NO_MAIN
int main(int argc, char* argv[]) {
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    bool     forceHost       = false;
    uint64_t forceJoinTarget = 0;
    uint16_t simMyBasePort   = 0;
    for (int i = 1; i < argc; i++) {
        if (_stricmp(argv[i], "--host") == 0) {
            forceHost = true;
        } else if (_stricmp(argv[i], "--join") == 0 && i + 1 < argc) {
            forceJoinTarget = _strtoui64(argv[++i], nullptr, 0);
        } else if (_stricmp(argv[i], "--game-ports") == 0 && i + 3 < argc) {
            GAME_PORTS[0] = (uint16_t)atoi(argv[++i]);
            GAME_PORTS[1] = (uint16_t)atoi(argv[++i]);
            GAME_PORTS[2] = (uint16_t)atoi(argv[++i]);
        } else if (_stricmp(argv[i], "--udp-p2p") == 0 && i + 2 < argc) {
            simMyBasePort     = (uint16_t)atoi(argv[++i]);
            g_simPeerBasePort = (uint16_t)atoi(argv[++i]);
        }
    }

    return RunBridge(forceHost, forceJoinTarget, simMyBasePort);
}
#endif // STEAMBRIDGE_NO_MAIN
