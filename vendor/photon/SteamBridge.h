#pragma once
#include <cstdint>
#include <winsock2.h>
#include <windows.h>

// ============================================================================
// Minimal Steamworks type definitions for dynamic loading.
// We only need: SteamAPI_Init, Matchmaking (lobby), NetworkingSockets (P2P).
// Everything is loaded from steam_api64.dll at runtime.
// ============================================================================

typedef uint32_t AppId_t;
typedef uint64_t CSteamID_uint64;
typedef uint32_t HSteamListenSocket;
typedef uint32_t HSteamNetConnection;
typedef uint32_t HSteamNetPollGroup;
typedef int      SteamNetworkingMessage_t; // forward — we define the real struct below

static constexpr uint32_t k_HSteamListenSocket_Invalid = 0;
static constexpr uint32_t k_HSteamNetConnection_Invalid = 0;

// Lobby types
enum ELobbyType {
    k_ELobbyTypePrivate     = 0,
    k_ELobbyTypeFriendsOnly = 1,
    k_ELobbyTypePublic      = 2,
    k_ELobbyTypeInvisible   = 3,
};

// P2P send type (SteamNetworkingSockets uses a different API, but kept for reference)
enum EP2PSend {
    k_EP2PSendUnreliable           = 0,
    k_EP2PSendUnreliableNoDelay    = 1,
    k_EP2PSendReliable             = 2,
    k_EP2PSendReliableWithBuffering= 3,
};

// Connection state
enum ESteamNetworkingConnectionState {
    k_ESteamNetworkingConnectionState_None              = 0,
    k_ESteamNetworkingConnectionState_Connecting         = 1,
    k_ESteamNetworkingConnectionState_FindingRoute       = 2,
    k_ESteamNetworkingConnectionState_Connected          = 3,
    k_ESteamNetworkingConnectionState_ClosedByPeer       = 4,
    k_ESteamNetworkingConnectionState_ProblemDetectedLocally = 5,
};

// SteamNetworkingIdentity — pack(1) matches Valve SDK
#pragma pack(push, 1)
struct SteamNetworkingIdentity {
    int m_eType;        // 1 = SteamID
    int m_cbSize;
    union {
        uint64_t m_steamID64;
        char m_genericBytes[128]; // k_cchMaxGenericString
    };

    void SetSteamID64(uint64_t id) {
        memset(this, 0, sizeof(*this));
        m_eType = 1; // k_ESteamNetworkingIdentityType_SteamID
        m_cbSize = 8;
        m_steamID64 = id;
    }
};

struct SteamNetworkingIPAddr {
    union {
        uint8_t  m_ipv6[16];
        struct {
            uint64_t m_8zeros;
            uint16_t m_0000;
            uint16_t m_ffff;
            uint8_t  m_ip[4];
        } m_ipv4;
    };
    uint16_t m_port;

    void Clear() { memset(this, 0, sizeof(*this)); }
    void SetIPv4(uint32_t nIP, uint16_t nPort) {
        Clear();
        m_ipv4.m_8zeros = 0;
        m_ipv4.m_0000 = 0;
        m_ipv4.m_ffff = 0xFFFF;
        m_ipv4.m_ip[0] = (uint8_t)(nIP >> 24);
        m_ipv4.m_ip[1] = (uint8_t)(nIP >> 16);
        m_ipv4.m_ip[2] = (uint8_t)(nIP >> 8);
        m_ipv4.m_ip[3] = (uint8_t)(nIP);
        m_port = nPort;
    }
};
#pragma pack(pop)

// Remaining structs use standard alignment (NOT pack 1) — matches Valve SDK
struct SteamNetConnectionInfo_t {
    SteamNetworkingIdentity m_identityRemote;
    int64_t                 m_nUserData;
    HSteamListenSocket      m_hListenSocket;
    SteamNetworkingIPAddr   m_addrRemote;
    uint16_t                m_pad1;
    uint32_t                m_idPOPRemote;
    uint32_t                m_idPOPRelay;
    ESteamNetworkingConnectionState m_eState;
    int                     m_eEndReason;
    char                    m_szEndDebug[128];
    char                    m_szConnectionDescription[128];
    int                     m_nFlags;
    uint32_t                m_reserved[63];
};

struct SteamNetConnectionRealTimeStatus_t {
    ESteamNetworkingConnectionState m_eState;
    int    m_nPing;
    float  m_flConnectionQualityLocal;
    float  m_flConnectionQualityRemote;
    float  m_flOutPacketsPerSec;
    float  m_flOutBytesPerSec;
    float  m_flInPacketsPerSec;
    float  m_flInBytesPerSec;
    int    m_nSendRateBytesPerSecond;
    int    m_cbPendingUnreliable;
    int    m_cbPendingReliable;
    int    m_cbSentUnackedReliable;
    int64_t m_usecQueueTime;
    char   m_reserved[16];
};

// SteamNetworkingMessage — the real layout from Valve SDK
struct SteamNetworkingMessage_Real {
    void*                   m_pData;
    int                     m_cbSize;
    HSteamNetConnection     m_conn;
    SteamNetworkingIdentity m_identityPeer;
    int64_t                 m_nConnUserData;
    int64_t                 m_usecTimeReceived;
    int64_t                 m_nMessageNumber;
    void*                   m_pfnFreeData;       // internal
    void*                   m_pfnRelease;        // Release() function pointer
    int                     m_nChannel;
    int                     m_nFlags;
    int64_t                 m_nUserData;
    uint16_t                m_idxLane;
    uint16_t                _pad1;

    void Release() {
        if (m_pfnRelease) {
            typedef void(*ReleaseFn)(SteamNetworkingMessage_Real*);
            ((ReleaseFn)m_pfnRelease)(this);
        }
    }
};

// ============================================================================
// SteamBridge public API
// ============================================================================

// Initialize SteamBridge. Must be called after SteamAPI_Init (or calls it).
// localPhotonPort: the local LuxonCore WebSocket port (e.g. 7070)
bool SteamBridge_Init(uint16_t localPhotonPort);

// Host: create a Spacewar lobby and start accepting P2P connections.
// Returns a lobby ID that the client can join (displayed to user).
uint64_t SteamBridge_HostLobby();

// Client: join a lobby by ID, connect P2P to host, and start proxying.
bool SteamBridge_JoinLobby(uint64_t lobbyId);

// Pump the bridge — call regularly (every frame or from a thread).
void SteamBridge_Tick();

// Shutdown
void SteamBridge_Shutdown();

// Is the bridge connected and tunneling?
bool SteamBridge_IsConnected();

// Get the local NameServer port (5058 — same as LuxonCore)
uint16_t SteamBridge_GetLocalPort();

// ----------------------------------------------------------------------------
// In-process variant: the fused DLL calls this from a background thread
// instead of spawning SteamBridge.exe. The function takes the same options
// the exe reads from argv but as a struct, so the caller never has to encode
// a command line.
// ----------------------------------------------------------------------------
struct SteamBridgeInProcessConfig {
    bool     force_host;            // --host
    uint64_t join_target;           // --join <id>; 0 = none
    uint16_t game_ports[3];         // --game-ports a b c; 0s = defaults
    uint16_t sim_my_base_port;      // --udp-p2p a b; 0 = disabled
    uint16_t sim_peer_base_port;
    // Optional directory where SteamBridge should drop bridge_ready.txt and
    // load steam_api64.dll from. Leave null to use the current working dir.
    const char* runtime_root;
};

// Starts the bridge in a detached worker thread. Returns true on successful
// socket binding + thread start, false on fatal bind failure.
bool SteamBridge_StartInProcess(const SteamBridgeInProcessConfig* cfg);

// Signal the worker to exit and join it. Safe no-op if never started.
void SteamBridge_StopInProcess();
