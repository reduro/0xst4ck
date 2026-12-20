#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iostream>
#include <thread>
#include <string>
#include <cstring>
#include <map>
#include <vector>
#include <deque>
#include <utility>
#include "minhook/include/MinHook.h"

#pragma comment(lib, "Ws2_32.lib")

// Proxy exports removed for Loader.exe injection

uint32_t real_game_appid = 0;
int g_spoofSteam = 1;

// Forward declarations — the real definitions are further down.
void LogMain(const char* msg);
static bool __fastcall hook_PhotonSetAppId(void* self);

// ============================================================
// Lobby-mode runtime state (fed by the mode file the Loader writes).
// ============================================================
//   0 = LIGHT   passthrough CreateLobby to Steam (default fallback)
//   1 = MEDIUM  passthrough + Photon rendezvous emulated separately
//   2 = FULL    synthesize everything (synthetic lobby ID, injected
//               LobbyCreated_t/LobbyEnter_t callbacks, GetLobbyData served
//               locally). Entered either via static detection (Loader scans
//               Assembly-CSharp.dll for SteamNetworkingSockets markers) or
//               runtime probe (first CreateLobby comes back with != k_EResultOK).
int g_lobbyMode = 0;
bool g_lobbyRoleJoin = false;        // true if we were launched with --join
uint64_t g_joinLobbyId = 0;          // provided by --join, as a raw 64-bit handle
uint64_t g_synthLobbyId = 0;         // lobby id we hand to the game (real Spacewar when SteamBridge is live)
uint64_t g_bridgeLobbyId = 0;        // the live Spacewar lobby id SteamBridge published, if any
uint64_t g_bridgeHostSteamId = 0;    // host's real SteamID (from bridge_lobby.txt)
bool g_bridgeIsHost = true;          // we are the host unless the bridge file says otherwise
bool g_photonRedirect = true;        // redirect Photon ports to LuxonCore. Auto-disabled when
                                      // NAMESERVER points off-box (public relay like online-fix.me).
extern char g_photonNameServer[128];
static bool NameServerIsLocal() {
    return strncmp(g_photonNameServer, "127.", 4) == 0 ||
           strncmp(g_photonNameServer, "localhost", 9) == 0;
}

// Read SteamBridge's exported lobby id from bridge_lobby.txt. Polled rather
// than read once, because SteamBridge finishes its CreateHostLobby a beat
// after the game's DLL_PROCESS_ATTACH fires.
static bool ReadBridgeLobbyFile() {
    // Shared public location — SteamBridge writes here from its own CWD
    // (typically ..\build\Release\) while the game runs from its install
    // dir. Keeping it in C:\Users\Public matches the pattern of the other
    // REPO_*_log.txt rendezvous files.
    const char* path = "C:\\Users\\Public\\bridge_lobby.txt";
    FILE* f = nullptr; fopen_s(&f, path, "r");
    if (!f) return false;
    char line[256];
    bool updated = false;
    while (fgets(line, sizeof(line), f)) {
        if (!_strnicmp(line, "LOBBY=", 6)) {
            const char* v = line + 6; while (*v == ' ') v++;
            uint64_t id = _strtoui64(v, nullptr, (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? 16 : 10);
            if (id && id != g_bridgeLobbyId) { g_bridgeLobbyId = id; updated = true; }
        } else if (!_strnicmp(line, "ROLE=JOIN", 9)) {
            g_lobbyRoleJoin = true;
            g_bridgeIsHost = false;
        } else if (!_strnicmp(line, "ROLE=HOST", 9)) {
            g_bridgeIsHost = true;
        } else if (!_strnicmp(line, "HOST_STEAMID=", 13)) {
            g_bridgeHostSteamId = _strtoui64(line + 13, nullptr, 10);
        }
    }
    fclose(f);
    if (updated) {
        char b[160];
        sprintf_s(b, "[LOBBY-BRIDGE] bridge_lobby.txt picked up lobby id 0x%016llX (role=%s)",
                  (unsigned long long)g_bridgeLobbyId, g_lobbyRoleJoin ? "JOIN" : "HOST");
        LogMain(b);
    }
    return g_bridgeLobbyId != 0;
}

// Poller: SteamBridge publishes the lobby id a short moment after it starts.
// Retry every 200ms up to ~15s, then give up (fall back to synthetic id).
static DWORD WINAPI BridgeLobbyPoller(LPVOID) {
    for (int i = 0; i < 75 && !g_bridgeLobbyId; i++) {
        ReadBridgeLobbyFile();
        if (g_bridgeLobbyId) return 0;
        Sleep(200);
    }
    return 0;
}

// Parse Steam's "+connect_lobby <id>" from the process command line.
// Steam puts this there when a friend clicks "Join Game" in the shift+tab
// overlay. Picking it up here makes the whole join flow autonomous: no
// Loader run needed, no mode file, works from a BepInEx/winhttp.dll entry.
static void ParseCommandLineForConnect() {
    const char* cmdline = GetCommandLineA();
    if (!cmdline) return;
    static const char* keys[] = { "+connect_lobby", "--join", "+connect" };
    for (const char* k : keys) {
        const char* p = strstr(cmdline, k);
        if (!p) continue;
        p += strlen(k);
        while (*p == ' ' || *p == '=' || *p == '"') p++;
        uint64_t id = _strtoui64(p, nullptr, (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) ? 16 : 10);
        if (id) {
            g_joinLobbyId  = id;
            g_lobbyRoleJoin = true;
            if (g_lobbyMode == 0) g_lobbyMode = 2;
            char b[200];
            sprintf_s(b, "[LOBBY-AUTO] cmdline '%s' -> join 0x%016llX (FULL)",
                      k, (unsigned long long)id);
            // Logged later; InitLogging may not be done yet.
            OutputDebugStringA(b);
            return;
        }
    }
}

static void ReadLobbyModeFile() {
    char buf[256];
    bool envFound = false;

    if (GetEnvironmentVariableA("PHOTON_LOADER_MODE", buf, sizeof(buf)) || GetEnvironmentVariableA("CLEMTOUT_LOBBY_MODE", buf, sizeof(buf))) {
        envFound = true;
        if (!_stricmp(buf, "FULL"))        g_lobbyMode = 2;
        else if (!_stricmp(buf, "MEDIUM")) g_lobbyMode = 1;
        else if (!_stricmp(buf, "LIGHT"))  g_lobbyMode = 0;
    }
    if (GetEnvironmentVariableA("PHOTON_LOADER_ROLE", buf, sizeof(buf)) || GetEnvironmentVariableA("CLEMTOUT_BRIDGE_ROLE", buf, sizeof(buf))) {
        envFound = true;
        if (!_stricmp(buf, "JOIN"))        g_lobbyRoleJoin = true;
        else if (!_stricmp(buf, "HOST"))   g_lobbyRoleJoin = false;
    }
    if (GetEnvironmentVariableA("PHOTON_REDIRECT", buf, sizeof(buf))) {
        envFound = true;
        if (!_stricmp(buf, "no"))          g_photonRedirect = false;
        else if (!_stricmp(buf, "yes"))    g_photonRedirect = true;
    }
    if (GetEnvironmentVariableA("PHOTON_NAMESERVER", buf, sizeof(buf))) {
        envFound = true;
        strncpy_s(g_photonNameServer, buf, sizeof(g_photonNameServer) - 1);
    }
    if (GetEnvironmentVariableA("PHOTON_JOIN_LOBBY", buf, sizeof(buf)) || GetEnvironmentVariableA("CLEMTOUT_JOIN_LOBBY", buf, sizeof(buf))) {
        envFound = true;
        const char* v = buf;
        while (*v == ' ') v++;
        g_joinLobbyId = _strtoui64(v, nullptr, (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? 16 : 10);
    }

    // Always clean up any legacy file in game dir so anti-cheat scanners do not trip
    char exePath[MAX_PATH]; GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string dir(exePath); dir = dir.substr(0, dir.find_last_of("\\/"));
    std::string legacyPath = dir + "\\photon_loader_mode.txt";
    DeleteFileA(legacyPath.c_str());

    if (envFound) return;

    // Fallback: check TEMP directory or legacy file
    char tempPath[MAX_PATH];
    DWORD tempLen = GetTempPathA(MAX_PATH, tempPath);
    std::string path;
    if (tempLen > 0 && tempLen < MAX_PATH) {
        path = std::string(tempPath) + "photon_loader_mode.txt";
    }

    FILE* f = nullptr;
    if (!path.empty()) fopen_s(&f, path.c_str(), "r");
    if (!f) fopen_s(&f, legacyPath.c_str(), "r");
    if (!f) return;

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        if (!_strnicmp(line, "MODE=FULL", 9))        g_lobbyMode = 2;
        else if (!_strnicmp(line, "MODE=MEDIUM", 11)) g_lobbyMode = 1;
        else if (!_strnicmp(line, "MODE=LIGHT", 10))  g_lobbyMode = 0;
        else if (!_strnicmp(line, "ROLE=JOIN", 9))    g_lobbyRoleJoin = true;
        else if (!_strnicmp(line, "PHOTON_REDIRECT=no", 18))  g_photonRedirect = false;
        else if (!_strnicmp(line, "PHOTON_REDIRECT=yes", 19)) g_photonRedirect = true;
        else if (!_strnicmp(line, "NAMESERVER=", 11)) {
            const char* v = line + 11; while (*v == ' ') v++;
            size_t n = strcspn(v, "\r\n");
            if (n > 0 && n < sizeof(g_photonNameServer)) {
                memcpy(g_photonNameServer, v, n);
                g_photonNameServer[n] = '\0';
            }
        }
        else if (!_strnicmp(line, "JOIN_LOBBY=", 11)) {
            const char* v = line + 11;
            while (*v == ' ') v++;
            // Accept 0x-prefixed hex or decimal.
            g_joinLobbyId = _strtoui64(v, nullptr, (v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) ? 16 : 10);
        }
    }
    fclose(f);
}
// Mimic's first-party backend can report that the current Steam account does
// not own the game even when the local Photon test path is otherwise usable.
// Keep this separate from the Steam AppId spoof: it only controls the local
// ownership gate and is applied by the IL2CPP hook when that class exists.
int g_bypassOwnership = -1;
static HANDLE g_payloadInstanceMutex = nullptr;
static bool g_payloadOwnsHooks = false;
static volatile LONG g_steamApiHookAttempted = 0;

void LogMain(const char* msg);

static void LoadRealGameAppIdFromOnlineFix(const std::string& exePath) {
    const size_t slash = exePath.find_last_of("\\/");
    if (slash == std::string::npos) return;

    const std::string onlineFixPath = exePath.substr(0, slash + 1) + "OnlineFix.ini";
    const DWORD configuredAppId = GetPrivateProfileIntA("Main", "RealAppId", 0,
                                                         onlineFixPath.c_str());
    if (configuredAppId != 0 && configuredAppId != 480) {
        real_game_appid = configuredAppId;
        char msg[160];
        sprintf_s(msg, "Loaded OnlineFix RealAppId=%u from '%s'", real_game_appid,
                  onlineFixPath.c_str());
        LogMain(msg);
    }
}

// ============================================================
// Mono Embedding API
// ============================================================
typedef void MonoDomain;
typedef void MonoAssembly;
typedef void MonoImage;
typedef void MonoClass;
typedef void MonoMethod;
typedef void MonoObject;
typedef void MonoString;
typedef void MonoThread;
typedef void MonoArray;

typedef MonoDomain*  (*pfMono_get_root_domain)();
typedef MonoThread*  (*pfMono_thread_attach)(MonoDomain*);
typedef void         (*pfMono_assembly_foreach)(void(*cb)(MonoAssembly*,void*), void* ud);
typedef MonoImage*   (*pfMono_assembly_get_image)(MonoAssembly*);
typedef const char*  (*pfMono_image_get_name)(MonoImage*);
typedef MonoClass*   (*pfMono_class_from_name)(MonoImage*, const char*, const char*);
typedef MonoMethod*  (*pfMono_class_get_method_from_name)(MonoClass*, const char*, int);
typedef void*        (*pfMono_compile_method)(MonoMethod*);
typedef MonoString*  (*pfMono_string_new)(MonoDomain*, const char*);

typedef MonoObject*  (*pfMono_object_new)(MonoDomain*, MonoClass*);
typedef MonoObject*  (*pfMono_runtime_invoke)(MonoMethod*, void*, void**, MonoObject**);
typedef MonoClass*   (*pfMono_object_get_class)(MonoObject*);
typedef MonoImage*   (*pfMono_get_corlib)();
typedef MonoObject*  (*pfMono_value_box)(MonoDomain*, MonoClass*, void*);
typedef MonoArray*   (*pfMono_array_new)(MonoDomain*, MonoClass*, uintptr_t);
typedef char*        (*pfMono_array_addr_with_size)(MonoArray*, int, uintptr_t);
typedef void*        (*pfMono_image_get_table_info)(MonoImage*, int);
typedef int          (*pfMono_table_info_get_rows)(const void*);
typedef MonoClass*   (*pfMono_class_get)(MonoImage*, uint32_t);
typedef MonoImage*   (*pfMono_image_open_from_data_with_name)(char*, uint32_t, int, void*, int, const char*);
typedef MonoAssembly* (*pfMono_assembly_load_from_full)(MonoImage*, const char*, void*, int);


static MonoDomain*                       g_MonoDomain       = nullptr;
static pfMono_get_root_domain            g_mono_get_domain  = nullptr;
static pfMono_thread_attach              g_mono_attach      = nullptr;
static pfMono_assembly_foreach           g_mono_asm_foreach = nullptr;
static pfMono_assembly_get_image         g_mono_asm_img     = nullptr;
static pfMono_image_get_name             g_mono_img_name    = nullptr;
static pfMono_class_from_name            g_mono_class       = nullptr;
static pfMono_class_get_method_from_name g_mono_method      = nullptr;
static pfMono_compile_method             g_mono_compile     = nullptr;
static pfMono_string_new                 g_mono_str_new     = nullptr;
static pfMono_object_new                 g_mono_object_new  = nullptr;
static pfMono_runtime_invoke             g_mono_runtime_invoke = nullptr;
static pfMono_object_get_class           g_mono_object_get_class = nullptr;
static pfMono_get_corlib                 g_mono_get_corlib = nullptr;
static pfMono_value_box                  g_mono_value_box = nullptr;
static pfMono_array_new                  g_mono_array_new = nullptr;
static pfMono_array_addr_with_size       g_mono_array_addr_with_size = nullptr;
static pfMono_image_get_table_info       g_mono_image_get_table_info = nullptr;
static pfMono_table_info_get_rows        g_mono_table_info_get_rows = nullptr;
static pfMono_class_get                  g_mono_class_get = nullptr;
static pfMono_image_open_from_data_with_name g_mono_image_open_from_data_with_name = nullptr;
static pfMono_assembly_load_from_full    g_mono_assembly_load_from_full = nullptr;

static MonoImage* g_PhotonRealtime_Img = nullptr;
static MonoImage* g_PhotonPun_Img = nullptr;

// ============================================================
// Target Photon server endpoints (LuxonCore on localhost)
// ============================================================
// Default NameServer — points at the online-fix.me public Photon relay that
// speaks every game's AppID natively (REPO, Content Warning, Mimic, ...).
// Overridable at runtime via NAMESERVER=... in photon_loader_mode.txt.
// Set to "127.0.0.1:5058" to route through local LuxonCore instead.
char g_photonNameServer[128] = "127.0.0.1:5058";
static const char* kPhotonNameServer       = g_photonNameServer;
static const char* kPhotonTcpNameServer    = "127.0.0.1:4533";
static const char* kPhotonWsNameServer     = "ws://127.0.0.1:7070";
static const char* kPhotonMasterServer     = "127.0.0.1:5055";
static const char* kPhotonWsMasterServer   = "ws://127.0.0.1:7071";
static const char* kPhotonGameServer       = "127.0.0.1:5056";
static const char* kPhotonWsGameServer     = "ws://127.0.0.1:7072";

// ============================================================
// Photon GUID AppId — read from game's AppSettings at runtime
// Replaces any hardcoded GUID so the tool works with any game.
// ============================================================
char g_PhotonAppIdGuid[128]  = "";  // Realtime AppId GUID
char g_PhotonAppIdVoice[128] = "";  // Voice AppId GUID

// ============================================================
// Logging
// ============================================================
void LogMono(const char* msg) {
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_mono_log.txt", "a") == 0) {
        fprintf(f, "[MONO] %s\n", msg);
        fclose(f);
    }
}
static void LogNet(const char* msg) {
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_net_log.txt", "a") == 0) {
        fprintf(f, "[NET] %s\n", msg);
        fclose(f);
    }
}
static CRITICAL_SECTION g_logCS;

void InitLogging() { InitializeCriticalSection(&g_logCS); }

void LogMain(const char* msg) {
    EnterCriticalSection(&g_logCS);
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_main_log.txt", "a") == 0) {
        fprintf(f, "[MAIN] %s\n", msg);
        fclose(f);
    }
    LeaveCriticalSection(&g_logCS);
}
void LogIl2Cpp(const char* msg) {
    EnterCriticalSection(&g_logCS);
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_il2cpp_log.txt", "a") == 0) {
        fprintf(f, "[IL2CPP] %s\n", msg);
        fclose(f);
    }
    LeaveCriticalSection(&g_logCS);
}
static void LogHook(const char* msg) {
    EnterCriticalSection(&g_logCS);
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_hook_log.txt", "a") == 0) {
        fprintf(f, "[HOOK] %s\n", msg);
        fclose(f);
    }
    LeaveCriticalSection(&g_logCS);
}

// ============================================================
// Forced region — read from region.txt next to Payload.dll.
// If empty, Photon selects normally. Default: "eu".
// To override: create region.txt containing e.g. "us" or "eu".
// ============================================================
char g_ForcedRegion[64] = "eu";

static void LoadForcedRegion() {
    FILE* f = fopen("E:\\photon\\Loader\\region.txt", "r");
    if (f) {
        if (fgets(g_ForcedRegion, sizeof(g_ForcedRegion), f)) {
            for (char* p = g_ForcedRegion; *p; p++) {
                if (*p == '\r' || *p == '\n') { *p = 0; break; }
            }
        }
        fclose(f);
        char buf[128]; sprintf_s(buf, "LoadForcedRegion: using region='%s'", g_ForcedRegion); LogMono(buf);
    } else {
        LogMono("LoadForcedRegion: region.txt not found, defaulting to 'eu'");
    }
}

// PatchPhotonAuthPacket removed — dead code.
// Auth injection is handled entirely by InjectAuthOnLBC (C# Mono level).
// No sendto/WSASendTo patching needed.

// ============================================================
// Mono: hook LoadBalancingClient.get_NameServerAddress
// ============================================================
typedef MonoString* (__fastcall *NameServerAddr_getter_t)(MonoObject*);
static NameServerAddr_getter_t g_orig_NameServerAddr = nullptr;

// ============================================================
// Mono: hook LoadBalancingPeer.OpAuthenticate & OpAuthenticateOnce
// ============================================================
typedef bool (__fastcall *pfOpAuthenticate)(void* this_ptr, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, bool getLobbyStatistics);
static pfOpAuthenticate g_orig_OpAuthenticate = nullptr;

typedef bool (__fastcall *pfOpAuthenticateOnce)(void* this_ptr, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, int32_t encryptionMode, uint8_t expectedProtocol);
static pfOpAuthenticateOnce g_orig_OpAuthenticateOnce = nullptr;

// Global Mono API pointers for reflection
static void* g_mono_get_prop = nullptr;
static void* g_mono_get_prop_set = nullptr;
static void* g_mono_get_prop_get = nullptr;
static void* g_mono_get_field = nullptr;
static void* g_mono_get_field_val = nullptr;
static void* g_mono_set_field_val = nullptr;

// ============================================================
// Real SteamID — resolved dynamically from SteamAPI_ISteamUser_GetSteamID
// Set in ApplySteamHooks once steam_api64.dll is loaded.
// ============================================================
uint64_t g_LiveSteamId = 0;

// Template SteamID embedded in the ticket bytes (little-endian at bytes 12-19):
// 0x19,0xA3,0xCD,0x2D,0x01,0x00,0x10,0x01 = 0x011000012DCDA319 = 76561198728717081
extern const uint64_t kTemplateSteamId = 0x011000012DCDA319ULL;
// Template AppId embedded in ticket (bytes 60-63 LE): 0xBC,0x76,0x31,0x00 = 3241660
// Will be replaced at runtime with real_game_appid (captured from RestartAppIfNecessary).
extern const uint32_t kTemplateAppId   = 3241660;

void ReplaceBytes(uint8_t* data, size_t datalen, const uint8_t* from, const uint8_t* to, size_t slen) {
    for (size_t i = 0; i + slen <= datalen; i++) {
        if (memcmp(data + i, from, slen) == 0) {
            memcpy(data + i, to, slen);
            i += slen - 1;
        }
    }
}

// ── Lazy SteamID resolver ────────────────────────────────────────────────────
// Called from CreateInjectedAuthValues if g_LiveSteamId is still 0.
// Handles the race where Steam is fully initialized in the game before our
// ApplySteamHooks fires or before SteamUser interface was ready.
static HMODULE GetSteamApiModule() {
    HMODULE h = GetModuleHandleA("steam_api64.dll");
    if (!h) h = GetModuleHandleA("steam_api.dll");
    return h;
}

void TryResolveSteamIdLazy() {
    if (g_LiveSteamId != 0) return;
    HMODULE hMod = GetSteamApiModule();
    if (!hMod) return;
    typedef void* (__cdecl *pf_user_t)();
    typedef uint64_t (__cdecl *pf_sid_t)(void*);
    pf_user_t pGetUser = nullptr;
    const char* userExports[] = { "SteamAPI_SteamUser_v023", "SteamAPI_SteamUser_v022", "SteamAPI_SteamUser_v021", nullptr };
    for (int i = 0; userExports[i] && !pGetUser; i++)
        pGetUser = (pf_user_t)GetProcAddress(hMod, userExports[i]);
    pf_sid_t pGetSid = (pf_sid_t)GetProcAddress(hMod, "SteamAPI_ISteamUser_GetSteamID");
    if (!pGetUser || !pGetSid) return;
    void* pUser = pGetUser();
    if (!pUser) return;
    uint64_t sid = pGetSid(pUser);
    if (sid != 0) {
        g_LiveSteamId = sid;
        char buf[64]; sprintf_s(buf, "TryResolveSteamIdLazy: resolved SteamID=%llu", (unsigned long long)sid);
        LogMain(buf);
    }
}

static MonoObject* PopulateOrUpdateAuthValues(MonoObject* existingAuthObj) {
    if (!g_PhotonRealtime_Img || !g_MonoDomain) return nullptr;

    // Ticket injection runs regardless of g_spoofSteam:
    // - spoofSteam==1 (Spacewar mode): forged ticket for cloud auth bypass
    // - spoofSteam==0 (LuxonCore mode): LuxonCore accepts any ticket, but the
    //   game's auth flow expects non-null AuthValues with ticket bytes

    MonoClass* authValsCls = (MonoClass*)g_mono_class(g_PhotonRealtime_Img, "Photon.Realtime", "AuthenticationValues");

    if (!authValsCls) { LogMono("PopulateOrUpdateAuthValues: AuthenticationValues class not found"); return nullptr; }





    MonoObject* authObj = existingAuthObj;

    if (!authObj) {

        authObj = g_mono_object_new(g_MonoDomain, authValsCls);

        MonoMethod* ctor = (MonoMethod*)g_mono_method(authValsCls, ".ctor", 0);

        if (ctor) g_mono_runtime_invoke(ctor, authObj, nullptr, nullptr);

    }





    uint8_t ticketBytes[] = {

        0x14,0x00,0x00,0x00,0xE1,0x00,0xE5,0x33,0x67,0xE2,0x38,0xE4,0x19,0xA3,0xCD,0x2D,0x01,0x00,0x10,0x01,0x12,0x5D,0x3D,0x6A,

        0x18,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x9E,0xF2,0xD3,0x9E,0xA7,0xD5,0xC4,0x1A,0x28,0x9F,0x9F,0x00,

        0x32,0x00,0x00,0x00,0xB2,0x00,0x00,0x00,0x32,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x19,0xA3,0xCD,0x2D,0x01,0x00,0x10,0x01,

        0xBC,0x76,0x31,0x00,0x43,0x93,0x0A,0x1F,0xED,0x01,0xA8,0xC0,0x00,0x00,0x00,0x00,0x99,0x5E,0x3D,0x6A,0x19,0x0E,0x59,0x6A,

        0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x4C,0xCD,0xE0,0xEF,0x1E,0x68,0x28,0xE6,0xC0,0x65,0x93,0xFD,0x42,0x2D,

        0xBB,0x4F,0x6B,0x7F,0x6A,0x82,0xAC,0x4B,0xB7,0xF9,0x0B,0x78,0xA3,0xFE,0x09,0x26,0xA5,0xB3,0x68,0x0A,0xCF,0x83,0x75,0x6F,

        0xB0,0xF3,0x45,0x1D,0x74,0x51,0x89,0x79,0xD0,0xC9,0x4E,0x7C,0x90,0x9A,0x75,0x0A,0x44,0x4B,0xE4,0xC9,0x18,0x97,0x37,0x61,

        0x69,0x70,0x7D,0xF5,0xC1,0xDE,0x20,0xE3,0x69,0x2E,0x27,0xBE,0x17,0x1F,0xC0,0x38,0x62,0x3B,0x7E,0x32,0x99,0x0A,0x5B,0xE4,

        0x8C,0x11,0x55,0x81,0x0C,0x4E,0x50,0xA3,0x6E,0xF1,0xF5,0x9B,0x5A,0xA7,0xB0,0x15,0x30,0xF0,0x35,0xBD,0x5E,0x5E,0x37,0xF1,

        0xFB,0x3B,0xF2,0xD7,0x2A,0xA6,0x54,0x92,0x63,0xF9,0x2F,0x2A,0xC9,0x62,0xF3,0xE5,0x6E,0xC2

    };





    uint64_t liveSid = (g_LiveSteamId != 0) ? g_LiveSteamId : kTemplateSteamId;

    char sidBuf[32];

    sprintf_s(sidBuf, "%llu", (unsigned long long)liveSid);





    if (liveSid != kTemplateSteamId) {

        uint8_t fromBytes[8], toBytes[8];

        memcpy(fromBytes, &kTemplateSteamId, 8);

        memcpy(toBytes,   &liveSid,          8);

        ReplaceBytes(ticketBytes, sizeof(ticketBytes), fromBytes, toBytes, 8);

    }



    extern uint32_t real_game_appid;

    uint32_t liveAppId = (real_game_appid != 0) ? real_game_appid : kTemplateAppId;

    if (liveAppId != kTemplateAppId) {

        uint8_t fromApp[4], toApp[4];

        memcpy(fromApp, &kTemplateAppId, 4);

        memcpy(toApp,   &liveAppId,      4);

        ReplaceBytes(ticketBytes, sizeof(ticketBytes), fromApp, toApp, 4);

    }



    std::string hexStr = "ticket=";

    for (int i = 0; i < (int)sizeof(ticketBytes); i++) { char hb[3]; sprintf_s(hb, "%02x", ticketBytes[i]); hexStr += hb; }



    MonoMethod* setAuthType = (MonoMethod*)g_mono_method(authValsCls, "set_AuthType", 1);

    if (setAuthType) {

        int32_t val = 0;

        void* args[1] = { &val };

        g_mono_runtime_invoke(setAuthType, authObj, args, nullptr);

    }



    MonoMethod* setAuthGetParams = (MonoMethod*)g_mono_method(authValsCls, "set_AuthGetParameters", 1);

    if (setAuthGetParams) {

        MonoString* monoTicket = (MonoString*)g_mono_str_new(g_MonoDomain, hexStr.c_str());

        void* args[1] = { monoTicket };

        g_mono_runtime_invoke(setAuthGetParams, authObj, args, nullptr);

    }



    MonoMethod* setUserId = (MonoMethod*)g_mono_method(authValsCls, "set_UserId", 1);

    if (setUserId) {

        MonoString* monoUserId = (MonoString*)g_mono_str_new(g_MonoDomain, sidBuf);

        void* args[1] = { monoUserId };

        g_mono_runtime_invoke(setUserId, authObj, args, nullptr);

    }



    return authObj;

}



// Inject AuthValues, AppId, and CloudRegion directly into LoadBalancingClient instance (self)

// Called from hooked_get_NameServerAddress.

static void InjectAuthOnLBC(MonoObject* lbcSelf) {

    if (!lbcSelf || !g_PhotonRealtime_Img || !g_MonoDomain) return;

    if (!g_mono_get_prop || !g_mono_get_prop_set || !g_mono_get_prop_get) return;



    typedef void*        (*pf_get_prop)(MonoClass*, const char*);

    typedef MonoMethod*  (*pf_get_meth)(void*);

    typedef MonoString*  (*pf_mono_str_new)(MonoDomain*, const char*);



    MonoClass* lbcClass = (MonoClass*)g_mono_object_get_class(lbcSelf);

    if (!lbcClass) { LogMono("InjectAuthOnLBC: failed to get LBC class from self"); return; }



    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";



    // ── 1. Build AuthValues ──────────────────────────────────────────────────────

    extern uint32_t real_game_appid;

    char appIdBuf[32];

    uint32_t liveAppId = (real_game_appid != 0) ? real_game_appid : kTemplateAppId;

    sprintf_s(appIdBuf, "%u", liveAppId);

    char logAppId[64]; sprintf_s(logAppId, "InjectAuthOnLBC: using AppId=%s", appIdBuf); LogMono(logAppId);

    MonoObject* authObj = PopulateOrUpdateAuthValues(nullptr);

    if (!authObj) { LogMono("InjectAuthOnLBC: PopulateOrUpdateAuthValues returned null"); return; }



    // ── 2. Call lbcSelf.set_AuthValues(authObj) ──────────────────────────────────

    void* propAV = ((pf_get_prop)g_mono_get_prop)(lbcClass, "AuthValues");

    if (propAV) {

        MonoMethod* setterAV = ((pf_get_meth)g_mono_get_prop_set)(propAV);

        if (setterAV) {

            void* args[1] = { authObj };

            g_mono_runtime_invoke(setterAV, lbcSelf, args, nullptr);

            LogMono("InjectAuthOnLBC: set LoadBalancingClient.AuthValues OK");

        } else LogMono("InjectAuthOnLBC: set_AuthValues setter not found");

    } else LogMono("InjectAuthOnLBC: AuthValues property not found on LBC");



    // ── 3. DO NOT call lbcSelf.set_AppId(regGuid) ───────────────────────────────────────

    // SDKProxy does not forcefully overwrite the AppId on the LBC instance.

    // Overwriting it here breaks the Voice client, which needs its own Voice AppId.



    // ── 4. DO NOT call lbcSelf.set_CloudRegion(regGuid) ─────────────────────────

    // SDKProxy does not set CloudRegion, so it stays null for NameServer auth,

    // which triggers the normal GetRegions flow!

    /*

    const char* targetRegion = (g_ForcedRegion[0] != '\0') ? g_ForcedRegion : "eu";

    MonoString* msRegion = (MonoString*)((pf_mono_str_new)g_mono_str_new)(g_MonoDomain, targetRegion);

    void* propCR = ((pf_get_prop)g_mono_get_prop)(lbcClass, "CloudRegion");

    if (propCR) {

        MonoMethod* setterCR = ((pf_get_meth)g_mono_get_prop_set)(propCR);

        if (setterCR) {

            void* args[1] = { msRegion };

            g_mono_runtime_invoke(setterCR, lbcSelf, args, nullptr);

            LogMono("InjectAuthOnLBC: set LoadBalancingClient.CloudRegion OK");

        }

    }

    */



    // ── 5. Set PhotonNetwork.AuthValues via PUN ──────────────────────────────────

    {

        MonoClass* punCls = nullptr;

        MonoImage* imgs[] = { g_PhotonPun_Img, g_PhotonRealtime_Img, nullptr };

        const char* namespaces[] = { "Photon.Pun", "", "Photon.Realtime", nullptr };



        for (auto img : imgs) {

            if (!img || punCls) break;

            for (int ni = 0; namespaces[ni] && !punCls; ni++) {

                punCls = (MonoClass*)g_mono_class(img, namespaces[ni], "PhotonNetwork");

                if (punCls) {

                    char buf[128]; sprintf_s(buf, "InjectAuthOnLBC: found PhotonNetwork in img=%p ns='%s'", img, namespaces[ni]);

                    LogMono(buf);

                    break;

                }

            }

        }



        if (punCls) {

            void* propPunAV = ((pf_get_prop)g_mono_get_prop)(punCls, "AuthValues");

            if (propPunAV) {

                MonoMethod* punSetter = ((pf_get_meth)g_mono_get_prop_set)(propPunAV);

                if (punSetter) {

                    void* args[1] = { authObj };

                    g_mono_runtime_invoke(punSetter, nullptr, args, nullptr);

                    LogMono("InjectAuthOnLBC: set PhotonNetwork.AuthValues OK");

                } else LogMono("InjectAuthOnLBC: PhotonNetwork.AuthValues setter not found");

            } else LogMono("InjectAuthOnLBC: PhotonNetwork.AuthValues property not found");

        } else LogMono("InjectAuthOnLBC: PhotonNetwork class not found in any image");

    }

}



// Helper: read a managed string from a MonoString* into a C++ std::string

static std::string MonoStringToStdString(MonoString* ms) {

    if (!ms) return "";

    typedef char* (*pf_to_utf8)(MonoString*);

    typedef void  (*pf_free)(void*);

    HMODULE hMono = GetModuleHandleA("mono-2.0-bdwgc.dll");

    if (!hMono) hMono = GetModuleHandleA("mono.dll");

    if (!hMono) return "";

    pf_to_utf8 fn = (pf_to_utf8)GetProcAddress(hMono, "mono_string_to_utf8");

    pf_free     fr = (pf_free)GetProcAddress(hMono, "mono_free");

    if (!fn) return "";

    char* raw = fn(ms);

    std::string result = raw ? raw : "";

    if (fr && raw) fr(raw);

    return result;

}



// Helper: read the Photon GUID AppId from AppSettings.AppIdRealtime on the LBC

static void TryReadPhotonAppId(MonoObject* lbcSelf) {

    if (g_PhotonAppIdGuid[0] != '\0') return; // already read

    if (!lbcSelf || !g_PhotonRealtime_Img || !g_mono_object_get_class) return;

    if (!g_mono_get_prop || !g_mono_get_prop_get || !g_mono_runtime_invoke) return;



    typedef void* (*pf_get_prop)(MonoClass*, const char*);

    typedef MonoMethod* (*pf_get_meth)(void*);



    MonoClass* lbcCls = (MonoClass*)g_mono_object_get_class(lbcSelf);

    if (!lbcCls) return;

    void* propAS = ((pf_get_prop)g_mono_get_prop)(lbcCls, "AppSettings");

    if (!propAS) { LogMono("TryReadPhotonAppId: AppSettings property not found on LBC"); return; }

    MonoMethod* getAS = ((pf_get_meth)g_mono_get_prop_get)(propAS);

    if (!getAS) return;

    MonoObject* exc = nullptr;

    MonoObject* appSettings = g_mono_runtime_invoke(getAS, lbcSelf, nullptr, &exc);

    if (!appSettings || exc) { LogMono("TryReadPhotonAppId: AppSettings getter returned null"); return; }



    MonoClass* asCls = (MonoClass*)g_mono_object_get_class(appSettings);

    void* propAppId = ((pf_get_prop)g_mono_get_prop)(asCls, "AppIdRealtime");

    if (!propAppId) { LogMono("TryReadPhotonAppId: AppIdRealtime not found on AppSettings"); return; }

    MonoMethod* getAppId = ((pf_get_meth)g_mono_get_prop_get)(propAppId);

    if (!getAppId) return;

    MonoObject* exc2 = nullptr;

    MonoString* appIdStr = (MonoString*)g_mono_runtime_invoke(getAppId, appSettings, nullptr, &exc2);

    if (!appIdStr || exc2) { LogMono("TryReadPhotonAppId: AppIdRealtime getter returned null"); return; }



    std::string guid = MonoStringToStdString(appIdStr);

    if (!guid.empty()) {

        strncpy_s(g_PhotonAppIdGuid, guid.c_str(), sizeof(g_PhotonAppIdGuid) - 1);

        char buf[192]; sprintf_s(buf, "TryReadPhotonAppId: Realtime GUID='%s'", g_PhotonAppIdGuid);

        LogMono(buf);

    }



    void* propVoice = ((pf_get_prop)g_mono_get_prop)(asCls, "AppIdVoice");

    if (propVoice) {

        MonoMethod* getVoice = ((pf_get_meth)g_mono_get_prop_get)(propVoice);

        if (getVoice) {

            MonoObject* exc3 = nullptr;

            MonoString* voiceStr = (MonoString*)g_mono_runtime_invoke(getVoice, appSettings, nullptr, &exc3);

            if (voiceStr && !exc3) {

                std::string vguid = MonoStringToStdString(voiceStr);

                if (!vguid.empty()) {

                    strncpy_s(g_PhotonAppIdVoice, vguid.c_str(), sizeof(g_PhotonAppIdVoice) - 1);

                    char vbuf[192]; sprintf_s(vbuf, "TryReadPhotonAppId: Voice GUID='%s'", g_PhotonAppIdVoice);

                    LogMono(vbuf);

                }

            }

        }

    }

}



static thread_local bool g_inNameServerAddress = false;



MonoString* __fastcall hooked_get_NameServerAddress(MonoObject* self) {

    if (g_inNameServerAddress) {

        if (g_MonoDomain && g_mono_str_new)

            return (MonoString*)g_mono_str_new(g_MonoDomain, kPhotonNameServer);

        return nullptr;

    }

    g_inNameServerAddress = true;



    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);

    {
        char lb[160];
        sprintf_s(lb, "hooked_get_NameServerAddress => %s", kPhotonNameServer);
        LogMono(lb);
    }



    if (self) {

        TryResolveSteamIdLazy();

        TryReadPhotonAppId(self);

        InjectAuthOnLBC(self);

    }



    g_inNameServerAddress = false;



    if (g_MonoDomain && g_mono_str_new)

        return (MonoString*)g_mono_str_new(g_MonoDomain, kPhotonNameServer);

    return g_orig_NameServerAddr ? g_orig_NameServerAddr(self) : nullptr;

}



static uint8_t g_orig_OpAuth_bytes[14] = {0};

static void* g_pOpAuth_target = nullptr;



static uint8_t g_orig_OpAuthOnce_bytes[14] = {0};

static void* g_pOpAuthOnce_target = nullptr;



static const char* GetTargetAppIdStr() {

    extern uint32_t real_game_appid;

    static char buf[32] = "";

    uint32_t appid = (real_game_appid != 0) ? real_game_appid : 3241660;

    sprintf_s(buf, "%u", appid);

    return buf;

}



typedef bool (__fastcall *pfOpAuth_native)(void* self, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, bool getLobbyStats);

typedef bool (__fastcall *pfOpAuthOnce_native)(void* self, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, int32_t encMode, uint8_t proto);



bool __fastcall hooked_OpAuthenticate(void* self, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, bool getLobbyStats) {

    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);

    std::string appIdStr = MonoStringToStdString(appId);

    std::string regionStr = regionCode ? MonoStringToStdString(regionCode) : "";



    MonoString* forceAppIdStr = nullptr;

    if (g_MonoDomain && g_mono_str_new) {

        // Only remap AppId if it's not already the Voice AppId

        bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);

        forceAppIdStr = (MonoString*)g_mono_str_new(g_MonoDomain, isVoice ? "dfc40a01-c3a4-4395-9707-b71118816d2b" : "99515094-45b7-4c98-ab70-a448c548c83d");

        appId = forceAppIdStr;

        

        // DO NOT overwrite regionCode, let the game use its native region (like "eu")
        // regionCode = forceAppIdStr;
    }



    char logb[160]; sprintf_s(logb, "hooked_OpAuthenticate: prefix called (appId=%s, region=%s)", appIdStr.c_str(), regionStr.c_str());

    LogMono(logb);



    authValues = PopulateOrUpdateAuthValues(authValues);



    bool ret = false;

    if (g_pOpAuth_target && g_orig_OpAuth_bytes[0] != 0) {

        DWORD oldProtect;

        VirtualProtect(g_pOpAuth_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        memcpy(g_pOpAuth_target, g_orig_OpAuth_bytes, 14);

        VirtualProtect(g_pOpAuth_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pOpAuth_target, 14);



        ret = ((pfOpAuth_native)g_pOpAuth_target)(self, appId, appVersion, authValues, regionCode, getLobbyStats);



        VirtualProtect(g_pOpAuth_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        uint8_t jmp[] = {

            0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,

            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00

        };

        *(uint64_t*)&jmp[6] = (uint64_t)&hooked_OpAuthenticate;

        memcpy(g_pOpAuth_target, jmp, 14);

        VirtualProtect(g_pOpAuth_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pOpAuth_target, 14);

    }

    char logRet[128]; sprintf_s(logRet, "hooked_OpAuthenticate: native returned %s", ret ? "TRUE" : "FALSE"); LogMono(logRet);

    return ret;

}



bool __fastcall hooked_OpAuthenticateOnce(void* self, MonoString* appId, MonoString* appVersion, MonoObject* authValues, MonoString* regionCode, int32_t encMode, uint8_t proto) {

    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);

    std::string appIdStr = MonoStringToStdString(appId);

    std::string regionStr = regionCode ? MonoStringToStdString(regionCode) : "";



    MonoString* forceAppIdStr = nullptr;

    if (g_MonoDomain && g_mono_str_new) {

        bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);

        forceAppIdStr = (MonoString*)g_mono_str_new(g_MonoDomain, isVoice ? "dfc40a01-c3a4-4395-9707-b71118816d2b" : "99515094-45b7-4c98-ab70-a448c548c83d");

        appId = forceAppIdStr;

        appId = forceAppIdStr;
        // DO NOT overwrite regionCode!
        // regionCode = forceAppIdStr;
    }



    char logb[160]; sprintf_s(logb, "hooked_OpAuthenticateOnce: prefix called (appId=%s, region=%s)", appIdStr.c_str(), regionStr.c_str());

    LogMono(logb);



    authValues = PopulateOrUpdateAuthValues(authValues);



    bool ret = false;

    if (g_pOpAuthOnce_target && g_orig_OpAuthOnce_bytes[0] != 0) {

        DWORD oldProtect;

        VirtualProtect(g_pOpAuthOnce_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        memcpy(g_pOpAuthOnce_target, g_orig_OpAuthOnce_bytes, 14);

        VirtualProtect(g_pOpAuthOnce_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pOpAuthOnce_target, 14);



        ret = ((pfOpAuthOnce_native)g_pOpAuthOnce_target)(self, appId, appVersion, authValues, regionCode, encMode, proto);



        VirtualProtect(g_pOpAuthOnce_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        uint8_t jmp[] = {

            0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,

            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00

        };

        *(uint64_t*)&jmp[6] = (uint64_t)&hooked_OpAuthenticateOnce;

        memcpy(g_pOpAuthOnce_target, jmp, 14);

        VirtualProtect(g_pOpAuthOnce_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pOpAuthOnce_target, 14);

    }

    char logRet[128]; sprintf_s(logRet, "hooked_OpAuthenticateOnce: native returned %s", ret ? "TRUE" : "FALSE"); LogMono(logRet);

    return ret;

}



// ============================================================

// Hook: RegionHandler.PingMinimumOfRegions

// SDKProxy equivalent: PingMinimumOfRegions_Prefix

//

// online-fix servers do NOT respond to pings.

// Safe approach: set Ping=1 on all regions via try/catch-style

// null checks only, then fire callback immediately.

// NO unboxing, NO iteration of unknown collection types —

// those were causing the crash at region display.

// ============================================================

// Robust region injection helpers & hooks

// ============================================================

static MonoMethod* FindMonoMethodRobust(MonoClass* cls, const char* name, int paramCount) {

    if (!cls) return nullptr;

    if (g_mono_method) {

        MonoMethod* m = (MonoMethod*)g_mono_method(cls, name, paramCount);

        if (m) return m;

    }

    typedef void* (*pf_get_methods)(MonoClass*, void**);

    typedef const char* (*pf_get_name)(MonoMethod*);

    static pf_get_methods fnGetMethods = nullptr;

    static pf_get_name fnGetName = nullptr;

    if (!fnGetMethods) {

        HMODULE hMono = GetModuleHandleA("mono-2.0-bdwgc.dll");

        if (!hMono) hMono = GetModuleHandleA("mono.dll");

        if (!hMono) hMono = GetModuleHandleA("MonoBleedingEdge.dll");

        if (hMono) {

            fnGetMethods = (pf_get_methods)GetProcAddress(hMono, "mono_class_get_methods");

            fnGetName = (pf_get_name)GetProcAddress(hMono, "mono_method_get_name");

        }

    }

    if (fnGetMethods && fnGetName) {

        void* iter = nullptr;

        MonoMethod* m = nullptr;

        while ((m = (MonoMethod*)fnGetMethods(cls, &iter)) != nullptr) {

            const char* mn = fnGetName(m);

            if (mn && strcmp(mn, name) == 0) return m;

        }

    }

    return nullptr;

}



static void SetRegionObjectProps(MonoObject* regObj, const char* code, const char* hostAndPort, int ping) {

    if (!regObj || !g_MonoDomain || !g_mono_str_new) return;

    MonoClass* cls = (MonoClass*)g_mono_object_get_class(regObj);

    if (!cls) return;



    MonoString* msCode = (MonoString*)g_mono_str_new(g_MonoDomain, code);

    MonoString* msHost = (MonoString*)g_mono_str_new(g_MonoDomain, hostAndPort);



    // Try Property Setters

    if (g_mono_get_prop && g_mono_get_prop_set) {

        typedef void* (*pf_gp)(MonoClass*, const char*);

        typedef MonoMethod* (*pf_gms)(void*);

        auto gp = (pf_gp)g_mono_get_prop;

        auto gms = (pf_gms)g_mono_get_prop_set;



        void* pCode = gp(cls, "Code");

        if (pCode) { MonoMethod* m = gms(pCode); if (m) { void* a[1] = { msCode }; g_mono_runtime_invoke(m, regObj, a, nullptr); } }



        void* pHost = gp(cls, "HostAndPort");

        if (pHost) { MonoMethod* m = gms(pHost); if (m) { void* a[1] = { msHost }; g_mono_runtime_invoke(m, regObj, a, nullptr); } }



        void* pPing = gp(cls, "Ping");

        if (pPing) { MonoMethod* m = gms(pPing); if (m) { void* a[1] = { &ping }; g_mono_runtime_invoke(m, regObj, a, nullptr); } }

    }



    // Direct Field Setters fallback

    if (g_mono_get_field && g_mono_set_field_val) {

        typedef void* (*pf_gf)(MonoClass*, const char*);

        typedef void  (*pf_sf)(void*, MonoObject*, void*);

        auto gf = (pf_gf)g_mono_get_field;

        auto sf = (pf_sf)g_mono_set_field_val;



        const char* codeFields[] = { "Code", "_code", "code", "CodeKey", nullptr };

        for (auto fName : codeFields) {

            if (!fName) break;

            void* f = gf(cls, fName);

            if (f) { sf(f, regObj, &msCode); break; }

        }

        const char* hostFields[] = { "HostAndPort", "_hostAndPort", "hostAndPort", "Cluster", nullptr };

        for (auto fName : hostFields) {

            if (!fName) break;

            void* f = gf(cls, fName);

            if (f) { sf(f, regObj, &msHost); break; }

        }

        const char* pingFields[] = { "Ping", "_ping", "ping", nullptr };

        for (auto fName : pingFields) {

            if (!fName) break;

            void* f = gf(cls, fName);

            if (f) { sf(f, regObj, &ping); break; }

        }

    }

}



static uint8_t g_orig_PingMin_bytes[14] = {0};

static void* g_pPingMin_target = nullptr;



bool __fastcall hooked_PingMinimumOfRegions(MonoObject* self, MonoObject* onCompleteCallback, MonoString* previousSummary) {

    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);

    LogMono("hooked_PingMinimumOfRegions: setting Ping=1 on all regions, calling native.");



    // Set Ping = 1 on EnabledRegions

    if (self && g_mono_object_get_class && g_mono_get_field && g_mono_get_field_val && g_mono_get_prop && g_mono_get_prop_set) {

        MonoClass* rhCls = (MonoClass*)g_mono_object_get_class(self);

        MonoObject* listObj = nullptr;

        

        const char* propNames[] = { "EnabledRegions", "Regions", nullptr };

        for (int pi = 0; propNames[pi]; pi++) {

            void* pProp = ((void*(*)(MonoClass*,const char*))g_mono_get_prop)(rhCls, propNames[pi]);

            if (pProp) {

                MonoMethod* pGet = ((MonoMethod*(*)(void*))g_mono_get_prop_get)(pProp);

                if (pGet) {

                    listObj = g_mono_runtime_invoke(pGet, self, nullptr, nullptr);

                    if (listObj) break;

                }

            }

        }

        

        // Fallback to fields just in case

        if (!listObj) {

            typedef void* (*pf_gf)(MonoClass*, const char*);

            typedef void  (*pf_gfv)(MonoObject*, void*, void*);

            const char* listFields[] = { "enabledRegions", "regions", nullptr };

            for (int fi = 0; listFields[fi]; fi++) {

                void* fER = ((pf_gf)g_mono_get_field)(rhCls, listFields[fi]);

                if (fER) { ((pf_gfv)g_mono_get_field_val)(self, fER, &listObj); if (listObj) break; }

            }

        }



        if (listObj) {

            MonoClass* listCls = (MonoClass*)g_mono_object_get_class(listObj);

            int count = 0;

            MonoMethod* mCount = FindMonoMethodRobust(listCls, "get_Count", 0);

            if (mCount) {

                MonoObject* res = g_mono_runtime_invoke(mCount, listObj, nullptr, nullptr);

                if (res) count = *(int*)((uint8_t*)res + 2 * sizeof(void*));

            }

            

            MonoMethod* mGetItem = FindMonoMethodRobust(listCls, "get_Item", 1);

            if (mGetItem && count > 0) {

                for (int i = 0; i < count; i++) {

                    void* args[1] = { &i };

                    MonoObject* regObj = g_mono_runtime_invoke(mGetItem, listObj, args, nullptr);

                    if (regObj) {

                        MonoClass* regCls = (MonoClass*)g_mono_object_get_class(regObj);

                        void* pPing = ((void*(*)(MonoClass*,const char*))g_mono_get_prop)(regCls, "Ping");

                        if (pPing) {

                            MonoMethod* mSetPing = ((MonoMethod*(*)(void*))g_mono_get_prop_set)(pPing);

                            if (mSetPing) {

                                int pingVal = 1; void* pa[1] = { &pingVal };

                                g_mono_runtime_invoke(mSetPing, regObj, pa, nullptr);

                            }

                        }

                    }

                }

                LogMono("hooked_PingMinimumOfRegions: Set Ping=1 on all regions.");

            } else {

                LogMono("hooked_PingMinimumOfRegions: get_Item not found or count is 0.");

            }

        } else {

            LogMono("hooked_PingMinimumOfRegions: EnabledRegions list not found.");

        }

    }



    if (onCompleteCallback) {

        MonoClass* delegateCls = (MonoClass*)g_mono_object_get_class(onCompleteCallback);

        MonoMethod* invokeM = FindMonoMethodRobust(delegateCls, "Invoke", 1);

        if (invokeM) {

            void* args[1] = { self };

            g_mono_runtime_invoke(invokeM, onCompleteCallback, args, nullptr);

            LogMono("hooked_PingMinimumOfRegions: callback fired OK.");

        } else LogMono("hooked_PingMinimumOfRegions: Invoke not found on delegate.");

    }

    return false;

}



static uint8_t g_orig_SetRegions_bytes[14] = {0};

static void* g_pSetRegions_target = nullptr;



static void InjectGetRegionsResponse(MonoObject* opGetRegions) {

    if (!opGetRegions || !g_MonoDomain || !g_mono_object_get_class || !g_mono_str_new || !g_mono_array_new) {

        LogMono("InjectGetRegionsResponse: Mono API not ready");

        return;

    }



    typedef void* (*pf_get_field)(MonoClass*, const char*);

    typedef void  (*pf_get_fval)(MonoObject*, void*, void*);

    typedef void  (*pf_set_fval)(MonoObject*, void*, void*);



    MonoClass* cls = (MonoClass*)g_mono_object_get_class(opGetRegions);

    if (!cls) return;



    // 1. Force ReturnCode = 0

    void* fRetCode = g_mono_get_field ? ((pf_get_field)g_mono_get_field)(cls, "ReturnCode") : nullptr;

    if (fRetCode && g_mono_set_field_val) {

        int16_t zero = 0;

        ((pf_set_fval)g_mono_set_field_val)(opGetRegions, fRetCode, &zero);

        LogMono("InjectGetRegionsResponse: ReturnCode forced to 0 OK");

    }



    // 2. Inject Parameters[210] = [region GUID] and Parameters[230] = [LuxonCore NameServer address]

    void* fPrms = g_mono_get_field ? ((pf_get_field)g_mono_get_field)(cls, "Parameters") : nullptr;

    if (fPrms && g_mono_get_field_val) {

        MonoObject* dictObj = nullptr;

        ((pf_get_fval)g_mono_get_field_val)(opGetRegions, fPrms, &dictObj);



        if (dictObj) {

            MonoClass* dictCls = (MonoClass*)g_mono_object_get_class(dictObj);

            MonoImage* corlib = g_mono_get_corlib ? (MonoImage*)g_mono_get_corlib() : nullptr;

            if (dictCls && corlib) {

                MonoClass* strCls = (MonoClass*)g_mono_class(corlib, "System", "String");

                MonoClass* byteCls = (MonoClass*)g_mono_class(corlib, "System", "Byte");



                if (strCls && byteCls) {

                    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";

                    const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";

                    bool hasVoice = true; // Always inject both for REPO

                    int numRegions = hasVoice ? 2 : 1;

                    

                    MonoArray* codesArr = g_mono_array_new(g_MonoDomain, strCls, numRegions);

                    MonoArray* addrsArr = g_mono_array_new(g_MonoDomain, strCls, numRegions);



                    MonoString* euStr = (MonoString*)g_mono_str_new(g_MonoDomain, regGuid);

                    MonoString* addrStr = (MonoString*)g_mono_str_new(g_MonoDomain, kPhotonNameServer);



                    if (codesArr && addrsArr && g_mono_array_addr_with_size) {

                        *(MonoString**)g_mono_array_addr_with_size(codesArr, sizeof(void*), 0) = euStr;

                        *(MonoString**)g_mono_array_addr_with_size(addrsArr, sizeof(void*), 0) = addrStr;

                        

                        if (hasVoice) {

                            MonoString* voiceStr = (MonoString*)g_mono_str_new(g_MonoDomain, voiceGuid);

                            *(MonoString**)g_mono_array_addr_with_size(codesArr, sizeof(void*), 1) = voiceStr;

                            *(MonoString**)g_mono_array_addr_with_size(addrsArr, sizeof(void*), 1) = addrStr;

                        }



                        uint8_t k210 = 210;

                        uint8_t k230 = 230;

                        MonoObject* b210 = g_mono_value_box ? g_mono_value_box(g_MonoDomain, byteCls, &k210) : nullptr;

                        MonoObject* b230 = g_mono_value_box ? g_mono_value_box(g_MonoDomain, byteCls, &k230) : nullptr;



                        MonoMethod* setItemMeth = (MonoMethod*)g_mono_method(dictCls, "set_Item", 2);

                        if (setItemMeth && b210 && b230) {

                            void* args1[2] = { b210, codesArr };

                            g_mono_runtime_invoke(setItemMeth, dictObj, args1, nullptr);



                            void* args2[2] = { b230, addrsArr };

                            g_mono_runtime_invoke(setItemMeth, dictObj, args2, nullptr);



                            LogMono("InjectGetRegionsResponse: Successfully injected 210 (codes) and 230 (addrs) into opGetRegions.Parameters!");

                        } else {

                            LogMono("InjectGetRegionsResponse: dict set_Item method or boxed keys not found");

                        }

                    }

                }

            }

        } else {

            LogMono("InjectGetRegionsResponse: opGetRegions.Parameters dictionary is null");

        }

    }

}



void __fastcall hooked_SetRegions(MonoObject* self, MonoObject* opGetRegions) {

    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);

    LogMono("hooked_SetRegions: prefix called (SDKProxy SetRegions_Prefix mirror)");

    InjectGetRegionsResponse(opGetRegions);



    if (g_pSetRegions_target && g_orig_SetRegions_bytes[0] != 0) {

        DWORD oldProtect;

        VirtualProtect(g_pSetRegions_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        memcpy(g_pSetRegions_target, g_orig_SetRegions_bytes, 14);

        VirtualProtect(g_pSetRegions_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pSetRegions_target, 14);



        typedef void (__fastcall *pfSetRegions)(MonoObject*, MonoObject*);

        ((pfSetRegions)g_pSetRegions_target)(self, opGetRegions);



        VirtualProtect(g_pSetRegions_target, 14, PAGE_EXECUTE_READWRITE, &oldProtect);

        uint8_t jmp[] = {

            0xFF, 0x25, 0x00, 0x00, 0x00, 0x00,

            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00

        };

        *(uint64_t*)&jmp[6] = (uint64_t)&hooked_SetRegions;

        memcpy(g_pSetRegions_target, jmp, 14);

        VirtualProtect(g_pSetRegions_target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), g_pSetRegions_target, 14);

    }

}



struct MonoAsmSearch { MonoImage* result; const char* needle; };

static void asm_search_cb(MonoAssembly* asm_, void* ud) {

    auto* s = (MonoAsmSearch*)ud;

    if (s->result) return;

    if (!g_mono_asm_img || !g_mono_img_name) return;

    MonoImage* img = g_mono_asm_img(asm_);

    const char* n  = g_mono_img_name(img);

    if (n && strstr(n, s->needle)) s->result = img;

}



// ============================================================

// Mono hook: SteamManager.SendSteamAuthTicket → INJECT TICKET

//

// Bypasses the Facepunch NullRef by overriding SendSteamAuthTicket,

// but instead of just returning (which leaves AuthValues null),

// we construct the exact AuthenticationValues expected by the

// online-fix server (AuthType=0/Custom, spoofed Steam ticket).

// ============================================================

void __fastcall hooked_SteamManager_SendSteamAuthTicket(void* self_or_unused) {

    LogMono("hooked SendSteamAuthTicket: NOP — bypassing Facepunch NullRef.");

}



typedef void (__fastcall *pfSteamClient_Init_t)(uint32_t appid, bool async);

static pfSteamClient_Init_t orig_SteamClient_Init = nullptr;



static void __fastcall hook_SteamClient_Init(uint32_t appid, bool async) {

    const uint32_t effectiveAppId = (g_spoofSteam == 1)
        ? 480
        : (real_game_appid != 0 ? real_game_appid : appid);
    char msg[192];
    sprintf_s(msg, "hook_SteamClient_Init: requested AppId=%u, forwarding AppId=%u%s.",
              appid, effectiveAppId,
              g_spoofSteam == 1 ? " (Spacewar spoof)" : " (real identity)");
    LogMono(msg);

    if (orig_SteamClient_Init) orig_SteamClient_Init(effectiveAppId, async);

}



// ============================================================

// WriteAbsoluteJmp

// ============================================================

static void WriteAbsoluteJmp(void* target, void* destination) {

    DWORD oldProtect;

    if (VirtualProtect(target, 14, PAGE_EXECUTE_READWRITE, &oldProtect)) {

        uint8_t* patch = (uint8_t*)target;

        patch[0]=0xFF; patch[1]=0x25;

        patch[2]=patch[3]=patch[4]=patch[5]=0x00;

        uint64_t addr = (uint64_t)destination;

        memcpy(patch + 6, &addr, 8);

        VirtualProtect(target, 14, oldProtect, &oldProtect);

        FlushInstructionCache(GetCurrentProcess(), target, 14);

        LogMono("WriteAbsoluteJmp: patch applied.");

    } else {

        LogMono("WriteAbsoluteJmp ERROR: VirtualProtect failed.");

    }

}



// ============================================================

// hooked_ConnectToNameServer

// SDKProxy equivalent: ConnectToNameServer suppression

//

// Instead of connecting to NameServer (which requires regionCode=appId

// GUID in OpAuthenticate and is fragile), we go directly to

// ConnectToRegionMaster with the Photon AppId GUID as the region.

//

// This is safe with WriteAbsoluteJmp (no call-back needed):

// we return the result of ConnectToRegionMaster — the original

// ConnectToNameServer is fully suppressed.

// ============================================================

typedef bool (*pfConnectToNameServer_t)(void* self);

static bool g_cns_hooked = false;



bool __fastcall hooked_ConnectToNameServer(void* self) {

    LogMono("hooked_ConnectToNameServer: redirecting to ConnectToRegionMaster with real server");



    TryResolveSteamIdLazy();

    InjectAuthOnLBC((MonoObject*)self);



    // The server still requires the GUID for connection, but we force that in OpAuthenticate.

    const char* clientRegionName = "eu"; // Default fallback
    typedef void*       (*pf_get_prop)(MonoClass*, const char*);
    typedef MonoMethod* (*pf_get_meth)(void*);

    if (g_mono_object_get_class && g_mono_get_prop && g_mono_get_prop_get) {
        MonoClass* lbcCls = (MonoClass*)g_mono_object_get_class((MonoObject*)self);
        if (lbcCls) {
            void* propCR = ((pf_get_prop)g_mono_get_prop)(lbcCls, "CloudRegion");
            if (propCR) {
                MonoMethod* getCR = ((pf_get_meth)g_mono_get_prop_get)(propCR);
                if (getCR) {
                    MonoString* msCR = (MonoString*)g_mono_runtime_invoke(getCR, (MonoObject*)self, nullptr, nullptr);
                    if (msCR) {
                        std::string nativeCR = MonoStringToStdString(msCR);
                        if (!nativeCR.empty() && nativeCR.find("-") == std::string::npos) {
                            static std::string static_cr;
                            static_cr = nativeCR;
                            clientRegionName = static_cr.c_str();
                        }
                    }
                }
            }
        }
    }

    const char* masterAddr = kPhotonNameServer;
    char logbuf[256]; sprintf_s(logbuf,
        "hooked_ConnectToNameServer: region='%s' master='%s'", clientRegionName, masterAddr);
    LogMono(logbuf);



    if (!g_MonoDomain || !g_mono_str_new || !g_mono_method || !g_mono_runtime_invoke

        || !g_mono_object_get_class || !g_mono_object_new || !g_PhotonRealtime_Img) {

        LogMono("hooked_ConnectToNameServer: Mono API not ready"); return false;

    }



    typedef void*       (*pf_get_prop)(MonoClass*, const char*);

    typedef MonoMethod* (*pf_get_meth)(void*);



    MonoClass* lbcCls = (MonoClass*)g_mono_object_get_class((MonoObject*)self);

    if (!lbcCls) { LogMono("hooked_ConnectToNameServer: cannot get LBC class"); return false; }



    // ── 1. Set MasterServerAddress property directly ──────────────────────────

    if (g_mono_get_prop && g_mono_get_prop_set) {

        void* propMSA = ((pf_get_prop)g_mono_get_prop)(lbcCls, "MasterServerAddress");

        if (propMSA) {

            MonoMethod* setMSA = ((pf_get_meth)g_mono_get_prop_set)(propMSA);

            if (setMSA) {

                MonoString* msAddr = (MonoString*)g_mono_str_new(g_MonoDomain, masterAddr);

                void* a[1] = { msAddr };

                g_mono_runtime_invoke(setMSA, (MonoObject*)self, a, nullptr);

                LogMono("hooked_ConnectToNameServer: set MasterServerAddress OK");

            }

        }

        // ── 2. Set CloudRegion so OpAuthenticate uses the GUID as regionCode ──

        void* propCR = ((pf_get_prop)g_mono_get_prop)(lbcCls, "CloudRegion");

        if (propCR) {

            MonoMethod* setCR = ((pf_get_meth)g_mono_get_prop_set)(propCR);

            if (setCR) {

                MonoString* msCR = (MonoString*)g_mono_str_new(g_MonoDomain, clientRegionName);

                void* a[1] = { msCR };

                g_mono_runtime_invoke(setCR, (MonoObject*)self, a, nullptr);

                LogMono("hooked_ConnectToNameServer: set CloudRegion OK");

            }

        }

    }



    // ── 3. Populate AvailableRegions with a fake Region entry ─────────────────

    // This tells ConnectToRegionMaster(GUID) exactly which server to connect to,

    // instead of letting Photon construct a bogus default URL from the GUID string.

    bool regionInjected = false;

    if (g_mono_get_prop && g_mono_get_prop_get && g_mono_get_prop_set) {

        void* propAR = ((pf_get_prop)g_mono_get_prop)(lbcCls, "AvailableRegions");

        if (propAR) {

            MonoMethod* getter = ((pf_get_meth)g_mono_get_prop_get)(propAR);

            if (getter) {

                MonoObject* excAR = nullptr;

                MonoObject* lst = g_mono_runtime_invoke(getter, (MonoObject*)self, nullptr, &excAR);

                if (lst && !excAR) {

                    MonoClass* lstCls = (MonoClass*)g_mono_object_get_class(lst);

                    // Clear old regions

                    MonoMethod* clrM = (MonoMethod*)g_mono_method(lstCls, "Clear", 0);

                    if (clrM) g_mono_runtime_invoke(clrM, lst, nullptr, nullptr);



                    // Build Region object

                    MonoClass* regCls = (MonoClass*)g_mono_class(g_PhotonRealtime_Img,

                                                                  "Photon.Realtime", "Region");

                    if (regCls) {

                        MonoObject* regObj = (MonoObject*)g_mono_object_new(g_MonoDomain, regCls);

                        // Try 2-arg constructor (code, address) — most Photon versions

                        MonoMethod* ctor2 = (MonoMethod*)g_mono_method(regCls, ".ctor", 2);

                        if (ctor2) {

                            MonoString* msCode = (MonoString*)g_mono_str_new(g_MonoDomain, clientRegionName);

                            MonoString* msAddr2 = (MonoString*)g_mono_str_new(g_MonoDomain, masterAddr);

                            void* ca[2] = { msCode, msAddr2 };

                            g_mono_runtime_invoke(ctor2, regObj, ca, nullptr);

                            LogMono("hooked_ConnectToNameServer: Region .ctor(2) called");

                        } else {

                            // Fallback: set fields directly

                            if (g_mono_get_field && g_mono_set_field_val) {

                                typedef void* (*pf_gf)(MonoClass*, const char*);

                                typedef void  (*pf_sf)(void*, MonoObject*, void*);

                                auto gf = (pf_gf)g_mono_get_field;

                                auto sf = (pf_sf)g_mono_set_field_val;

                                const char* codeNames[] = { "Code", "_code", "code", nullptr };

                                const char* hostNames[] = { "HostAndPort", "Cluster", "_hostAndPort", nullptr };

                                for (auto fn : codeNames) { if (!fn) break;

                                    void* f = gf(regCls, fn); if (!f) continue;

                                    MonoString* ms = (MonoString*)g_mono_str_new(g_MonoDomain, clientRegionName);

                                    sf(f, regObj, &ms); LogMono("Region.Code set"); break; }

                                for (auto fn : hostNames) { if (!fn) break;

                                    void* f = gf(regCls, fn); if (!f) continue;

                                    MonoString* ms = (MonoString*)g_mono_str_new(g_MonoDomain, masterAddr);

                                    sf(f, regObj, &ms); LogMono("Region.HostAndPort set"); break; }

                            }

                        }

                        // Set Ping=1 so region selection considers it valid

                        MonoMethod* setPing = (MonoMethod*)g_mono_method(regCls, "set_Ping", 1);

                        if (setPing) { int p = 1; void* pa[1] = {&p};

                            g_mono_runtime_invoke(setPing, regObj, pa, nullptr); }



                        // Add to list

                        MonoMethod* addM = (MonoMethod*)g_mono_method(lstCls, "Add", 1);

                        if (addM) {

                            void* aa[1] = { regObj };

                            g_mono_runtime_invoke(addM, lst, aa, nullptr);

                            LogMono("hooked_ConnectToNameServer: Region added to AvailableRegions");

                            regionInjected = true;

                        }

                    } else LogMono("hooked_ConnectToNameServer: Region class not found in Photon.Realtime");

                }

            }

        }

    }

    if (!regionInjected) LogMono("hooked_ConnectToNameServer: WARNING AvailableRegions injection failed");



    // ── 4. Call ConnectToRegionMaster(GUID) — will find our fake region ────────

    MonoMethod* mCTRM = nullptr;

    for (int nargs : { 1, 0, -1 }) {

        mCTRM = (MonoMethod*)g_mono_method(lbcCls, "ConnectToRegionMaster", nargs);

        if (mCTRM) break;

    }

    if (!mCTRM) { LogMono("hooked_ConnectToNameServer: ConnectToRegionMaster not found"); return false; }



    MonoString* msRegion = (MonoString*)g_mono_str_new(g_MonoDomain, clientRegionName);

    void* args[1] = { msRegion };

    MonoObject* exc = nullptr;

    MonoObject* result = g_mono_runtime_invoke(mCTRM, (MonoObject*)self, args, &exc);

    if (exc) { LogMono("hooked_ConnectToNameServer: ConnectToRegionMaster threw exception"); return false; }



    bool ret = false;

    if (result) ret = *(bool*)((uint8_t*)result + 2 * sizeof(void*));

    char rb[64]; sprintf_s(rb, "hooked_ConnectToNameServer: ConnectToRegionMaster returned %s",

                            ret ? "true" : "false");

    LogMono(rb);

    return ret;

}





DWORD WINAPI PhotonMonoPatchThread(LPVOID) {

    LogMono("PhotonMonoPatchThread started.");



    HMODULE hMono = nullptr;

    const char* monoCandidates[] = {

        "mono-2.0-bdwgc.dll", "mono.dll", "mono-2.0.dll", "MonoBleedingEdge.dll"

    };

    for (int attempt = 0; attempt < 300 && !hMono; attempt++) {

        for (auto& name : monoCandidates) {

            hMono = GetModuleHandleA(name);

            if (hMono) { LogMono((std::string("Found Mono: ") + name).c_str()); break; }

        }

        if (!hMono) Sleep(100);

    }

    if (!hMono) { LogMono("ERROR: Mono DLL not found."); return 0; }



    g_mono_get_domain  = (pfMono_get_root_domain)          GetProcAddress(hMono, "mono_get_root_domain");

    g_mono_attach      = (pfMono_thread_attach)             GetProcAddress(hMono, "mono_thread_attach");

    g_mono_asm_foreach = (pfMono_assembly_foreach)          GetProcAddress(hMono, "mono_assembly_foreach");

    g_mono_asm_img     = (pfMono_assembly_get_image)        GetProcAddress(hMono, "mono_assembly_get_image");

    g_mono_img_name    = (pfMono_image_get_name)            GetProcAddress(hMono, "mono_image_get_name");

    g_mono_class       = (pfMono_class_from_name)           GetProcAddress(hMono, "mono_class_from_name");

    g_mono_method      = (pfMono_class_get_method_from_name)GetProcAddress(hMono, "mono_class_get_method_from_name");

    g_mono_compile     = (pfMono_compile_method)            GetProcAddress(hMono, "mono_compile_method");

    g_mono_str_new     = (pfMono_string_new)                GetProcAddress(hMono, "mono_string_new");

    g_mono_object_new  = (pfMono_object_new)                GetProcAddress(hMono, "mono_object_new");

    g_mono_runtime_invoke = (pfMono_runtime_invoke)         GetProcAddress(hMono, "mono_runtime_invoke");

    g_mono_object_get_class = (pfMono_object_get_class)     GetProcAddress(hMono, "mono_object_get_class");

    g_mono_get_corlib   = (pfMono_get_corlib)               GetProcAddress(hMono, "mono_get_corlib");

    g_mono_value_box    = (pfMono_value_box)                GetProcAddress(hMono, "mono_value_box");

    g_mono_array_new    = (pfMono_array_new)                GetProcAddress(hMono, "mono_array_new");

    g_mono_array_addr_with_size = (pfMono_array_addr_with_size)GetProcAddress(hMono, "mono_array_addr_with_size");

    g_mono_image_get_table_info = (pfMono_image_get_table_info)GetProcAddress(hMono, "mono_image_get_table_info");

    g_mono_table_info_get_rows = (pfMono_table_info_get_rows)GetProcAddress(hMono, "mono_table_info_get_rows");

    g_mono_class_get    = (pfMono_class_get)                GetProcAddress(hMono, "mono_class_get");

    // Dynamic resolves for properties/fields

    void* get_prop = GetProcAddress(hMono, "mono_class_get_property_from_name");

    void* get_prop_set = GetProcAddress(hMono, "mono_property_get_set_method");

    void* get_prop_get = GetProcAddress(hMono, "mono_property_get_get_method");

    void* get_field = GetProcAddress(hMono, "mono_class_get_field_from_name");

    void* get_field_val = GetProcAddress(hMono, "mono_field_get_value");

    void* set_field_val = GetProcAddress(hMono, "mono_field_set_value");



    g_mono_get_prop = get_prop;

    g_mono_get_prop_set = get_prop_set;

    g_mono_get_prop_get = get_prop_get;

    g_mono_get_field = get_field;

    g_mono_get_field_val = get_field_val;

    g_mono_get_field_val = get_field_val;

    g_mono_set_field_val = set_field_val;

    g_mono_array_new = (pfMono_array_new)GetProcAddress(hMono, "mono_array_new");

    g_mono_array_addr_with_size = (pfMono_array_addr_with_size)GetProcAddress(hMono, "mono_array_addr_with_size");



    if (!g_mono_get_domain || !g_mono_attach || !g_mono_asm_foreach ||

        !g_mono_class || !g_mono_method || !g_mono_compile || !g_mono_object_new || !g_mono_runtime_invoke) {

        LogMono("ERROR: Failed to resolve Mono API."); return 0;

    }

    LogMono("Mono API resolved OK.");



    g_MonoDomain = g_mono_get_domain();

    if (g_MonoDomain) g_mono_attach(g_MonoDomain);

    LogMono("Attached to Mono domain.");



    MonoImage* photonImg = nullptr;

    for (int attempt = 0; attempt < 120 && !photonImg; attempt++) {

        MonoAsmSearch s = { nullptr, "PhotonRealtime" };

        if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &s);
        photonImg = s.result;
        if (!photonImg) Sleep(100);
    }
    if (!photonImg) { LogMono("ERROR: PhotonRealtime image not found."); return 0; }
    g_PhotonRealtime_Img = photonImg;
    LogMono("PhotonRealtime image found!");

    MonoAsmSearch sPun = { nullptr, "PhotonUnityNetworking" };
    if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &sPun);
    g_PhotonPun_Img = sPun.result;

    // Apply the Mono hooks!
    MonoClass* rhClass = (MonoClass*)g_mono_class(photonImg, "Photon.Realtime", "RegionHandler");
    if (rhClass) {
        MonoMethod* mPing = nullptr;
        for (int nargs : { 1, 2, 0, -1 }) {
            mPing = (MonoMethod*)g_mono_method(rhClass, "PingMinimumOfRegions", nargs);
            if (mPing) break;
        }
        if (mPing) {
            void* pingCode = g_mono_compile(mPing);
            if (pingCode) {
                WriteAbsoluteJmp(pingCode, (void*)&hooked_PingMinimumOfRegions);
            }
        }
    }
    MonoClass* lbClass = (MonoClass*)g_mono_class(photonImg, "Photon.Realtime", "LoadBalancingClient");
    if (lbClass) {
        MonoMethod* mNS = (MonoMethod*)g_mono_method(lbClass, "get_NameServerAddress", 0);
        if (mNS) {
            void* nsCode = g_mono_compile(mNS);
            if (nsCode) WriteAbsoluteJmp(nsCode, (void*)&hooked_get_NameServerAddress);
        }
        MonoMethod* mOpAuth = (MonoMethod*)g_mono_method(lbClass, "OpAuthenticate", 4);
        if (mOpAuth) {
            void* authCode = g_mono_compile(mOpAuth);
            if (authCode) WriteAbsoluteJmp(authCode, (void*)&hooked_OpAuthenticate);
        }
        MonoMethod* mOpAuthOnce = (MonoMethod*)g_mono_method(lbClass, "OpAuthenticateOnce", 6);
        if (mOpAuthOnce) {
            void* authCode = g_mono_compile(mOpAuthOnce);
            if (authCode) WriteAbsoluteJmp(authCode, (void*)&hooked_OpAuthenticateOnce);
        }
    }

    // ---- Photon Voice kill-switch for Mono (REPO & other BepInEx games) ----
    // DISABLED: patching PunVoiceClient.Start etc. with hook_PhotonSetAppId
    // (bool __fastcall) breaks Unity main-thread state because the target
    // signatures (void Start()) don't match — stack corruption, main thread
    // wobbles, Photon ACKs don't go out in time, LuxonCore kicks after ~15s.
    // REPO actually worked fine BEFORE this patch set was added, so we're
    // reverting it until we have a signature-correct no-op generator.
#if 0
    {
        typedef const char* (*pfClassGetName_t)(MonoClass*);
        typedef const char* (*pfClassGetNamespace_t)(MonoClass*);
        typedef int         (*pfTableRows_t)(void*);
        HMODULE hMono = GetModuleHandleA("mono-2.0-bdwgc.dll");
        if (!hMono) hMono = GetModuleHandleA("mono.dll");
        pfClassGetName_t      pClassName = hMono ? (pfClassGetName_t)GetProcAddress(hMono, "mono_class_get_name") : nullptr;
        pfClassGetNamespace_t pClassNs   = hMono ? (pfClassGetNamespace_t)GetProcAddress(hMono, "mono_class_get_namespace") : nullptr;
        pfTableRows_t         pTableRows = hMono ? (pfTableRows_t)GetProcAddress(hMono, "mono_table_info_get_rows") : nullptr;

        const char* voiceAsmNames[] = { "PhotonVoice", "PhotonVoice.PUN",
                                         "PhotonVoice.API", "PhotonUnityNetworking" };
        for (const char* an : voiceAsmNames) {
            MonoAsmSearch sVoice = { nullptr, an };
            if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &sVoice);
            MonoImage* voiceImg = sVoice.result;
            if (!voiceImg || !g_mono_image_get_table_info || !pTableRows ||
                !g_mono_class_get || !pClassName || !pClassNs) continue;

            void* tdef = g_mono_image_get_table_info(voiceImg, 2 /* MONO_TABLE_TYPEDEF */);
            if (!tdef) continue;
            int rows = pTableRows(tdef);
            char bHdr[160]; sprintf_s(bHdr, "Scanning voice img '%s' for Recorder/VoiceConnection/PunVoiceClient (rows=%d)", an, rows);
            LogMono(bHdr);

            for (int i = 1; i < rows; i++) {
                MonoClass* cls = g_mono_class_get(voiceImg, i | 0x02000000);
                if (!cls) continue;
                const char* cname = pClassName(cls);
                const char* cns   = pClassNs(cls);
                if (!cname) continue;
                bool isVoiceTarget = (strstr(cname, "PunVoiceClient") != nullptr ||
                                       strstr(cname, "FusionVoiceClient") != nullptr ||
                                       strstr(cname, "VoiceClient") != nullptr ||
                                       strstr(cname, "VoiceConnection") != nullptr ||
                                       strstr(cname, "LoadBalancingTransport") != nullptr ||
                                       strstr(cname, "Recorder") != nullptr);
                if (!isVoiceTarget) continue;

                // Patch EVERY entry point that could spin up voice: lifecycle
                // (Awake/Start/OnEnable) + explicit connect APIs. One of them
                // always runs first on a PunVoiceClient MonoBehaviour and
                // cutting it stops the retry storm.
                const char* targets[] = {
                    "Awake", "Start", "OnEnable",
                    "ConnectAndJoinRoom", "ConnectUsingSettings", "Connect",
                    "ReconnectAndRejoin", "StartRecording"
                };
                int patched = 0;
                for (const char* mname : targets) {
                    for (int nargs : { 0, 1, 2, -1 }) {
                        MonoMethod* m = (MonoMethod*)g_mono_method(cls, mname, nargs);
                        if (!m) continue;
                        void* code = g_mono_compile(m);
                        if (!code) continue;
                        WriteAbsoluteJmp(code, (void*)&hook_PhotonSetAppId);
                        char b[200];
                        sprintf_s(b, "Patched %s.%s.%s(%d) -> no-op (voice kill).",
                                  cns && *cns ? cns : "<global>", cname, mname, nargs);
                        LogMono(b);
                        ++patched;
                        break;
                    }
                }
                if (!patched) {
                    char b[200]; sprintf_s(b, "WARN: found %s.%s but patched 0 methods.",
                                           cns && *cns ? cns : "<global>", cname);
                    LogMono(b);
                }
            }
        }
    }
#endif

    return 0;
}

static bool __fastcall hook_PhotonSetAppId(void* self) {
    LogMono("hook_PhotonSetAppId: Prevented game from overwriting AppId!");
    return false; // Prevent execution and return false
}

// ============================================================
// Lobby Emulation Hooks Removed (Relying on Spacewar AppId 480 instead)
// ============================================================

DWORD WINAPI SteamManagerPatchThread(LPVOID) {
    LogMono("SteamManagerPatchThread started.");
    for (int i = 0; i < 200 && (!g_mono_compile || !g_mono_class || !g_mono_method || !g_mono_asm_foreach); i++) Sleep(100);
    if (!g_mono_compile || !g_mono_class || !g_mono_method || !g_mono_asm_foreach) return 0;
    if (g_mono_attach && g_MonoDomain) g_mono_attach(g_MonoDomain);
    MonoImage* asmImg = nullptr;
    for (int attempt = 0; attempt < 600 && !asmImg; attempt++) { // Wait up to 60 seconds
        MonoAsmSearch s = { nullptr, "Assembly-CSharp" };
        if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &s);
        asmImg = s.result;
        if (!asmImg) Sleep(100);
    }
    if (asmImg) {
        // 1. Hook SendSteamAuthTicket (only if enabled in ini)
        char exePath[MAX_PATH];
        GetModuleFileNameA(NULL, exePath, MAX_PATH);
        std::string iniPath = exePath;
        iniPath = iniPath.substr(0, iniPath.find_last_of("\\/")) + "\\photon_crack.ini";
        int spoofSteam = GetPrivateProfileIntA("Photon", "SpoofSteamAuth", 0, iniPath.c_str());
        if (spoofSteam == 1) {
            MonoClass* smCls = (MonoClass*)g_mono_class(asmImg, "", "SteamManager");
            if (smCls) {
                // Hook SendSteamAuthTicket (0 params usually)
                MonoMethod* mSend = (MonoMethod*)g_mono_method(smCls, "SendSteamAuthTicket", 0);
                if (!mSend) mSend = (MonoMethod*)g_mono_method(smCls, "SendSteamAuthTicket", -1); // try any if 0 fails
                if (mSend) {
                    void* native = g_mono_compile(mSend);
                    if (native) WriteAbsoluteJmp(native, (void*)&hooked_SteamManager_SendSteamAuthTicket);
                }
                // Hook GetSteamAuthTicket (1 param usually)
                MonoMethod* mGet = (MonoMethod*)g_mono_method(smCls, "GetSteamAuthTicket", 1);
                if (!mGet) mGet = (MonoMethod*)g_mono_method(smCls, "GetSteamAuthTicket", -1); // try any if 1 fails
                if (mGet) {
                    void* native = g_mono_compile(mGet);
                    if (native) WriteAbsoluteJmp(native, (void*)&hooked_SteamManager_SendSteamAuthTicket);
                }
            }

            // Hook SteamClient.Init for Facepunch Steamworks to force AppId 480 (fixes Lobby AccessDenied)
            MonoImage* fpImg = nullptr;
            for (int fpAttempt = 0; fpAttempt < 600 && !fpImg; fpAttempt++) { // Wait up to 60 seconds for Facepunch to load
                MonoAsmSearch fs = { nullptr, "Facepunch.Steamworks.Win64" };
                if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &fs);
                fpImg = fs.result;
                if (!fpImg) {
                    fs.needle = "Facepunch.Steamworks";
                    if (g_mono_asm_foreach) g_mono_asm_foreach(asm_search_cb, &fs);
                    fpImg = fs.result;
                }
                if (!fpImg) Sleep(100);
            }
            
            if (fpImg) {
                  MonoClass* slmCls = (MonoClass*)g_mono_class(asmImg, "", "SteamLobbyManager");
                  if (slmCls) {
                      MonoMethod* mHost = (MonoMethod*)g_mono_method(slmCls, "HostLobby", 1);
                      if (mHost) {
                          void* pHost = g_mono_compile(mHost);
                          if (pHost) {
                              uint8_t retOp = 0xC3;
                              DWORD op;
                              if (VirtualProtect(pHost, 1, PAGE_EXECUTE_READWRITE, &op)) {
                                  *(uint8_t*)pHost = retOp;
                                  VirtualProtect(pHost, 1, op, &op);
                                  FlushInstructionCache(GetCurrentProcess(), pHost, 1);
                                  LogMono("Patched SteamLobbyManager.HostLobby to safe RET!");
                              }
                          }
                      }
                  }

                  MonoClass* scCls = (MonoClass*)g_mono_class(fpImg, "Steamworks", "SteamClient");
                if (scCls) {
                    MonoMethod* mInit = (MonoMethod*)g_mono_method(scCls, "Init", 2);
                    if (mInit) {
                        void* native = g_mono_compile(mInit);
                        if (native) {
                            MH_CreateHook(native, (LPVOID)&hook_SteamClient_Init, (LPVOID*)&orig_SteamClient_Init);
                            MH_EnableHook(native);
                            LogMono("SteamManagerPatchThread: Hooked SteamClient.Init (AppId forced to 480).");
                        }
                    }
                }
            }
        }

        // 2. Global scan for PhotonSetAppId
        typedef void* (*pf_get_methods)(MonoClass*, void**);
        typedef const char* (*pf_get_name)(MonoMethod*);
        HMODULE hMono = GetModuleHandleA("mono-2.0-bdwgc.dll");
        if (!hMono) hMono = GetModuleHandleA("mono.dll");
        if (!hMono) hMono = GetModuleHandleA("mono-2.0.dll");
        if (!hMono) hMono = GetModuleHandleA("MonoBleedingEdge.dll");

        pf_get_methods fnGetMethods = hMono ? (pf_get_methods)GetProcAddress(hMono, "mono_class_get_methods") : nullptr;
        pf_get_name fnGetName = hMono ? (pf_get_name)GetProcAddress(hMono, "mono_method_get_name") : nullptr;

        if (g_mono_image_get_table_info && g_mono_table_info_get_rows && g_mono_class_get && fnGetMethods && fnGetName) {
            const void* typeTable = g_mono_image_get_table_info(asmImg, 2); // MONO_TABLE_TYPEDEF = 2
            if (typeTable) {
                int rows = g_mono_table_info_get_rows(typeTable);
                for (int i = 1; i <= rows; i++) {
                    MonoClass* cls = g_mono_class_get(asmImg, i | 0x02000000); // MONO_TOKEN_TYPE_DEF
                    if (cls) {
                        void* iter = nullptr;
                        MonoMethod* method;
                        while ((method = (MonoMethod*)fnGetMethods(cls, &iter)) != nullptr) {
                            const char* name = fnGetName(method);
                            if (name && strstr(name, "PhotonSetAppId")) {
                                void* native = g_mono_compile(method);
                                if (native) {
                                    WriteAbsoluteJmp(native, (void*)&hook_PhotonSetAppId);
                                    LogMono("Disabled PhotonSetAppId globally in Assembly-CSharp!");
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return 0;
}

// ============================================================
// SteamAPI Hooks
// ============================================================
    // g_spoofSteam is now globally declared at top
typedef bool (*pfSteamAPI_Init_t)();
static pfSteamAPI_Init_t orig_SteamAPI_Init = nullptr;

// ============================================================
// Safe Matchmaking / ISteamMatchmaking Emulator for Facepunch
// When user does not own the game on Steam, SteamMatchmaking
// interface pointer is NULL and calling methods crashes steam_api64.dll.
// ============================================================
static uint64_t g_FakeLobbyId = 109775241000000000ULL;
static std::string g_FakeLobbyRoomName = "";
static std::string g_FakeLobbyRegion = "eu";

// Forward declarations for the FULL-mode lobby emulation (defined further
// down, next to ApplySpacewarAppIdBeforeInit).
static uint64_t SynthesizeLobbyId();
static void FireLobbyCreated(uint64_t lobbyId);
static uint64_t FireLobbyCreatedWithCall(uint64_t lobbyId);
static void FireLobbyEnter(uint64_t lobbyId);

static int __fastcall fake_GetFavoriteGameCount(void* self) { return 0; }
static bool __fastcall fake_GetFavoriteGame(void* self, int iGame, uint32_t* pnAppID, uint32_t* pnIP, uint16_t* pnConnPort, uint16_t* pnQueryPort, uint32_t* punFlags, uint32_t* pRTime32LastPlayedOnServer) { return false; }
static int __fastcall fake_AddFavoriteGame(void* self, uint32_t nAppID, uint32_t nIP, uint16_t nConnPort, uint16_t nQueryPort, uint32_t unFlags, uint32_t rTime32LastPlayedOnServer) { return 0; }
static bool __fastcall fake_RemoveFavoriteGame(void* self, uint32_t nAppID, uint32_t nIP, uint16_t nConnPort, uint16_t nQueryPort, uint32_t unFlags) { return false; }
static uint64_t __fastcall fake_RequestLobbyList(void* self) { return 0; }
static void __fastcall fake_AddRequestLobbyListStringFilter(void* self, const char* pchKeyToMatch, const char* pchValueToMatch, int eComparisonType) {}
static void __fastcall fake_AddRequestLobbyListNumericalFilter(void* self, const char* pchKeyToMatch, int nValueToMatch, int eComparisonType) {}
static void __fastcall fake_AddRequestLobbyListNearValueFilter(void* self, const char* pchKeyToMatch, int nValueToBeCloseTo) {}
static void __fastcall fake_AddRequestLobbyListFilterSlotsAvailable(void* self, int nSlotsAvailable) {}
static void __fastcall fake_AddRequestLobbyListDistanceFilter(void* self, int eLobbyDistanceFilter) {}
static void __fastcall fake_AddRequestLobbyListResultCountFilter(void* self, int cMaxResults) {}
static void __fastcall fake_AddRequestLobbyListCompatibleMembersFilter(void* self, uint64_t steamIDLobby) {}
static void* __fastcall fake_GetLobbyByIndex(void* self, void* retVal, int iLobby) {
    if (retVal) *(uint64_t*)retVal = 0;
    return retVal;
}
static uint64_t __fastcall fake_CreateLobby(void* self, int eLobbyType, int cMaxMembers) {
    if (g_lobbyMode == 2) {
        if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
        uint64_t hCall = FireLobbyCreatedWithCall(g_synthLobbyId);
        FireLobbyEnter(g_synthLobbyId);
        char b[200]; sprintf_s(b,
            "[LOBBY-FULL] fake_CreateLobby -> synth lobby 0x%016llX, hAsyncCall=0x%016llX",
            (unsigned long long)g_synthLobbyId, (unsigned long long)hCall);
        LogMain(b);
        return hCall;
    }
    LogMain("fake_CreateLobby: safe dummy call invoked.");
    return 1;
}
static uint64_t __fastcall fake_JoinLobby(void* self, uint64_t steamIDLobby) {
    if (g_lobbyMode == 2) {
        uint64_t target = g_joinLobbyId ? g_joinLobbyId : steamIDLobby;
        char b[160]; sprintf_s(b, "[LOBBY-FULL] fake_JoinLobby -> entering 0x%016llX", (unsigned long long)target);
        LogMain(b);
        FireLobbyEnter(target);
    }
    return 1;
}
static void NotifySteamBridgeHost();
static void __fastcall fake_LeaveLobby(void* self, uint64_t steamIDLobby) {
    LogMain("fake_LeaveLobby: left lobby.");
    NotifySteamBridgeHost();
}
static bool __fastcall fake_InviteUserToLobby(void* self, uint64_t steamIDLobby, uint64_t steamIDInvitee) { return false; }
static int __fastcall fake_GetNumLobbyMembers(void* self, uint64_t steamIDLobby) { return 1; }
static void* __fastcall fake_GetLobbyMemberByIndex(void* self, void* retVal, uint64_t steamIDLobby, int iMember) {
    TryResolveSteamIdLazy();
    if (retVal) *(uint64_t*)retVal = g_LiveSteamId ? g_LiveSteamId : 76561199039550522ULL;
    return retVal;
}
static const char* __fastcall fake_GetLobbyData(void* self, uint64_t steamIDLobby, const char* pchKey) {
    if (pchKey) {
        if (_stricmp(pchKey, "RoomName") == 0) return g_FakeLobbyRoomName.c_str();
        if (_stricmp(pchKey, "Region") == 0) return g_FakeLobbyRegion.c_str();
        if (_stricmp(pchKey, "HasPassword") == 0) return "0";
    }
    return "";
}
static bool __fastcall fake_SetLobbyData(void* self, uint64_t steamIDLobby, const char* pchKey, const char* pchValue) {
    if (pchKey && pchValue) {
        if (_stricmp(pchKey, "RoomName") == 0) g_FakeLobbyRoomName = pchValue;
        if (_stricmp(pchKey, "Region") == 0) g_FakeLobbyRegion = pchValue;
    }
    return true;
}
static int __fastcall fake_GetLobbyDataCount(void* self, uint64_t steamIDLobby) { return 0; }
static bool __fastcall fake_GetLobbyDataByIndex(void* self, uint64_t steamIDLobby, int iLobbyData, char* pchKey, int cchKeyBufferSize, char* pchValue, int cchValueBufferSize) { return false; }
static bool __fastcall fake_DeleteLobbyData(void* self, uint64_t steamIDLobby, const char* pchKey) { return true; }
static const char* __fastcall fake_GetLobbyMemberData(void* self, uint64_t steamIDLobby, uint64_t steamIDUser, const char* pchKey) { return ""; }
static void __fastcall fake_SetLobbyMemberData(void* self, uint64_t steamIDLobby, const char* pchKey, const char* pchValue) {}
static bool __fastcall fake_SendLobbyChatMsg(void* self, uint64_t steamIDLobby, const void* pvMsgBody, int cubMsgBody) { return true; }
static int __fastcall fake_GetLobbyChatEntry(void* self, uint64_t steamIDLobby, int iChatID, void* pSteamIDUser, void* pvData, int cubData, int* peChatEntryType) { return 0; }
static bool __fastcall fake_RequestLobbyData(void* self, uint64_t steamIDLobby) { return true; }
static void __fastcall fake_SetLobbyGameServer(void* self, uint64_t steamIDLobby, uint32_t unGameServerIP, uint16_t unGameServerPort, uint64_t steamIDGameServer) {}
static bool __fastcall fake_GetLobbyGameServer(void* self, uint64_t steamIDLobby, uint32_t* punGameServerIP, uint16_t* punGameServerPort, void* psteamIDGameServer) { return false; }
static bool __fastcall fake_SetLobbyMemberLimit(void* self, uint64_t steamIDLobby, int cMaxMembers) { return true; }
static int __fastcall fake_GetLobbyMemberLimit(void* self, uint64_t steamIDLobby) { return 4; }
static bool __fastcall fake_SetLobbyType(void* self, uint64_t steamIDLobby, int eLobbyType) { return true; }
static bool __fastcall fake_SetLobbyJoinable(void* self, uint64_t steamIDLobby, bool bLobbyJoinable) { return true; }
static void* __fastcall fake_GetLobbyOwner(void* self, void* retVal, uint64_t steamIDLobby) {
    TryResolveSteamIdLazy();
    if (retVal) *(uint64_t*)retVal = g_LiveSteamId ? g_LiveSteamId : 76561199039550522ULL;
    return retVal;
}
static bool __fastcall fake_SetLobbyOwner(void* self, uint64_t steamIDLobby, uint64_t steamIDNewOwner) { return true; }
static bool __fastcall fake_SetLinkedLobby(void* self, uint64_t steamIDLobby, uint64_t steamIDLobbyDependent) { return true; }

static void* g_fakeMatchmakingVTable[38] = {
    (void*)&fake_GetFavoriteGameCount,
    (void*)&fake_GetFavoriteGame,
    (void*)&fake_AddFavoriteGame,
    (void*)&fake_RemoveFavoriteGame,
    (void*)&fake_RequestLobbyList,
    (void*)&fake_AddRequestLobbyListStringFilter,
    (void*)&fake_AddRequestLobbyListNumericalFilter,
    (void*)&fake_AddRequestLobbyListNearValueFilter,
    (void*)&fake_AddRequestLobbyListFilterSlotsAvailable,
    (void*)&fake_AddRequestLobbyListDistanceFilter,
    (void*)&fake_AddRequestLobbyListResultCountFilter,
    (void*)&fake_AddRequestLobbyListCompatibleMembersFilter,
    (void*)&fake_GetLobbyByIndex,
    (void*)&fake_CreateLobby,
    (void*)&fake_JoinLobby,
    (void*)&fake_LeaveLobby,
    (void*)&fake_InviteUserToLobby,
    (void*)&fake_GetNumLobbyMembers,
    (void*)&fake_GetLobbyMemberByIndex,
    (void*)&fake_GetLobbyData,
    (void*)&fake_SetLobbyData,
    (void*)&fake_GetLobbyDataCount,
    (void*)&fake_GetLobbyDataByIndex,
    (void*)&fake_DeleteLobbyData,
    (void*)&fake_GetLobbyMemberData,
    (void*)&fake_SetLobbyMemberData,
    (void*)&fake_SendLobbyChatMsg,
    (void*)&fake_GetLobbyChatEntry,
    (void*)&fake_RequestLobbyData,
    (void*)&fake_SetLobbyGameServer,
    (void*)&fake_GetLobbyGameServer,
    (void*)&fake_SetLobbyMemberLimit,
    (void*)&fake_GetLobbyMemberLimit,
    (void*)&fake_SetLobbyType,
    (void*)&fake_SetLobbyJoinable,
    (void*)&fake_GetLobbyOwner,
    (void*)&fake_SetLobbyOwner,
    (void*)&fake_SetLinkedLobby
};

static void* g_fakeMatchmakingInstance = (void*)&g_fakeMatchmakingVTable;

typedef void* (*pfSteamAPI_SteamMatchmaking_v009_t)();
static pfSteamAPI_SteamMatchmaking_v009_t orig_SteamAPI_SteamMatchmaking_v009 = nullptr;

static void* hooked_SteamAPI_SteamMatchmaking_v009() {
    // Always try to return the REAL Steam Matchmaking iface running under
    // the Spacewar spoof. That way GetLobbyOwner / GetLobbyData / member
    // enumeration naturally reflect the live Spacewar lobby SteamBridge
    // created — no hand-maintained emulation of 30+ accessors.
    //
    // CreateLobby and JoinLobby are the two calls where we need to lie,
    // and those are intercepted at the flat-export level in
    // hooked_SteamAPI_ISteamMatchmaking_CreateLobby /
    // hooked_SteamAPI_ISteamMatchmaking_JoinLobby below. Returning the real
    // iface is safe because those flat-export hooks run before the vtable
    // call reaches Steam internals.
    void* iface = nullptr;
    __try {
        if (orig_SteamAPI_SteamMatchmaking_v009)
            iface = orig_SteamAPI_SteamMatchmaking_v009();
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        iface = nullptr;
    }
    if (iface) return iface;
    LogMain("hooked_SteamAPI_SteamMatchmaking_v009: NULL/crashed -> returning safe dummy interface.");
    return (void*)&g_fakeMatchmakingInstance;
}

typedef uint64_t (*pfSteamAPI_ISteamMatchmaking_CreateLobby_t)(void* self, void* arg2, void* arg3, void* arg4);
static pfSteamAPI_ISteamMatchmaking_CreateLobby_t orig_SteamAPI_ISteamMatchmaking_CreateLobby = nullptr;

typedef uint64_t (*pfSteamAPI_ISteamMatchmaking_JoinLobby_t)(void* self, void* arg2, void* arg3, void* arg4);
static pfSteamAPI_ISteamMatchmaking_JoinLobby_t orig_SteamAPI_ISteamMatchmaking_JoinLobby = nullptr;

// GetLobbyOwner / GetNumLobbyMembers / GetLobbyMemberByIndex overrides.
// The game process runs under its real AppID so it cannot see the Spacewar
// lobby SteamBridge created — the real Steam call would return 0. We serve
// the answer directly from the bridge metadata so the game's ownership
// check ("my SteamID == lobby owner?") passes.
typedef uint64_t (*pfGetLobbyOwner_t)(void* self, uint64_t steamIDLobby);
static pfGetLobbyOwner_t orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner = nullptr;

static uint64_t CurrentUserSteamId() {
    // Resolve via the real exported SteamUser accessor; falls back to the
    // template id Payload has used elsewhere.
    HMODULE m = GetSteamApiModule();
    if (m) {
        typedef void* (*pfUser_t)();
        typedef uint64_t (*pfGetId_t)(void*);
        for (const char* v : { "SteamAPI_SteamUser_v023", "SteamAPI_SteamUser_v022",
                                "SteamAPI_SteamUser_v021", "SteamAPI_SteamUser_v020" }) {
            auto f = (pfUser_t)GetProcAddress(m, v);
            if (!f) continue;
            void* user = nullptr;
            __try { user = f(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
            if (!user) continue;
            auto g = (pfGetId_t)GetProcAddress(m, "SteamAPI_ISteamUser_GetSteamID");
            if (!g) continue;
            uint64_t sid = 0;
            __try { sid = g(user); } __except (EXCEPTION_EXECUTE_HANDLER) {}
            if (sid) return sid;
        }
    }
    return g_LiveSteamId ? g_LiveSteamId : 76561199039550522ULL;
}

static uint64_t g_lastInviteFriendSteamId = 0;
static bool g_lastNotifiedIsHost = true;
static uint64_t g_lastNotifiedHostSteamId = 0;

static bool IsLocalMultiInstance() {
    char buf[16] = {};
    return GetEnvironmentVariableA("PHOTON_LOCAL_MULTI", buf, sizeof(buf)) > 0 && buf[0] == '1';
}

static void WaitSteamBridgeCmdConsumed() {
    for (int i = 0; i < 250; i++) {
        if (GetFileAttributesA("C:\\Users\\Public\\bridge_cmd.txt") == INVALID_FILE_ATTRIBUTES)
            break;
        Sleep(1);
    }
}

static void NotifySteamBridgeHost() {
    g_lobbyRoleJoin = false;
    g_bridgeIsHost = true;
    g_bridgeHostSteamId = 0;
    if (IsLocalMultiInstance()) return;
    if (g_lastNotifiedIsHost && g_lastNotifiedHostSteamId == 0) return;
    g_lastNotifiedIsHost = true;
    g_lastNotifiedHostSteamId = 0;

    FILE* f = nullptr;
    fopen_s(&f, "C:\\Users\\Public\\bridge_cmd.tmp", "w");
    if (f) {
        fprintf(f, "HOST 0 0\n");
        fclose(f);
        MoveFileExA("C:\\Users\\Public\\bridge_cmd.tmp", "C:\\Users\\Public\\bridge_cmd.txt", MOVEFILE_REPLACE_EXISTING);
        WaitSteamBridgeCmdConsumed();
        LogMain("[LOBBY-BRIDGE] Sent dynamic HOST command (acknowledged)");
    }
}

static void NotifySteamBridgeJoin(uint64_t hostSteamId, uint64_t lobbyId) {
    if (!hostSteamId) return;
    uint64_t myId = CurrentUserSteamId();
    if (myId && hostSteamId == myId) {
        return;
    }
    g_lobbyRoleJoin = true;
    g_bridgeIsHost = false;
    g_bridgeHostSteamId = hostSteamId;
    if (lobbyId) g_joinLobbyId = lobbyId;
    if (IsLocalMultiInstance()) return;
    if (!g_lastNotifiedIsHost && g_lastNotifiedHostSteamId == hostSteamId) return;
    g_lastNotifiedIsHost = false;
    g_lastNotifiedHostSteamId = hostSteamId;

    FILE* f = nullptr;
    fopen_s(&f, "C:\\Users\\Public\\bridge_cmd.tmp", "w");
    if (f) {
        fprintf(f, "JOIN %llu %llu\n", (unsigned long long)hostSteamId, (unsigned long long)lobbyId);
        fclose(f);
        MoveFileExA("C:\\Users\\Public\\bridge_cmd.tmp", "C:\\Users\\Public\\bridge_cmd.txt", MOVEFILE_REPLACE_EXISTING);
        WaitSteamBridgeCmdConsumed();
        char log[180];
        sprintf_s(log, "[LOBBY-BRIDGE] Sent dynamic JOIN command (acknowledged): host=%llu lobby=0x%llX",
                  (unsigned long long)hostSteamId, (unsigned long long)lobbyId);
        LogMain(log);
    }
}

static uint64_t hooked_SteamAPI_ISteamMatchmaking_GetLobbyOwner(void* self, uint64_t steamIDLobby) {
    uint64_t realOwner = 0;
    __try {
        if (orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner && (steamIDLobby >> 48) != 0xC0DEULL)
            realOwner = orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner(self, steamIDLobby);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        realOwner = 0;
    }
    if (realOwner != 0) {
        uint64_t myId = CurrentUserSteamId();
        if (myId && realOwner != myId) {
            NotifySteamBridgeJoin(realOwner, steamIDLobby);
        }
        return realOwner;
    }
    if (steamIDLobby && (steamIDLobby == g_bridgeLobbyId || steamIDLobby == g_joinLobbyId || steamIDLobby == g_synthLobbyId)) {
        uint64_t owner = g_bridgeIsHost ? CurrentUserSteamId()
                                         : (g_bridgeHostSteamId ? g_bridgeHostSteamId
                                                                 : (g_lastInviteFriendSteamId ? g_lastInviteFriendSteamId : CurrentUserSteamId()));
        char b[200];
        sprintf_s(b, "[LOBBY-BRIDGE] GetLobbyOwner(0x%016llX) -> %llu (synth)",
                  (unsigned long long)steamIDLobby, (unsigned long long)owner);
        LogMain(b);
        return owner;
    }
    return 0;
}

typedef int (*pfGetNumLobbyMembers_t)(void* self, uint64_t steamIDLobby);
static pfGetNumLobbyMembers_t orig_SteamAPI_ISteamMatchmaking_GetNumLobbyMembers = nullptr;
static int hooked_SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(void* self, uint64_t steamIDLobby) {
    __try {
        if (orig_SteamAPI_ISteamMatchmaking_GetNumLobbyMembers && (steamIDLobby >> 48) != 0xC0DEULL) {
            int n = orig_SteamAPI_ISteamMatchmaking_GetNumLobbyMembers(self, steamIDLobby);
            if (n > 0) return n;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return 1;
}

typedef uint64_t (*pfGetLobbyMemberByIndex_t)(void* self, uint64_t steamIDLobby, int iMember);
static pfGetLobbyMemberByIndex_t orig_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex = nullptr;
static uint64_t hooked_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(void* self, uint64_t steamIDLobby, int iMember) {
    __try {
        if (orig_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex && (steamIDLobby >> 48) != 0xC0DEULL) {
            uint64_t m = orig_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex(self, steamIDLobby, iMember);
            if (m != 0) return m;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return CurrentUserSteamId();
}
static uint64_t hooked_SteamAPI_ISteamMatchmaking_JoinLobby(void* self, void* arg2, void* arg3, void* arg4) {
    // ICF guard: SteamAPI_ISteamClient_GetISteamGameServerStats(self, hUser, hPipe, pchVersion)
    if (arg4 && (uintptr_t)arg4 >= 0x10000 && (uintptr_t)arg4 <= 0x7FFFFFFFFFFFULL) {
        if (orig_SteamAPI_ISteamMatchmaking_JoinLobby)
            return orig_SteamAPI_ISteamMatchmaking_JoinLobby(self, arg2, arg3, arg4);
        return 0;
    }

    uint64_t steamIDLobby = (uint64_t)arg2;
    uint64_t target = steamIDLobby;
    if (g_lobbyRoleJoin && g_joinLobbyId) {
        target = g_joinLobbyId;
    } else if (g_bridgeLobbyId && (!steamIDLobby || steamIDLobby == g_synthLobbyId)) {
        target = g_bridgeLobbyId;
    }

    if (target != steamIDLobby) {
        char b[160];
        sprintf_s(b, "[LOBBY-BRIDGE] JoinLobby rewrite 0x%016llX -> 0x%016llX",
                  (unsigned long long)steamIDLobby, (unsigned long long)target);
        LogMain(b);
    }

    uint64_t hostSteamId = 0;
    if (orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner) {
        __try {
            hostSteamId = orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner(self, target);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (!hostSteamId && g_lastInviteFriendSteamId) hostSteamId = g_lastInviteFriendSteamId;
    if (hostSteamId) NotifySteamBridgeJoin(hostSteamId, target);

    __try {
        if (orig_SteamAPI_ISteamMatchmaking_JoinLobby)
            return orig_SteamAPI_ISteamMatchmaking_JoinLobby(self, (void*)target, arg3, arg4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMain("hooked JoinLobby: orig crashed -> faking LobbyEnter.");
    }
    FireLobbyEnter(target);
    return 1;
}

static uint64_t hooked_SteamAPI_ISteamMatchmaking_CreateLobby(void* self, void* arg2, void* arg3, void* arg4) {
    // ICF guard: SteamAPI_ISteamClient_GetISteamUserStats(self, hUser, hPipe, pchVersion)
    if (arg4 && (uintptr_t)arg4 >= 0x10000 && (uintptr_t)arg4 <= 0x7FFFFFFFFFFFULL) {
        if (orig_SteamAPI_ISteamMatchmaking_CreateLobby)
            return orig_SteamAPI_ISteamMatchmaking_CreateLobby(self, arg2, arg3, arg4);
        return 0;
    }

    NotifySteamBridgeHost();

    int eLobbyType = (int)(intptr_t)arg2;
    int cMaxMembers = (int)(intptr_t)arg3;
    if (g_lobbyMode == 2) {
        if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
        uint64_t hCall = FireLobbyCreatedWithCall(g_synthLobbyId);
        FireLobbyEnter(g_synthLobbyId);
        char b[220];
        sprintf_s(b, "[LOBBY-FULL] CreateLobby intercepted (type=%d, max=%d) -> synth 0x%016llX hCall=0x%016llX",
                  eLobbyType, cMaxMembers, (unsigned long long)g_synthLobbyId, (unsigned long long)hCall);
        LogMain(b);
        return hCall;
    }
    if (!self || self == (void*)&g_fakeMatchmakingInstance) {
        LogMain("hooked_SteamAPI_ISteamMatchmaking_CreateLobby: using dummy lobby creation.");
        return 1;
    }
    // LIGHT / MEDIUM: passthrough + runtime probe.
    __try {
        if (orig_SteamAPI_ISteamMatchmaking_CreateLobby)
            return orig_SteamAPI_ISteamMatchmaking_CreateLobby(self, arg2, arg3, arg4);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMain("hooked_SteamAPI_ISteamMatchmaking_CreateLobby: orig call crashed -> auto-upgrading to FULL.");
        g_lobbyMode = 2;
        if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
        uint64_t hCall = FireLobbyCreatedWithCall(g_synthLobbyId);
        FireLobbyEnter(g_synthLobbyId);
        return hCall;
    }
    return 1;
}

// ============================================================
// Full-emulation lobby: synthetic lobby IDs + injected callbacks.
// Only active when g_lobbyMode == 2 (FULL).
//
// The idea: the game expects CreateLobby to resolve via a LobbyCreated_t
// async callback (id 513), then an entering callback LobbyEnter_t (id 504).
// Facepunch drains these via SteamAPI_ManualDispatch_GetNextCallback. We
// intercept that call to also return our synthetic messages, so the game
// behaves as if Steam had answered.
// ============================================================
struct FakeCbMsg {
    int32_t m_hSteamUser;
    int32_t m_iCallback;
    std::vector<uint8_t> payload;
};
static std::deque<FakeCbMsg> g_fakeCbs;
static CRITICAL_SECTION g_fakeCbsCs;
static bool g_fakeCbsCsInit = false;
static uint8_t g_fakeCbBuf[512]; // returned by hook; stays alive until next call

static void EnsureFakeCbsCs() {
    if (!g_fakeCbsCsInit) { InitializeCriticalSection(&g_fakeCbsCs); g_fakeCbsCsInit = true; }
}

static void QueueFakeCallback(int32_t callbackId, const void* data, size_t sz) {
    EnsureFakeCbsCs();
    EnterCriticalSection(&g_fakeCbsCs);
    FakeCbMsg m;
    m.m_hSteamUser = 1;
    m.m_iCallback  = callbackId;
    m.payload.assign((const uint8_t*)data, (const uint8_t*)data + sz);
    g_fakeCbs.push_back(std::move(m));
    LeaveCriticalSection(&g_fakeCbsCs);
}

// Steam SDK structures we mirror by name/layout for callback injection.
#pragma pack(push, 8)
struct ILobbyCreated_t {
    int32_t  m_eResult;   // EResult: 1 = k_EResultOK
    uint64_t m_ulSteamIDLobby;
};
struct ILobbyEnter_t {
    uint64_t m_ulSteamIDLobby;
    uint32_t m_rgfChatPermissions;
    uint8_t  m_bLocked;
    uint32_t m_EChatRoomEnterResponse;
};
struct ICallbackMsg_t {
    int32_t   m_hSteamUser;
    int       m_iCallback;
    uint8_t*  m_pubParam;
    int       m_cubParam;
};
// SteamAPICallCompleted_t (callback id 703). Facepunch's CreateLobbyAsync
// awaits THIS, not the raw LobbyCreated_t broadcast. Without it the Task
// resolves to null and REPO logs "Lobby created but not correctly instantiated".
struct ISteamAPICallCompleted_t {
    uint64_t m_hAsyncCall;   // SteamAPICall_t
    int32_t  m_iCallback;    // actual result callback id (e.g. 513)
    uint32_t m_cubParam;     // sizeof of the result struct
};
#pragma pack(pop)

// Pending async results we have to serve via GetAPICallResult when Facepunch
// asks for them by hAsyncCall.
struct PendingApiResult {
    uint64_t hCall;
    int32_t  iCallback;
    std::vector<uint8_t> payload;
};
static std::deque<PendingApiResult> g_pendingApiResults;
static uint64_t g_nextFakeApiCall = 0x10000000ULL;

static uint64_t SynthesizeLobbyId() {
    // Prefer the LIVE Spacewar lobby id SteamBridge published. That is a
    // real Steam lobby, so GetLobbyOwner / GetLobbyData passthrough answers
    // match, the shift+tab "Join Game" button lights up on friends' Steam,
    // and clicking it launches the friend's game with "+connect_lobby <id>"
    // natively (no custom plumbing needed).
    if (g_bridgeLobbyId) return g_bridgeLobbyId;
    if (g_joinLobbyId)   return g_joinLobbyId;
    // Fallback: synthetic id only used when SteamBridge is absent. Marker
    // 0xC0DE in the upper 16 bits keeps us well clear of Valve's SteamID
    // ranges. Not routable across machines — real multiplayer needs the
    // Spacewar lobby above.
    uint64_t pid  = (uint64_t)GetCurrentProcessId() & 0xFFFF;
    uint64_t tick = (uint64_t)GetTickCount64() & 0xFFFFFFFF;
    return (0xC0DEULL << 48) | (pid << 32) | tick;
}

// Publish Steam Rich Presence "connect" so a friend's shift+tab overlay
// shows "Join Game" and clicks launch REPO (or whatever) with
// "+connect_lobby <hex>" in the cmdline. The command line then feeds back
// into ParseCommandLineForConnect on the friend's machine, so the whole
// invite flow is autonomous — no Loader needed on the friend side if the
// Payload is loaded via BepInEx/winhttp.dll.
static void PublishRichPresenceConnect(uint64_t lobbyId) {
    HMODULE m = GetSteamApiModule();
    if (!m) return;
    const char* ifaceVersions[] = {
        "SteamAPI_SteamFriends_v017", "SteamAPI_SteamFriends_v018",
        "SteamAPI_SteamFriends_v019", "SteamAPI_SteamFriends_v016",
    };
    typedef void* (*pfGetFriends_t)();
    typedef bool (*pfSetRich_t)(void* self, const char* pchKey, const char* pchValue);
    void* friends = nullptr;
    for (const char* v : ifaceVersions) {
        auto f = (pfGetFriends_t)GetProcAddress(m, v);
        if (!f) continue;
        __try { friends = f(); } __except (EXCEPTION_EXECUTE_HANDLER) { friends = nullptr; }
        if (friends) { char b[160]; sprintf_s(b, "[LOBBY-FULL] got SteamFriends via %s = %p", v, friends); LogMain(b); break; }
    }
    auto setRich = (pfSetRich_t)GetProcAddress(m, "SteamAPI_ISteamFriends_SetRichPresence");
    if (!friends || !setRich) {
        LogMain("[LOBBY-FULL] rich-presence publish skipped (iface or export missing).");
        return;
    }
    char connectStr[64];
    sprintf_s(connectStr, "+connect_lobby 0x%016llX", (unsigned long long)lobbyId);
    __try {
        setRich(friends, "connect", connectStr);
        setRich(friends, "status", "In a party");
        setRich(friends, "steam_player_group", connectStr + 15); // the hex alone
        char b[200]; sprintf_s(b, "[LOBBY-FULL] rich presence 'connect' = '%s' published.", connectStr);
        LogMain(b);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMain("[LOBBY-FULL] rich presence publish threw.");
    }
}

// Queue BOTH a classic broadcast LobbyCreated_t (id 513) for code paths that
// listen to it, AND an async-call completion (id 703) referencing a brand new
// fake hAsyncCall so Facepunch's CreateLobbyAsync await resolves to a
// non-null Lobby. Returns the hAsyncCall that CreateLobby should return.
static uint64_t FireLobbyCreatedWithCall(uint64_t lobbyId) {
    ILobbyCreated_t ev{}; ev.m_eResult = 1; ev.m_ulSteamIDLobby = lobbyId;

    // Record the async-call result BEFORE queueing the "completed" broadcast
    // so the GetAPICallResult hook can serve it the moment the game asks.
    uint64_t hCall = g_nextFakeApiCall++;
    PendingApiResult r{hCall, 513, std::vector<uint8_t>(sizeof(ev))};
    memcpy(r.payload.data(), &ev, sizeof(ev));
    {
        EnsureFakeCbsCs();
        EnterCriticalSection(&g_fakeCbsCs);
        g_pendingApiResults.push_back(std::move(r));
        LeaveCriticalSection(&g_fakeCbsCs);
    }

    // Tell the dispatch loop a call result is ready.
    ISteamAPICallCompleted_t completed{};
    completed.m_hAsyncCall = hCall;
    completed.m_iCallback  = 513;
    completed.m_cubParam   = sizeof(ev);
    QueueFakeCallback(703 /* SteamAPICallCompleted_t */, &completed, sizeof(completed));

    // Belt-and-suspenders: raw broadcast for subscribers that don't go
    // through the async Task path.
    QueueFakeCallback(513 /* LobbyCreated_t */, &ev, sizeof(ev));

    PublishRichPresenceConnect(lobbyId);
    return hCall;
}

static void FireLobbyCreated(uint64_t lobbyId) {
    (void)FireLobbyCreatedWithCall(lobbyId);
}
static void FireLobbyEnter(uint64_t lobbyId) {
    ILobbyEnter_t ev{};
    ev.m_ulSteamIDLobby = lobbyId;
    ev.m_rgfChatPermissions = 0;
    ev.m_bLocked = 0;
    ev.m_EChatRoomEnterResponse = 1; // k_EChatRoomEnterResponseSuccess
    QueueFakeCallback(504 /* LobbyEnter_t */, &ev, sizeof(ev));
}

// Hook SteamAPI_ManualDispatch_GetNextCallback so our synthetic messages
// are drained alongside Steam's real ones.
typedef bool (*pfGetNextCallback_t)(int32_t hSteamPipe, void* pMsg);
static pfGetNextCallback_t orig_ManualDispatch_GetNextCallback = nullptr;
typedef bool (*pfFreeLastCallback_t)(int32_t hSteamPipe);
static pfFreeLastCallback_t orig_ManualDispatch_FreeLastCallback = nullptr;
static bool g_lastReturnedWasFake = false;

static bool hooked_ManualDispatch_GetNextCallback(int32_t hSteamPipe, void* pMsgOut) {
    EnsureFakeCbsCs();
    EnterCriticalSection(&g_fakeCbsCs);
    bool haveFake = !g_fakeCbs.empty();
    if (haveFake) {
        FakeCbMsg m = std::move(g_fakeCbs.front());
        g_fakeCbs.pop_front();
        LeaveCriticalSection(&g_fakeCbsCs);
        size_t sz = m.payload.size();
        if (sz > sizeof(g_fakeCbBuf)) sz = sizeof(g_fakeCbBuf);
        memcpy(g_fakeCbBuf, m.payload.data(), sz);
        ICallbackMsg_t* out = (ICallbackMsg_t*)pMsgOut;
        out->m_hSteamUser = m.m_hSteamUser;
        out->m_iCallback  = m.m_iCallback;
        out->m_pubParam   = g_fakeCbBuf;
        out->m_cubParam   = (int)sz;
        g_lastReturnedWasFake = true;
        char log[160]; sprintf_s(log, "[LOBBY-FULL] injected callback id=%d (%zu bytes)", m.m_iCallback, sz);
        LogMain(log);
        return true;
    }
    LeaveCriticalSection(&g_fakeCbsCs);
    g_lastReturnedWasFake = false;
    bool res = orig_ManualDispatch_GetNextCallback ? orig_ManualDispatch_GetNextCallback(hSteamPipe, pMsgOut) : false;
    if (res && pMsgOut) {
        ICallbackMsg_t* out = (ICallbackMsg_t*)pMsgOut;
        if (out->m_iCallback == 333 /* GameLobbyJoinRequested_t */ && out->m_pubParam) {
            struct IGameLobbyJoinRequested_t {
                uint64_t m_steamIDLobby;
                uint64_t m_steamIDFriend;
            };
            IGameLobbyJoinRequested_t* req = (IGameLobbyJoinRequested_t*)out->m_pubParam;
            char log[160];
            sprintf_s(log, "[LOBBY-JOIN] GameLobbyJoinRequested: lobby=0x%llX friend=%llu",
                      (unsigned long long)req->m_steamIDLobby, (unsigned long long)req->m_steamIDFriend);
            LogMain(log);
            g_lastInviteFriendSteamId = req->m_steamIDFriend;
            NotifySteamBridgeJoin(req->m_steamIDFriend, req->m_steamIDLobby);
        } else if (out->m_iCallback == 504 /* LobbyEnter_t */ && out->m_pubParam) {
            struct ILobbyEnter_t {
                uint64_t m_ulSteamIDLobby;
                uint32_t m_rgfChatPermissions;
                bool m_bLocked;
                uint32_t m_EChatRoomEnterResponse;
            };
            ILobbyEnter_t* pEnter = (ILobbyEnter_t*)out->m_pubParam;
            if (pEnter->m_ulSteamIDLobby && pEnter->m_EChatRoomEnterResponse == 1) {
                uint64_t myId = CurrentUserSteamId();
                uint64_t owner = 0;
                void* pMM = orig_SteamAPI_SteamMatchmaking_v009 ? orig_SteamAPI_SteamMatchmaking_v009() : nullptr;
                if (pMM && orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner) {
                    owner = orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner(pMM, pEnter->m_ulSteamIDLobby);
                }
                if (!owner && g_lastInviteFriendSteamId) owner = g_lastInviteFriendSteamId;
                if (owner && owner != myId) {
                    NotifySteamBridgeJoin(owner, pEnter->m_ulSteamIDLobby);
                }
            }
        } else if (out->m_iCallback == 505 /* LobbyDataUpdate_t */ && out->m_pubParam) {
            struct ILobbyDataUpdate_t {
                uint64_t m_ulSteamIDLobby;
                uint64_t m_ulSteamIDMember;
                uint8_t m_bSuccess;
            };
            ILobbyDataUpdate_t* pUpd = (ILobbyDataUpdate_t*)out->m_pubParam;
            if (pUpd->m_bSuccess && pUpd->m_ulSteamIDLobby) {
                uint64_t myId = CurrentUserSteamId();
                uint64_t owner = 0;
                void* pMM = orig_SteamAPI_SteamMatchmaking_v009 ? orig_SteamAPI_SteamMatchmaking_v009() : nullptr;
                if (pMM && orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner) {
                    owner = orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner(pMM, pUpd->m_ulSteamIDLobby);
                }
                if (owner && owner != myId) {
                    NotifySteamBridgeJoin(owner, pUpd->m_ulSteamIDLobby);
                }
            }
        }

        if (out->m_iCallback == 513 /* LobbyCreated_t */ && out->m_pubParam) {
            ILobbyCreated_t* pCreated = (ILobbyCreated_t*)out->m_pubParam;
            if (pCreated->m_eResult != 1 /* k_EResultOK */) {
                char log[160];
                sprintf_s(log, "[LOBBY-OVERRIDE] Overriding broadcast LobbyCreated_t (eResult was %d) to k_EResultOK (1)", pCreated->m_eResult);
                LogMain(log);
                pCreated->m_eResult = 1;
                if (pCreated->m_ulSteamIDLobby == 0) {
                    if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
                    pCreated->m_ulSteamIDLobby = g_synthLobbyId;
                }
            }
        }
    }
    return res;
}

static bool hooked_ManualDispatch_FreeLastCallback(int32_t hSteamPipe) {
    if (g_lastReturnedWasFake) { g_lastReturnedWasFake = false; return true; }
    return orig_ManualDispatch_FreeLastCallback ? orig_ManualDispatch_FreeLastCallback(hSteamPipe) : true;
}

// SteamAPI_ManualDispatch_GetAPICallResult(hSteamPipe, hSteamAPICall, pCallback,
//     cubCallback, iCallbackExpected, pbFailed) — serve our fake async results.
typedef bool (*pfGetAPICallResult_t)(int32_t hSteamPipe, uint64_t hSteamAPICall,
                                      void* pCallback, int cubCallback,
                                      int iCallbackExpected, bool* pbFailed);
static pfGetAPICallResult_t orig_ManualDispatch_GetAPICallResult = nullptr;
static bool hooked_ManualDispatch_GetAPICallResult(int32_t hSteamPipe, uint64_t hSteamAPICall,
                                                    void* pCallback, int cubCallback,
                                                    int iCallbackExpected, bool* pbFailed) {
    EnsureFakeCbsCs();
    EnterCriticalSection(&g_fakeCbsCs);
    for (auto it = g_pendingApiResults.begin(); it != g_pendingApiResults.end(); ++it) {
        if (it->hCall != hSteamAPICall) continue;
        if (iCallbackExpected && it->iCallback != iCallbackExpected) continue;
        size_t sz = it->payload.size();
        if ((int)sz > cubCallback) sz = (size_t)cubCallback;
        memcpy(pCallback, it->payload.data(), sz);
        if (pbFailed) *pbFailed = false;
        g_pendingApiResults.erase(it);
        LeaveCriticalSection(&g_fakeCbsCs);
        char lb[160];
        sprintf_s(lb, "[LOBBY-FULL] served GetAPICallResult hCall=0x%llX cb=%d (%zu bytes)",
                  (unsigned long long)hSteamAPICall, iCallbackExpected, sz);
        LogMain(lb);
        return true;
    }
    LeaveCriticalSection(&g_fakeCbsCs);
    bool res = false;
    if (orig_ManualDispatch_GetAPICallResult)
        res = orig_ManualDispatch_GetAPICallResult(hSteamPipe, hSteamAPICall, pCallback,
                                                     cubCallback, iCallbackExpected, pbFailed);
    if (pCallback && iCallbackExpected == 513 /* LobbyCreated_t */) {
        ILobbyCreated_t* pCreated = (ILobbyCreated_t*)pCallback;
        if (!res || (pbFailed && *pbFailed) || pCreated->m_eResult != 1) {
            char log[160];
            sprintf_s(log, "[LOBBY-OVERRIDE] Overriding ManualDispatch GetAPICallResult LobbyCreated_t (eResult was %d, res=%d) to k_EResultOK (1)", pCreated->m_eResult, (int)res);
            LogMain(log);
            pCreated->m_eResult = 1;
            if (pCreated->m_ulSteamIDLobby == 0) {
                if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
                pCreated->m_ulSteamIDLobby = g_synthLobbyId;
            }
            if (pbFailed) *pbFailed = false;
            return true;
        }
    }
    if (!res && pbFailed) *pbFailed = true;
    return res;
}

// Direct ISteamUtils hooks for Facepunch.Steamworks / standard Steamworks callers:
typedef bool (*pfISteamUtils_GetAPICallResult_t)(void* self, uint64_t hSteamAPICall,
                                                 void* pCallback, int cubCallback,
                                                 int iCallbackExpected, bool* pbFailed);
static pfISteamUtils_GetAPICallResult_t orig_ISteamUtils_GetAPICallResult = nullptr;
static bool hooked_ISteamUtils_GetAPICallResult(void* self, uint64_t hSteamAPICall,
                                                void* pCallback, int cubCallback,
                                                int iCallbackExpected, bool* pbFailed) {
    EnsureFakeCbsCs();
    EnterCriticalSection(&g_fakeCbsCs);
    for (auto it = g_pendingApiResults.begin(); it != g_pendingApiResults.end(); ++it) {
        if (it->hCall != hSteamAPICall) continue;
        if (iCallbackExpected && it->iCallback != iCallbackExpected) continue;
        size_t sz = it->payload.size();
        if ((int)sz > cubCallback) sz = (size_t)cubCallback;
        memcpy(pCallback, it->payload.data(), sz);
        if (pbFailed) *pbFailed = false;
        g_pendingApiResults.erase(it);
        LeaveCriticalSection(&g_fakeCbsCs);
        char lb[160];
        sprintf_s(lb, "[LOBBY-FULL] served ISteamUtils_GetAPICallResult hCall=0x%llX cb=%d (%zu bytes)",
                  (unsigned long long)hSteamAPICall, iCallbackExpected, sz);
        LogMain(lb);
        return true;
    }
    LeaveCriticalSection(&g_fakeCbsCs);
    bool res = false;
    if (orig_ISteamUtils_GetAPICallResult)
        res = orig_ISteamUtils_GetAPICallResult(self, hSteamAPICall, pCallback,
                                                 cubCallback, iCallbackExpected, pbFailed);
    if (pCallback && iCallbackExpected == 513 /* LobbyCreated_t */) {
        ILobbyCreated_t* pCreated = (ILobbyCreated_t*)pCallback;
        if (!res || (pbFailed && *pbFailed) || pCreated->m_eResult != 1) {
            char log[160];
            sprintf_s(log, "[LOBBY-OVERRIDE] Overriding ISteamUtils GetAPICallResult LobbyCreated_t (eResult was %d, res=%d) to k_EResultOK (1)", pCreated->m_eResult, (int)res);
            LogMain(log);
            pCreated->m_eResult = 1;
            if (pCreated->m_ulSteamIDLobby == 0) {
                if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
                pCreated->m_ulSteamIDLobby = g_synthLobbyId;
            }
            if (pbFailed) *pbFailed = false;
            return true;
        }
    }
    if (!res && pbFailed) *pbFailed = true;
    return res;
}

typedef uint64_t (*pfISteamUtils_IsAPICallCompleted_t)(void* self, void* arg2, void* arg3, void* arg4);
static pfISteamUtils_IsAPICallCompleted_t orig_ISteamUtils_IsAPICallCompleted = nullptr;
static uint64_t hooked_ISteamUtils_IsAPICallCompleted(void* self, void* arg2, void* arg3, void* arg4) {
    // ICF guard: SteamAPI_ISteamClient_GetISteamMatchmakingServers(self, hUser, hPipe, pchVersion)
    if (arg4 && (uintptr_t)arg4 >= 0x10000 && (uintptr_t)arg4 <= 0x7FFFFFFFFFFFULL) {
        if (orig_ISteamUtils_IsAPICallCompleted)
            return orig_ISteamUtils_IsAPICallCompleted(self, arg2, arg3, arg4);
        return 0;
    }
    uint64_t hSteamAPICall = (uint64_t)arg2;
    bool* pbFailed = (bool*)arg3;
    EnsureFakeCbsCs();
    EnterCriticalSection(&g_fakeCbsCs);
    for (const auto& r : g_pendingApiResults) {
        if (r.hCall == hSteamAPICall) {
            LeaveCriticalSection(&g_fakeCbsCs);
            if (pbFailed) *pbFailed = false;
            return 1;
        }
    }
    LeaveCriticalSection(&g_fakeCbsCs);
    if (orig_ISteamUtils_IsAPICallCompleted)
        return orig_ISteamUtils_IsAPICallCompleted(self, arg2, arg3, arg4);
    if (pbFailed) *pbFailed = true;
    return 0;
}

// ActivateGameOverlayInviteDialog(lobbyID): we have no overlay, so we copy
// our synthesized lobby ID to the Windows clipboard as a hex string so the
// host can paste it to friends. They pass it via --join 0x....
typedef void* (*pfActivateGameOverlayInviteDialog_t)(void* self, void* arg2, void* arg3, void* arg4);
static pfActivateGameOverlayInviteDialog_t orig_ActivateGameOverlayInviteDialog = nullptr;

static void CopyHexToClipboard(uint64_t v) {
    char buf[32]; sprintf_s(buf, "0x%016llX", (unsigned long long)v);
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    size_t n = strlen(buf) + 1;
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, n);
    if (h) {
        memcpy(GlobalLock(h), buf, n);
        GlobalUnlock(h);
        SetClipboardData(CF_TEXT, h);
    }
    CloseClipboard();
}

static void* hooked_ActivateGameOverlayInviteDialog(void* self, void* arg2, void* arg3, void* arg4) {
    // ICF guard: SteamAPI_ISteamClient_GetISteamVideo(self, hUser, hPipe, pchVersion)
    if (arg4 && (uintptr_t)arg4 >= 0x10000 && (uintptr_t)arg4 <= 0x7FFFFFFFFFFFULL) {
        if (orig_ActivateGameOverlayInviteDialog)
            return orig_ActivateGameOverlayInviteDialog(self, arg2, arg3, arg4);
        return nullptr;
    }

    uint64_t steamIDLobby = (uint64_t)arg2;
    char buf[128];
    sprintf_s(buf, "[INVITE] ActivateGameOverlayInviteDialog lobby=0x%016llX -> copied to clipboard. Friend passes it to --join.",
              (unsigned long long)steamIDLobby);
    LogMain(buf);
    CopyHexToClipboard(steamIDLobby ? steamIDLobby : g_synthLobbyId);
    // Do not call orig in FULL mode: the real overlay has no concept of our
    // synthesized lobby and would just flash an error.
    if (g_lobbyMode != 2 && orig_ActivateGameOverlayInviteDialog)
        return orig_ActivateGameOverlayInviteDialog(self, arg2, arg3, arg4);
    return nullptr;
}

static void ApplySpacewarAppIdBeforeInit() {
    DeleteFileA("steam_appid.txt");
    FILE* f = nullptr;
    fopen_s(&f, "steam_appid.txt", "w");
    if (f) {
        fprintf(f, "480");
        fclose(f);
        LogMain("ApplySpacewarAppIdBeforeInit: Overwrote steam_appid.txt with 480!");
    }
    SetEnvironmentVariableA("SteamAppId", "480");
    SetEnvironmentVariableA("SteamGameId", "480");
    SetEnvironmentVariableA("SteamClientAppId", "480");
    SetEnvironmentVariableW(L"SteamAppId", L"480");
    SetEnvironmentVariableW(L"SteamGameId", L"480");
    SetEnvironmentVariableW(L"SteamClientAppId", L"480");
}

bool hooked_SteamAPI_Init() {
    LogMain("hooked_SteamAPI_Init intercepted natively; enforcing AppId 480.");
    ApplySpacewarAppIdBeforeInit();
    bool result = orig_SteamAPI_Init ? orig_SteamAPI_Init() : false;
    char rmsg[128]; sprintf_s(rmsg, "hooked_SteamAPI_Init returned %s.", result ? "TRUE" : "FALSE");
    LogMain(rmsg);
    return result;
}

typedef int (*pfSteamInternal_SteamAPI_Init_t)(const char* pszVersions, char* pOutErrMsg);
static pfSteamInternal_SteamAPI_Init_t orig_SteamInternal_SteamAPI_Init = nullptr;

int hooked_SteamInternal_SteamAPI_Init(const char* pszVersions, char* pOutErrMsg) {
    LogMain("hooked_SteamInternal_SteamAPI_Init intercepted natively! Enforcing AppId 480...");
    ApplySpacewarAppIdBeforeInit();
    int result = orig_SteamInternal_SteamAPI_Init ? orig_SteamInternal_SteamAPI_Init(pszVersions, pOutErrMsg) : 0;
    char rmsg[128]; sprintf_s(rmsg, "hooked_SteamInternal_SteamAPI_Init returned %d.", result);
    LogMain(rmsg);
    return result;
}

typedef int (*pfSteamAPI_InitFlat_t)(char* pOutErrMsg);
static pfSteamAPI_InitFlat_t orig_SteamAPI_InitFlat = nullptr;

int hooked_SteamAPI_InitFlat(char* pOutErrMsg) {
    LogMain("hooked_SteamAPI_InitFlat intercepted natively! Enforcing AppId 480...");
    ApplySpacewarAppIdBeforeInit();
    int result = orig_SteamAPI_InitFlat ? orig_SteamAPI_InitFlat(pOutErrMsg) : 0;
    char rmsg[128]; sprintf_s(rmsg, "hooked_SteamAPI_InitFlat returned %d.", result);
    LogMain(rmsg);
    return result;
}

typedef uint32_t (*pfSteamAPI_ISteamUtils_GetAppID_t)(void* self);
static pfSteamAPI_ISteamUtils_GetAppID_t orig_SteamAPI_ISteamUtils_GetAppID = nullptr;

uint32_t hooked_SteamAPI_ISteamUtils_GetAppID(void* self) {
    if (g_spoofSteam == 1) return 480;
    return orig_SteamAPI_ISteamUtils_GetAppID ? orig_SteamAPI_ISteamUtils_GetAppID(self) : 480;
}

typedef bool (*pfSteamAPI_RestartAppIfNecessary_t)(uint32_t);
static pfSteamAPI_RestartAppIfNecessary_t orig_RestartAppIfNecessary = nullptr;

bool hooked_RestartAppIfNecessary(uint32_t unOwnAppID) {
    char buf[256];
    sprintf_s(buf, "hooked_RestartAppIfNecessary intercepted! Game requested AppId %u. Forcing AppId 480 and returning false.",
              unOwnAppID);
    LogMain(buf);
    ApplySpacewarAppIdBeforeInit();
    return false;
}

typedef void (*pfSteamInternal_SetMinidumpSteamID_t)(uint64_t);
static pfSteamInternal_SetMinidumpSteamID_t orig_SteamInternal_SetMinidumpSteamID = nullptr;

void hooked_SteamInternal_SetMinidumpSteamID(uint64_t steamID) {
    char buf[256]; sprintf_s(buf, "hooked_SteamInternal_SetMinidumpSteamID intercepted! Game requested SteamID %llu.", steamID);
    LogMain(buf);
    // Call the original but ensure our hook stays intact
    orig_SteamInternal_SetMinidumpSteamID(steamID);
}

typedef void (*pfSteamAPI_SetMinidumpAppID_t)(uint32_t);
static pfSteamAPI_SetMinidumpAppID_t orig_SteamAPI_SetMinidumpAppID = nullptr;

void hooked_SteamAPI_SetMinidumpAppID(uint32_t unAppID) {
    const uint32_t effectiveAppId = g_spoofSteam == 1
        ? 480
        : (real_game_appid != 0 ? real_game_appid : unAppID);
    char buf[256];
    sprintf_s(buf, "hooked_SteamAPI_SetMinidumpAppID intercepted! Requested=%u; forwarding AppId=%u%s.",
              unAppID, effectiveAppId,
              g_spoofSteam == 1 ? " (Spacewar spoof)" : " (real identity)");
    LogMain(buf);
    if (orig_SteamAPI_SetMinidumpAppID) orig_SteamAPI_SetMinidumpAppID(effectiveAppId);
}

typedef void (*pfSteamAPI_SetBreakpadAppID_t)(uint32_t);
static pfSteamAPI_SetBreakpadAppID_t orig_SteamAPI_SetBreakpadAppID = nullptr;

void hooked_SteamAPI_SetBreakpadAppID(uint32_t unAppID) {
    const uint32_t effectiveAppId = g_spoofSteam == 1
        ? 480
        : (real_game_appid != 0 ? real_game_appid : unAppID);
    char buf[256];
    sprintf_s(buf, "hooked_SteamAPI_SetBreakpadAppID intercepted! Requested=%u; forwarding AppId=%u%s.",
              unAppID, effectiveAppId,
              g_spoofSteam == 1 ? " (Spacewar spoof)" : " (real identity)");
    LogMain(buf);
    if (orig_SteamAPI_SetBreakpadAppID) orig_SteamAPI_SetBreakpadAppID(effectiveAppId);
}

// ============================================================
// Native GetAuthSessionTicket hook
// Games using Facepunch.Steamworks (REPO, etc.) call this at the
// native level BEFORE Photon auth. If the user doesn't own the
// game, this returns 0 and the auth chain breaks. We try the real
// call first; if it fails, we fill the buffer with forged bytes.
// ============================================================
// Thunk vtable[12] (offset 0x60) in steam_api64.dll is folded by MSVC (/OPT:ICF).
// It serves both GetNumLobbyMembers(self, lobbyId) and CancelAuthTicket(self, hTicket).
typedef uint64_t (*pfSteamThunkVtable12_t)(void* self, void* arg2, void* arg3, void* arg4);
static pfSteamThunkVtable12_t orig_SteamThunkVtable12 = nullptr;

static uint64_t hooked_SteamThunkVtable12(void* self, void* arg2, void* arg3, void* arg4) {
    // ICF guard: SteamAPI_ISteamClient_GetISteamRemoteStorage(self, hUser, hPipe, pchVersion)
    if (arg4 && (uintptr_t)arg4 >= 0x10000 && (uintptr_t)arg4 <= 0x7FFFFFFFFFFFULL) {
        if (orig_SteamThunkVtable12)
            return orig_SteamThunkVtable12(self, arg2, arg3, arg4);
        return 0;
    }
    uint64_t lobbyId = (uint64_t)arg2;
    if ((lobbyId >> 48) == 0xC0DEULL) {
        return 1;
    }
    if (lobbyId == 1) return 0;
    __try {
        if (orig_SteamThunkVtable12) {
            uint64_t r = orig_SteamThunkVtable12(self, arg2, arg3, arg4);
            if (r > 0) return r;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (lobbyId && (lobbyId == g_bridgeLobbyId || lobbyId == g_joinLobbyId || lobbyId == g_synthLobbyId)) {
        return 1;
    }
    return 1;
}

// Thunk vtable[13] (offset 0x68) in steam_api64.dll is folded by MSVC (/OPT:ICF).
// It serves both GetAuthSessionTicket(self, pTicket, cbMax, pcb, pNetIdent) AND
// GetAPICallResult(self, hSteamAPICall, pCallback, cubCallback, iCallbackExpected, pbFailed).
static void BuildForgedTicketBytes(uint8_t* out, uint32_t* outLen) {
    uint8_t tpl[] = {
        0x14,0x00,0x00,0x00,0xE1,0x00,0xE5,0x33,0x67,0xE2,0x38,0xE4,0x19,0xA3,0xCD,0x2D,0x01,0x00,0x10,0x01,0x12,0x5D,0x3D,0x6A,
        0x18,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x9E,0xF2,0xD3,0x9E,0xA7,0xD5,0xC4,0x1A,0x28,0x9F,0x9F,0x00,
        0x32,0x00,0x00,0x00,0xB2,0x00,0x00,0x00,0x32,0x00,0x00,0x00,0x04,0x00,0x00,0x00,0x19,0xA3,0xCD,0x2D,0x01,0x00,0x10,0x01,
        0xBC,0x76,0x31,0x00,0x43,0x93,0x0A,0x1F,0xED,0x01,0xA8,0xC0,0x00,0x00,0x00,0x00,0x99,0x5E,0x3D,0x6A,0x19,0x0E,0x59,0x6A,
        0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x4C,0xCD,0xE0,0xEF,0x1E,0x68,0x28,0xE6,0xC0,0x65,0x93,0xFD,0x42,0x2D,
        0xBB,0x4F,0x6B,0x7F,0x6A,0x82,0xAC,0x4B,0xB7,0xF9,0x0B,0x78,0xA3,0xFE,0x09,0x26,0xA5,0xB3,0x68,0x0A,0xCF,0x83,0x75,0x6F,
        0xB0,0xF3,0x45,0x1D,0x74,0x51,0x89,0x79,0xD0,0xC9,0x4E,0x7C,0x90,0x9A,0x75,0x0A,0x44,0x4B,0xE4,0xC9,0x18,0x97,0x37,0x61,
        0x69,0x70,0x7D,0xF5,0xC1,0xDE,0x20,0xE3,0x69,0x2E,0x27,0xBE,0x17,0x1F,0xC0,0x38,0x62,0x3B,0x7E,0x32,0x99,0x0A,0x5B,0xE4,
        0x8C,0x11,0x55,0x81,0x0C,0x4E,0x50,0xA3,0x6E,0xF1,0xF5,0x9B,0x5A,0xA7,0xB0,0x15,0x30,0xF0,0x35,0xBD,0x5E,0x5E,0x37,0xF1,
        0xFB,0x3B,0xF2,0xD7,0x2A,0xA6,0x54,0x92,0x63,0xF9,0x2F,0x2A,0xC9,0x62,0xF3,0xE5,0x6E,0xC2
    };
    TryResolveSteamIdLazy();
    uint64_t liveSid = (g_LiveSteamId != 0) ? g_LiveSteamId : kTemplateSteamId;
    if (liveSid != kTemplateSteamId) {
        uint8_t fromBytes[8], toBytes[8];
        memcpy(fromBytes, &kTemplateSteamId, 8);
        memcpy(toBytes,   &liveSid,          8);
        ReplaceBytes(tpl, sizeof(tpl), fromBytes, toBytes, 8);
    }
    extern uint32_t real_game_appid;
    uint32_t liveAppId = (real_game_appid != 0) ? real_game_appid : kTemplateAppId;
    if (liveAppId != kTemplateAppId) {
        uint8_t fromApp[4], toApp[4];
        memcpy(fromApp, &kTemplateAppId, 4);
        memcpy(toApp,   &liveAppId,      4);
        ReplaceBytes(tpl, sizeof(tpl), fromApp, toApp, 4);
    }
    memcpy(out, tpl, sizeof(tpl));
    *outLen = (uint32_t)sizeof(tpl);
}

typedef uint64_t (*pfSteamThunkVtable13_t)(void* self, void* arg2, void* arg3, void* arg4, void* arg5, void* arg6);
static pfSteamThunkVtable13_t orig_SteamThunkVtable13 = nullptr;

static uint64_t hooked_SteamThunkVtable13(void* self, void* arg2, void* arg3, void* arg4, void* arg5, void* arg6) {
    uint64_t hCall = (uint64_t)arg2;

    // 1. Check if this is GetAPICallResult for one of our synthetic handles (e.g. CreateLobbyAsync)
    if (hCall >= 0x10000000ULL && hCall < 0x20000000ULL) {
        void* pCallback = arg3;
        int cubCallback = (int)(intptr_t)arg4;
        int iCallbackExpected = (int)(intptr_t)arg5;
        bool* pbFailed = (bool*)arg6;

        EnsureFakeCbsCs();
        EnterCriticalSection(&g_fakeCbsCs);
        for (auto it = g_pendingApiResults.begin(); it != g_pendingApiResults.end(); ++it) {
            if (it->hCall != hCall) continue;
            if (iCallbackExpected && it->iCallback != iCallbackExpected) continue;
            size_t sz = it->payload.size();
            if ((int)sz > cubCallback) sz = (size_t)cubCallback;
            memcpy(pCallback, it->payload.data(), sz);
            if (pbFailed) *pbFailed = false;
            g_pendingApiResults.erase(it);
            LeaveCriticalSection(&g_fakeCbsCs);
            char lb[160];
            sprintf_s(lb, "[LOBBY-FULL] served ISteamUtils_GetAPICallResult via thunk hCall=0x%llX cb=%d (%zu bytes)",
                      (unsigned long long)hCall, iCallbackExpected, sz);
            LogMain(lb);
            return 1; // true
        }
        LeaveCriticalSection(&g_fakeCbsCs);
        if (pbFailed) *pbFailed = true;
        return 0; // false
    }

    // 2. Otherwise forward to real Steam implementation
    if ((uintptr_t)arg2 <= 3 && (uintptr_t)arg3 <= 256 && (uintptr_t)arg4 == 0) {
        NotifySteamBridgeHost();
        char msg[128];
        sprintf_s(msg, "[THUNK-ICF] CreateLobby detected on vtable[13] thunk (type=%d max=%d)", (int)(uintptr_t)arg2, (int)(uintptr_t)arg3);
        LogMain(msg);
    }

    uint64_t ret = 0;
    __try {
        if (orig_SteamThunkVtable13)
            ret = orig_SteamThunkVtable13(self, arg2, arg3, arg4, arg5, arg6);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ret = 0;
    }

    if (arg3 && (int)(intptr_t)arg5 == 513 /* LobbyCreated_t */) {
        ILobbyCreated_t* pCreated = (ILobbyCreated_t*)arg3;
        bool* pbFailed = (bool*)arg6;
        if (ret == 0 || (pbFailed && *pbFailed) || pCreated->m_eResult != 1) {
            char log[160];
            sprintf_s(log, "[LOBBY-OVERRIDE] ThunkVtable13 overriding LobbyCreated_t (eResult was %d) to k_EResultOK (1)", pCreated->m_eResult);
            LogMain(log);
            pCreated->m_eResult = 1;
            if (pCreated->m_ulSteamIDLobby == 0) {
                if (!g_synthLobbyId) g_synthLobbyId = SynthesizeLobbyId();
                pCreated->m_ulSteamIDLobby = g_synthLobbyId;
            }
            if (pbFailed) *pbFailed = false;
            return 1;
        }
    }

    if (ret != 0) {
        return ret;
    }

    // 3. If real call returned 0, check if this was GetAuthSessionTicket needing a fallback ticket
    int cbMaxTicket = (int)(intptr_t)arg3;
    void* pTicket = arg2;
    uint32_t* pcbTicket = (uint32_t*)arg4;
    if (cbMaxTicket >= 170 && cbMaxTicket <= 8192 &&
        (uintptr_t)pTicket >= 0x100000ULL &&
        !((uintptr_t)pTicket >= 0x10000000ULL && (uintptr_t)pTicket < 0x20000000ULL) &&
        pcbTicket != nullptr && (uintptr_t)pcbTicket >= 0x100000ULL) {
        __try {
            uint32_t ticketLen = 0;
            uint8_t forged[256];
            BuildForgedTicketBytes(forged, &ticketLen);
            if ((int)ticketLen <= cbMaxTicket) {
                memcpy(pTicket, forged, ticketLen);
                *pcbTicket = ticketLen;
                LogMain("hooked_SteamThunkVtable13: real GetAuthSessionTicket failed - forged ticket injected.");
                return 1;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            LogMain("hooked_SteamThunkVtable13: exception injecting forged ticket.");
        }
    }

    return ret;
}

static bool InstallNativeMinHook(void* target, void* detour, void** original,
                                  const char* label) {
    if (!target || !detour || !original) return false;
    *original = nullptr;
    MH_STATUS createStatus = MH_CreateHook(target, detour, original);
    if (createStatus == MH_ERROR_ALREADY_CREATED) {
        char msg[192];
        sprintf_s(msg, "native hook skipped: %s already owned by another detour", label);
        LogMain(msg);
        return false;
    }
    if (createStatus != MH_OK || !*original) {
        char msg[192];
        sprintf_s(msg, "native hook skipped: %s create=%d original=%p",
                  label, (int)createStatus, *original);
        LogMain(msg);
        if (createStatus == MH_OK) MH_RemoveHook(target);
        return false;
    }
    MH_STATUS enableStatus = MH_EnableHook(target);
    if (enableStatus != MH_OK && enableStatus != MH_ERROR_ENABLED) {
        char msg[192];
        sprintf_s(msg, "native hook enable failed: %s status=%d", label,
                  (int)enableStatus);
        LogMain(msg);
        MH_RemoveHook(target);
        *original = nullptr;
        return false;
    }
    return true;
}

static void HookSteamAPINatively(HMODULE m) {
    if (!m) return;
    if (!orig_SteamInternal_SteamAPI_Init) {
        void* pInternalInit = (void*)GetProcAddress(m, "SteamInternal_SteamAPI_Init");
        if (pInternalInit && InstallNativeMinHook(pInternalInit, (LPVOID)&hooked_SteamInternal_SteamAPI_Init,
                                                  (void**)&orig_SteamInternal_SteamAPI_Init, "SteamInternal_SteamAPI_Init")) {
            LogMain("HookSteamAPINatively: SteamInternal_SteamAPI_Init natively hooked!");
        }
    }
    if (!orig_SteamAPI_InitFlat) {
        void* pFlatInit = (void*)GetProcAddress(m, "SteamAPI_InitFlat");
        if (pFlatInit && InstallNativeMinHook(pFlatInit, (LPVOID)&hooked_SteamAPI_InitFlat,
                                              (void**)&orig_SteamAPI_InitFlat, "SteamAPI_InitFlat")) {
            LogMain("HookSteamAPINatively: SteamAPI_InitFlat natively hooked!");
        }
    }
    if (!orig_SteamAPI_Init) {
        void* pInit = (void*)GetProcAddress(m, "SteamAPI_Init");
        if (pInit && InstallNativeMinHook(pInit, (LPVOID)&hooked_SteamAPI_Init,
                                           (void**)&orig_SteamAPI_Init, "SteamAPI_Init")) {
            LogMain("HookSteamAPINatively: SteamAPI_Init natively hooked!");
        }
    }
    // NOTE: SteamAPI_ISteamUtils_GetAppID is intentionally NOT hooked.
    // In steam_api64.dll, MSVC /OPT:ICF folds SteamAPI_ISteamUtils_GetAppID with
    // SteamAPI_ISteamClient_GetISteamUtils (RVA 0x1870). Hooking it corrupts
    // SteamClient->GetISteamUtils() into returning 480 instead of the ISteamUtils* pointer,
    // crashing games on first SteamUtils call. Steam natively returns AppId 480
    // through steam_appid.txt and SteamAppId env var.
    if (!orig_RestartAppIfNecessary) {
        void* pRestart = (void*)GetProcAddress(m, "SteamAPI_RestartAppIfNecessary");
        if (pRestart && InstallNativeMinHook(pRestart, (LPVOID)&hooked_RestartAppIfNecessary,
                                              (void**)&orig_RestartAppIfNecessary,
                                              "SteamAPI_RestartAppIfNecessary")) {
            LogMain("HookSteamAPINatively: SteamAPI_RestartAppIfNecessary natively hooked!");
        }
    }
    if (!orig_SteamInternal_SetMinidumpSteamID) {
        void* pSetMinidump = (void*)GetProcAddress(m, "SteamInternal_SetMinidumpSteamID");
        if (pSetMinidump && InstallNativeMinHook(
                pSetMinidump, (LPVOID)&hooked_SteamInternal_SetMinidumpSteamID,
                (void**)&orig_SteamInternal_SetMinidumpSteamID,
                "SteamInternal_SetMinidumpSteamID")) {
            LogMain("HookSteamAPINatively: SteamInternal_SetMinidumpSteamID natively hooked!");
        }
    }
    if (!orig_SteamAPI_SetMinidumpAppID) {
        void* pSetMinidumpApp = (void*)GetProcAddress(m, "SteamAPI_SetMinidumpAppID");
        if (pSetMinidumpApp && InstallNativeMinHook(
                pSetMinidumpApp, (LPVOID)&hooked_SteamAPI_SetMinidumpAppID,
                (void**)&orig_SteamAPI_SetMinidumpAppID,
                "SteamAPI_SetMinidumpAppID")) {
            LogMain("HookSteamAPINatively: SteamAPI_SetMinidumpAppID natively hooked!");
        }
    }
    if (!orig_SteamAPI_SetBreakpadAppID) {
        void* pSetBreakpadApp = (void*)GetProcAddress(m, "SteamAPI_SetBreakpadAppID");
        if (pSetBreakpadApp && InstallNativeMinHook(
                pSetBreakpadApp, (LPVOID)&hooked_SteamAPI_SetBreakpadAppID,
                (void**)&orig_SteamAPI_SetBreakpadAppID,
                "SteamAPI_SetBreakpadAppID")) {
            LogMain("HookSteamAPINatively: SteamAPI_SetBreakpadAppID natively hooked!");
        }
    }
    if (!orig_SteamThunkVtable13) {
        void* pThunk13 = (void*)GetProcAddress(m, "SteamAPI_ISteamUser_GetAuthSessionTicket");
        if (pThunk13 && InstallNativeMinHook(
                pThunk13, (LPVOID)&hooked_SteamThunkVtable13,
                (void**)&orig_SteamThunkVtable13,
                "SteamAPI_ISteamUser_GetAuthSessionTicket (vtable[13])")) {
            LogMain("HookSteamAPINatively: SteamThunkVtable13 natively hooked!");
        }
    }
    if (!orig_SteamThunkVtable12) {
        void* pThunk12 = (void*)GetProcAddress(m, "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");
        if (pThunk12 && InstallNativeMinHook(
                pThunk12, (LPVOID)&hooked_SteamThunkVtable12,
                (void**)&orig_SteamThunkVtable12,
                "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers (vtable[12])")) {
            LogMain("HookSteamAPINatively: SteamThunkVtable12 natively hooked!");
        }
    }
    if (!orig_SteamAPI_SteamMatchmaking_v009) {
        void* pMatchmaking = (void*)GetProcAddress(m, "SteamAPI_SteamMatchmaking_v009");
        if (pMatchmaking && InstallNativeMinHook(
                pMatchmaking, (LPVOID)&hooked_SteamAPI_SteamMatchmaking_v009,
                (void**)&orig_SteamAPI_SteamMatchmaking_v009,
                "SteamAPI_SteamMatchmaking_v009")) {
            LogMain("HookSteamAPINatively: SteamAPI_SteamMatchmaking_v009 natively hooked!");
        }
    }
    if (!orig_SteamAPI_ISteamMatchmaking_CreateLobby) {
        void* pCreateLobby = (void*)GetProcAddress(m, "SteamAPI_ISteamMatchmaking_CreateLobby");
        if (pCreateLobby && InstallNativeMinHook(
                pCreateLobby, (LPVOID)&hooked_SteamAPI_ISteamMatchmaking_CreateLobby,
                (void**)&orig_SteamAPI_ISteamMatchmaking_CreateLobby,
                "SteamAPI_ISteamMatchmaking_CreateLobby")) {
            LogMain("HookSteamAPINatively: SteamAPI_ISteamMatchmaking_CreateLobby natively hooked!");
        }
    }
    if (!orig_SteamAPI_ISteamMatchmaking_JoinLobby) {
        void* pJoinLobby = (void*)GetProcAddress(m, "SteamAPI_ISteamMatchmaking_JoinLobby");
        if (pJoinLobby && InstallNativeMinHook(
                pJoinLobby, (LPVOID)&hooked_SteamAPI_ISteamMatchmaking_JoinLobby,
                (void**)&orig_SteamAPI_ISteamMatchmaking_JoinLobby,
                "SteamAPI_ISteamMatchmaking_JoinLobby")) {
            LogMain("HookSteamAPINatively: SteamAPI_ISteamMatchmaking_JoinLobby natively hooked!");
        }
    }
    if (!orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner) {
        void* p = (void*)GetProcAddress(m, "SteamAPI_ISteamMatchmaking_GetLobbyOwner");
        if (p && InstallNativeMinHook(p,
                (LPVOID)&hooked_SteamAPI_ISteamMatchmaking_GetLobbyOwner,
                (void**)&orig_SteamAPI_ISteamMatchmaking_GetLobbyOwner,
                "SteamAPI_ISteamMatchmaking_GetLobbyOwner")) {
            LogMain("HookSteamAPINatively: GetLobbyOwner natively hooked.");
        }
    }
// (SteamAPI_ISteamMatchmaking_GetNumLobbyMembers handled by SteamThunkVtable12)
    if (!orig_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex) {
        void* p = (void*)GetProcAddress(m, "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
        if (p && InstallNativeMinHook(p,
                (LPVOID)&hooked_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex,
                (void**)&orig_SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex,
                "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex")) {
            LogMain("HookSteamAPINatively: GetLobbyMemberByIndex natively hooked.");
        }
    }
    // Modern Steamworks: GetAuthTicketForWebApi (used by Unity Gaming Services)
    {
        void* pWebTicket = (void*)GetProcAddress(m, "SteamAPI_ISteamUser_GetAuthTicketForWebApi");
        if (pWebTicket) {
            LogMain("HookSteamAPINatively: GetAuthTicketForWebApi export FOUND (monitoring).");
        } else {
            LogMain("HookSteamAPINatively: GetAuthTicketForWebApi export NOT found in this DLL.");
        }
    }

    // ManualDispatch_* — hooked universally across all modes
    {
        if (!orig_ManualDispatch_GetNextCallback) {
            void* p = (void*)GetProcAddress(m, "SteamAPI_ManualDispatch_GetNextCallback");
            if (p && InstallNativeMinHook(p,
                    (LPVOID)&hooked_ManualDispatch_GetNextCallback,
                    (void**)&orig_ManualDispatch_GetNextCallback,
                    "SteamAPI_ManualDispatch_GetNextCallback")) {
                LogMain("HookSteamAPINatively: ManualDispatch_GetNextCallback natively hooked (FULL mode).");
            }
        }
        if (!orig_ManualDispatch_FreeLastCallback) {
            void* p = (void*)GetProcAddress(m, "SteamAPI_ManualDispatch_FreeLastCallback");
            if (p && InstallNativeMinHook(p,
                    (LPVOID)&hooked_ManualDispatch_FreeLastCallback,
                    (void**)&orig_ManualDispatch_FreeLastCallback,
                    "SteamAPI_ManualDispatch_FreeLastCallback")) {
                LogMain("HookSteamAPINatively: ManualDispatch_FreeLastCallback natively hooked (FULL mode).");
            }
        }
        if (!orig_ManualDispatch_GetAPICallResult) {
            void* p = (void*)GetProcAddress(m, "SteamAPI_ManualDispatch_GetAPICallResult");
            if (p && InstallNativeMinHook(p,
                    (LPVOID)&hooked_ManualDispatch_GetAPICallResult,
                    (void**)&orig_ManualDispatch_GetAPICallResult,
                    "SteamAPI_ManualDispatch_GetAPICallResult")) {
                LogMain("HookSteamAPINatively: ManualDispatch_GetAPICallResult natively hooked (FULL mode).");
            }
        }
// (SteamAPI_ISteamUtils_GetAPICallResult handled by SteamThunkVtable13)
        if (!orig_ISteamUtils_IsAPICallCompleted) {
            void* p = (void*)GetProcAddress(m, "SteamAPI_ISteamUtils_IsAPICallCompleted");
            if (p && InstallNativeMinHook(p,
                    (LPVOID)&hooked_ISteamUtils_IsAPICallCompleted,
                    (void**)&orig_ISteamUtils_IsAPICallCompleted,
                    "SteamAPI_ISteamUtils_IsAPICallCompleted")) {
                LogMain("HookSteamAPINatively: ISteamUtils_IsAPICallCompleted natively hooked (FULL mode).");
            }
        }
        if (!orig_ActivateGameOverlayInviteDialog) {
            void* p = (void*)GetProcAddress(m, "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog");
            if (p && InstallNativeMinHook(p,
                    (LPVOID)&hooked_ActivateGameOverlayInviteDialog,
                    (void**)&orig_ActivateGameOverlayInviteDialog,
                    "SteamAPI_ISteamFriends_ActivateGameOverlayInviteDialog")) {
                LogMain("HookSteamAPINatively: ActivateGameOverlayInviteDialog natively hooked (FULL mode).");
            }
        }

        // If we were launched with --join, pre-seed the LobbyEnter_t so the
        // game thinks the user accepted an invite.
        if (g_lobbyRoleJoin && g_joinLobbyId && g_lobbyMode == 2) {
            char b[160];
            sprintf_s(b, "[LOBBY-FULL] --join primed: injecting LobbyEnter for 0x%016llX at steam-hook time.",
                      (unsigned long long)g_joinLobbyId);
            LogMain(b);
            FireLobbyEnter(g_joinLobbyId);
        }
    }
}

// LoadLibraryW is called repeatedly by Unity/MelonLoader while the Steam
// module is being resolved. Re-entering MinHook for every call is unnecessary
// and made the startup path noisy and fragile. The first successful load is
// enough because the exported Steam entry points are present when LoadLibrary
// returns.
static void HandleSteamLibraryLoad(HMODULE m) {
    if (!m) return;
    if (InterlockedCompareExchange(&g_steamApiHookAttempted, 1, 0) != 0) return;
    LogMain("steam_api64.dll loaded; installing native Steam hooks once.");
    HookSteamAPINatively(m);
}

// g_spoofSteam used from global scope
typedef BOOL (WINAPI *SetEnvironmentVariableA_t)(LPCSTR lpName, LPCSTR lpValue);
SetEnvironmentVariableA_t original_SetEnvironmentVariableA = nullptr;

BOOL WINAPI hooked_SetEnvironmentVariableA(LPCSTR lpName, LPCSTR lpValue) {
    if (g_spoofSteam == 1 && lpName && (_stricmp(lpName, "SteamAppId") == 0 || _stricmp(lpName, "SteamClientAppId") == 0 || _stricmp(lpName, "SteamGameId") == 0)) {
        if (lpValue && _stricmp(lpValue, "480") != 0) {
            LogMain("hooked_SetEnvironmentVariableA: Blocked attempt to set Steam environment variable to non-480. Forcing 480.");
            return original_SetEnvironmentVariableA(lpName, "480");
        }
    }
    return original_SetEnvironmentVariableA(lpName, lpValue);
}

typedef BOOL (WINAPI *SetEnvironmentVariableW_t)(LPCWSTR lpName, LPCWSTR lpValue);
SetEnvironmentVariableW_t original_SetEnvironmentVariableW = nullptr;

BOOL WINAPI hooked_SetEnvironmentVariableW(LPCWSTR lpName, LPCWSTR lpValue) {
    if (g_spoofSteam == 1 && lpName && (_wcsicmp(lpName, L"SteamAppId") == 0 || _wcsicmp(lpName, L"SteamClientAppId") == 0 || _wcsicmp(lpName, L"SteamGameId") == 0)) {
        if (lpValue && _wcsicmp(lpValue, L"480") != 0) {
            LogMain("hooked_SetEnvironmentVariableW: Blocked attempt to set Steam environment variable to non-480. Forcing 480.");
            return original_SetEnvironmentVariableW(lpName, L"480");
        }
    }
    return original_SetEnvironmentVariableW(lpName, lpValue);
}

// -------------------------------------------------------------
// GetEnvironmentVariable hooks (Nuclear Option for DRM bypass)
// -------------------------------------------------------------
typedef DWORD (WINAPI *GetEnvironmentVariableA_t)(LPCSTR lpName, LPSTR lpBuffer, DWORD nSize);
GetEnvironmentVariableA_t original_GetEnvironmentVariableA = nullptr;

DWORD WINAPI hooked_GetEnvironmentVariableA(LPCSTR lpName, LPSTR lpBuffer, DWORD nSize) {
    if (g_spoofSteam == 1 && lpName && (_stricmp(lpName, "SteamAppId") == 0 || _stricmp(lpName, "SteamClientAppId") == 0 || _stricmp(lpName, "SteamGameId") == 0)) {
        LogMain("hooked_GetEnvironmentVariableA: Blocked attempt to read Steam environment variable. Returning 480.");
        if (lpBuffer && nSize >= 4) {
            strcpy_s(lpBuffer, nSize, "480");
            return 3; // Length of "480"
        }
        return 4; // Buffer size needed (including null terminator)
    }
    return original_GetEnvironmentVariableA(lpName, lpBuffer, nSize);
}

typedef DWORD (WINAPI *GetEnvironmentVariableW_t)(LPCWSTR lpName, LPWSTR lpBuffer, DWORD nSize);
GetEnvironmentVariableW_t original_GetEnvironmentVariableW = nullptr;

DWORD WINAPI hooked_GetEnvironmentVariableW(LPCWSTR lpName, LPWSTR lpBuffer, DWORD nSize) {
    if (g_spoofSteam == 1 && lpName && (_wcsicmp(lpName, L"SteamAppId") == 0 || _wcsicmp(lpName, L"SteamClientAppId") == 0 || _wcsicmp(lpName, L"SteamGameId") == 0)) {
        LogMain("hooked_GetEnvironmentVariableW: Blocked attempt to read Steam environment variable. Returning 480.");
        if (lpBuffer && nSize >= 4) {
            wcscpy_s(lpBuffer, nSize, L"480");
            return 3;
        }
        return 4;
    }
    return original_GetEnvironmentVariableW(lpName, lpBuffer, nSize);
}

// LoadLibrary / GetProcAddress interception
typedef HMODULE (WINAPI *loadlib_w_t)(LPCWSTR);    loadlib_w_t    original_loadlib_w    = nullptr;
typedef HMODULE (WINAPI *loadlib_a_t)(LPCSTR);     loadlib_a_t    original_loadlib_a    = nullptr;
typedef HMODULE (WINAPI *loadlib_ex_w_t)(LPCWSTR, HANDLE, DWORD); loadlib_ex_w_t original_loadlib_ex_w = nullptr;
typedef HMODULE (WINAPI *loadlib_ex_a_t)(LPCSTR, HANDLE, DWORD);  loadlib_ex_a_t original_loadlib_ex_a = nullptr;

HMODULE WINAPI hooked_LoadLibraryW(LPCWSTR f) {
    HMODULE m = original_loadlib_w(f);
    if (f && (wcsstr(f, L"steam_api64.dll") || wcsstr(f, L"steam_api.dll"))) {
        HandleSteamLibraryLoad(m);
    }
    return m;
}
HMODULE WINAPI hooked_LoadLibraryA(LPCSTR f) {
    HMODULE m = original_loadlib_a(f);
    if (f && (strstr(f, "steam_api64.dll") || strstr(f, "steam_api.dll"))) { 
        HandleSteamLibraryLoad(m);
    }
    return m;
}
HMODULE WINAPI hooked_LoadLibraryExW(LPCWSTR f, HANDLE h, DWORD fl) {
    HMODULE m = original_loadlib_ex_w(f, h, fl);
    if (f && (wcsstr(f, L"steam_api64.dll") || wcsstr(f, L"steam_api.dll"))) { 
        HandleSteamLibraryLoad(m);
    }
    return m;
}
HMODULE WINAPI hooked_LoadLibraryExA(LPCSTR f, HANDLE h, DWORD fl) {
    HMODULE m = original_loadlib_ex_a(f, h, fl);
    if (f && (strstr(f, "steam_api64.dll") || strstr(f, "steam_api.dll"))) {
        HandleSteamLibraryLoad(m);
    }
    return m;
}
// ============================================================
// DLL Entry Point
// ============================================================
typedef int (WSAAPI *connect_t)(SOCKET, const struct sockaddr*, int);
typedef int (WSAAPI *WSAConnect_t)(SOCKET, const struct sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);
typedef int (WSAAPI *sendto_t)(SOCKET, const char*, int, int, const struct sockaddr*, int);
typedef int (WSAAPI *WSASendTo_t)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const struct sockaddr*, int, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int (WSAAPI *getaddrinfo_t)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);
typedef int (WSAAPI *GetAddrInfoW_t)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);
typedef int (WSAAPI *recv_t)(SOCKET, char*, int, int);
typedef int (WSAAPI *send_t)(SOCKET, const char*, int, int);
typedef struct hostent* (WSAAPI *gethostbyname_t)(const char*);

connect_t original_connect = nullptr;
WSAConnect_t original_WSAConnect = nullptr;
sendto_t original_sendto = nullptr;
WSASendTo_t original_WSASendTo = nullptr;
getaddrinfo_t original_getaddrinfo = nullptr;
GetAddrInfoW_t original_getaddrinfoW = nullptr;
recv_t original_recv = nullptr;
send_t original_send = nullptr;
gethostbyname_t original_gethostbyname = nullptr;

// Track which sockets connected to which localhost port (for TCP send logging)
#include <mutex>
static std::mutex g_socketMapMutex;
static std::map<SOCKET, uint16_t> g_socketToPort;

// Expose original function pointers for TcpBridge.cpp (bypass hooks)
typedef int (WSAAPI *RawSend_t)(SOCKET, const char*, int, int);
typedef int (WSAAPI *RawRecv_t)(SOCKET, char*, int, int);
typedef int (WSAAPI *RawConnect_t)(SOCKET, const struct sockaddr*, int);
extern "C" RawSend_t    g_bridge_original_send    = nullptr;
extern "C" RawRecv_t    g_bridge_original_recv    = nullptr;
extern "C" RawConnect_t g_bridge_original_connect = nullptr;

// Patch "ownsApp":false -> "ownsApp":true in HTTP responses from foliesapp.com
// This bypasses Mimic Party's backend ownership check without touching SSL certs.
static void PatchOwnsApp(char* buf, int len) {
    const char* needle = "\"ownsApp\":false";
    const char* replace = "\"ownsApp\":true ";
    const int nlen = (int)strlen(needle);
    for (int i = 0; i <= len - nlen; i++) {
        if (memcmp(buf + i, needle, nlen) == 0) {
            memcpy(buf + i, replace, nlen);
            LogMain("[PATCH] ownsApp patched false->true in foliesapp response!");
            return;
        }
    }
}

int WSAAPI hooked_recv(SOCKET s, char* buf, int len, int flags) {
    int result = original_recv(s, buf, len, flags);
    if (result > 0 && buf) {
        // Only patch if this looks like an HTTP response containing ownsApp
        if (memchr(buf, '{', (size_t)result) != nullptr) {
            PatchOwnsApp(buf, result);
        }
    }
    return result;
}



static bool IsPhotonPort(uint16_t port) {
    return port == 5058 || port == 5055 || port == 5056 || port == 4533 || port == 27000 || port == 27001 || port == 27002;
}

static uint16_t NormalizePhotonPort(uint16_t port) {
    if (port == 27000) return 5058;
    if (port == 27001) return 5055;
    if (port == 27002) return 5056;
    return port;
}

int WSAAPI hooked_connect(SOCKET s, const struct sockaddr* name, int namelen) {
    if (name && name->sa_family == AF_INET && namelen >= (int)sizeof(sockaddr_in)) {
        const sockaddr_in* addr4 = (const sockaddr_in*)name;
        uint16_t port = ntohs(addr4->sin_port);
        uint32_t ip = ntohl(addr4->sin_addr.s_addr);
        static int logCount = 0;
        if (logCount < 40) {
            char msg[256]; sprintf_s(msg, "[NET] connect: %u.%u.%u.%u:%u%s",
                addr4->sin_addr.S_un.S_un_b.s_b1, addr4->sin_addr.S_un.S_un_b.s_b2,
                addr4->sin_addr.S_un.S_un_b.s_b3, addr4->sin_addr.S_un.S_un_b.s_b4, port,
                ip == 0x7F000001 ? " (localhost)" : "");
            LogMain(msg);
            ++logCount;
        }
        // Track localhost connections for TCP send logging. We only redirect
        // Photon traffic to localhost when NAMESERVER actually points at
        // 127.0.0.1 (LuxonCore mode). For a remote relay (online-fix.me),
        // we must let the original destination through.
        uint16_t targetPort = NormalizePhotonPort(port);
        bool wantRedir = NameServerIsLocal() && (targetPort != port || (IsPhotonPort(port) && ip != 0x7F000001));
        if (wantRedir) {
            sockaddr_in local = *addr4;
            local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            local.sin_port = htons(targetPort);
            char msg[256]; sprintf_s(msg, "[NET] connect REDIRECT: %u.%u.%u.%u:%u -> 127.0.0.1:%u",
                addr4->sin_addr.S_un.S_un_b.s_b1, addr4->sin_addr.S_un.S_un_b.s_b2,
                addr4->sin_addr.S_un.S_un_b.s_b3, addr4->sin_addr.S_un.S_un_b.s_b4, port, targetPort);
            LogMain(msg);
            int ret = original_connect(s, (const struct sockaddr*)&local, sizeof(local));
            if (ret == 0 || WSAGetLastError() == WSAEWOULDBLOCK) {
                std::lock_guard<std::mutex> lk(g_socketMapMutex);
                g_socketToPort[s] = targetPort;
            }
            return ret;
        }
        if (ip == 0x7F000001 && (IsPhotonPort(port) || port == 443)) {
            std::lock_guard<std::mutex> lk(g_socketMapMutex);
            g_socketToPort[s] = port;
        }
    }
    return original_connect(s, name, namelen);
}

int WSAAPI hooked_send(SOCKET s, const char* buf, int len, int flags) {
    uint16_t trackedPort = 0;
    {
        std::lock_guard<std::mutex> lk(g_socketMapMutex);
        auto it = g_socketToPort.find(s);
        if (it != g_socketToPort.end()) trackedPort = it->second;
    }
    if (trackedPort && buf && len > 0) {
        static int sendLogCount = 0;
        if (sendLogCount < 60) {
            int dumpLen = len < 64 ? len : 64;
            char hex[200]; int pos = 0;
            for (int i = 0; i < dumpLen && pos < 190; i++)
                pos += sprintf_s(hex + pos, sizeof(hex) - pos, "%02X ", (uint8_t)buf[i]);
            char msg[512];
            sprintf_s(msg, "[TCP-SEND] port=%u len=%d first=%d bytes: %s", trackedPort, len, dumpLen, hex);
            LogMain(msg);
            ++sendLogCount;
        }
    }
    return original_send(s, buf, len, flags);
}

int WSAAPI hooked_WSAConnect(SOCKET s, const struct sockaddr* name, int namelen, LPWSABUF lpCallerData, LPWSABUF lpCalleeData, LPQOS lpSQOS, LPQOS lpGQOS) {
    if (name && name->sa_family == AF_INET && namelen >= (int)sizeof(sockaddr_in)) {
        const sockaddr_in* addr4 = (const sockaddr_in*)name;
        uint16_t port = ntohs(addr4->sin_port);
        uint16_t targetPort = NormalizePhotonPort(port);
        bool wantRedir = NameServerIsLocal() && (targetPort != port || (IsPhotonPort(port) && addr4->sin_addr.s_addr != htonl(INADDR_LOOPBACK)));
        if (wantRedir) {
            sockaddr_in local = *addr4;
            local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            local.sin_port = htons(targetPort);
            char msg[256]; sprintf_s(msg, "[NET] WSAConnect redirect: port %u -> 127.0.0.1:%u", port, targetPort);
            LogMain(msg);
            return original_WSAConnect(s, (const struct sockaddr*)&local, sizeof(local), lpCallerData, lpCalleeData, lpSQOS, lpGQOS);
        }
    }
    return original_WSAConnect(s, name, namelen, lpCallerData, lpCalleeData, lpSQOS, lpGQOS);
}

int WSAAPI hooked_sendto(SOCKET s, const char* buf, int len, int flags, const struct sockaddr* to, int tolen) {
    if (to && to->sa_family == AF_INET && tolen >= (int)sizeof(sockaddr_in)) {
        const sockaddr_in* addr4 = (const sockaddr_in*)to;
        uint16_t port = ntohs(addr4->sin_port);
        uint32_t ip = ntohl(addr4->sin_addr.s_addr);
        static int logCount = 0;
        if (logCount < 40) {
            char msg[256]; sprintf_s(msg, "[NET] sendto: %u.%u.%u.%u:%u (%d bytes)%s",
                addr4->sin_addr.S_un.S_un_b.s_b1, addr4->sin_addr.S_un.S_un_b.s_b2,
                addr4->sin_addr.S_un.S_un_b.s_b3, addr4->sin_addr.S_un.S_un_b.s_b4, port, len,
                ip == 0x7F000001 ? " (localhost)" : "");
            LogMain(msg);
            ++logCount;
        }
        uint16_t targetPort = NormalizePhotonPort(port);
        bool wantRedir = NameServerIsLocal() && (targetPort != port || (IsPhotonPort(port) && ip != 0x7F000001));
        if (wantRedir) {
            sockaddr_in local = *addr4;
            local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            local.sin_port = htons(targetPort);
            char msg[256]; sprintf_s(msg, "[NET] sendto REDIRECT: %u.%u.%u.%u:%u -> 127.0.0.1:%u",
                addr4->sin_addr.S_un.S_un_b.s_b1, addr4->sin_addr.S_un.S_un_b.s_b2,
                addr4->sin_addr.S_un.S_un_b.s_b3, addr4->sin_addr.S_un.S_un_b.s_b4, port, targetPort);
            LogMain(msg);
            return original_sendto(s, buf, len, flags, (const struct sockaddr*)&local, sizeof(local));
        }
    }
    return original_sendto(s, buf, len, flags, to, tolen);
}

int WSAAPI hooked_WSASendTo(SOCKET s, LPWSABUF lpBuffers, DWORD dwBufferCount, LPDWORD lpNumberOfBytesSent, DWORD dwFlags, const struct sockaddr* lpTo, int iTolen, LPWSAOVERLAPPED lpOverlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine) {
    if (lpTo && lpTo->sa_family == AF_INET && iTolen >= (int)sizeof(sockaddr_in)) {
        const sockaddr_in* addr4 = (const sockaddr_in*)lpTo;
        uint16_t port = ntohs(addr4->sin_port);
        uint16_t targetPort = NormalizePhotonPort(port);
        bool wantRedir = NameServerIsLocal() && (targetPort != port || (IsPhotonPort(port) && addr4->sin_addr.s_addr != htonl(INADDR_LOOPBACK)));
        if (wantRedir) {
            sockaddr_in local = *addr4;
            local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            local.sin_port = htons(targetPort);
            static bool logged = false;
            if (!logged) {
                char msg[256]; sprintf_s(msg, "[NET] WSASendTo redirect: port %u -> 127.0.0.1:%u", port, targetPort);
                LogMain(msg);
                logged = true;
            }
            return original_WSASendTo(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags, (const struct sockaddr*)&local, sizeof(local), lpOverlapped, lpCompletionRoutine);
        }
    }
    return original_WSASendTo(s, lpBuffers, dwBufferCount, lpNumberOfBytesSent, dwFlags, lpTo, iTolen, lpOverlapped, lpCompletionRoutine);
}

static bool ContainsInsensitiveA(PCSTR value, const char* needle) {
    if (!value || !needle || !*needle) return false;
    const size_t needleLen = strlen(needle);
    for (const char* p = value; *p; ++p) {
        if (_strnicmp(p, needle, needleLen) == 0) return true;
    }
    return false;
}

static bool ContainsInsensitiveW(PCWSTR value, const wchar_t* needle) {
    if (!value || !needle || !*needle) return false;
    const size_t needleLen = wcslen(needle);
    for (const wchar_t* p = value; *p; ++p) {
        if (_wcsnicmp(p, needle, needleLen) == 0) return true;
    }
    return false;
}

static bool IsPhotonHostnameA(PCSTR host) {
    return ContainsInsensitiveA(host, "photonengine.io") ||
           ContainsInsensitiveA(host, "photonengine.com") ||
           ContainsInsensitiveA(host, "exitgames.com") ||
           ContainsInsensitiveA(host, "online-fix.me");
}

static bool IsPhotonHostnameW(PCWSTR host) {
    return ContainsInsensitiveW(host, L"photonengine.io") ||
           ContainsInsensitiveW(host, L"photonengine.com") ||
           ContainsInsensitiveW(host, L"exitgames.com") ||
           ContainsInsensitiveW(host, L"online-fix.me");
}

struct hostent* WSAAPI hooked_gethostbyname(const char* name) {
    if (IsPhotonHostnameA(name)) {
        char msg[256]; sprintf_s(msg, "[DNS] gethostbyname: '%s' -> 127.0.0.1", name);
        LogMain(msg);
        name = "127.0.0.1";
    }
    return original_gethostbyname(name);
}

int WSAAPI hooked_getaddrinfo(PCSTR pNodeName, PCSTR pServiceName, const ADDRINFOA* pHints, PADDRINFOA* ppResult) {
    if (pNodeName) {
        static int dnsLogCount = 0;
        if (dnsLogCount < 30) {
            char msg[512]; sprintf_s(msg, "[DNS] getaddrinfo: '%s' port='%s'", pNodeName, pServiceName ? pServiceName : "(null)");
            LogMain(msg);
            ++dnsLogCount;
        }
    }
    if (IsPhotonHostnameA(pNodeName)) {
        LogMain("[DNS] Photon Cloud hostname -> 127.0.0.1 (LuxonCore)");
        pNodeName = "127.0.0.1";
    }
    return original_getaddrinfo(pNodeName, pServiceName, pHints, ppResult);
}

int WSAAPI hooked_getaddrinfoW(PCWSTR pNodeName, PCWSTR pServiceName, const ADDRINFOW* pHints, PADDRINFOW* ppResult) {
    if (IsPhotonHostnameW(pNodeName)) {
        pNodeName = L"127.0.0.1";
    }
    return original_getaddrinfoW(pNodeName, pServiceName, pHints, ppResult);
}

// ============================================================
// Auto-detect Steam AppId from library manifests
// ============================================================
static void AutoDetectAndSetSteamAppId(const char* exePath) {
    if (real_game_appid != 0) {
        char appIdStr[32]; sprintf_s(appIdStr, "%u", real_game_appid);
        SetEnvironmentVariableA("SteamAppId", appIdStr);
        SetEnvironmentVariableA("SteamGameId", appIdStr);
        char msg[256]; sprintf_s(msg, "Auto-set SteamAppId=%u from OnlineFix.ini", real_game_appid);
        LogMain(msg);
        return;
    }
    std::string path = exePath;
    size_t s1 = path.find_last_of("\\/");
    if (s1 == std::string::npos) return;
    std::string gameDir = path.substr(0, s1);
    size_t s2 = gameDir.find_last_of("\\/");
    if (s2 == std::string::npos) return;
    std::string gameName = gameDir.substr(s2 + 1);
    std::string commonDir = gameDir.substr(0, s2);
    size_t s3 = commonDir.find_last_of("\\/");
    if (s3 == std::string::npos) return;
    std::string steamAppsDir = commonDir.substr(0, s3);

    WIN32_FIND_DATAA fd;
    std::string pattern = steamAppsDir + "\\appmanifest_*.acf";
    HANDLE hFind = FindFirstFileA(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        char msg[512]; sprintf_s(msg, "AutoDetect: no manifests found in '%s'", steamAppsDir.c_str());
        LogMain(msg);
        return;
    }
    uint32_t foundAppId = 0;
    do {
        std::string manifestPath = steamAppsDir + "\\" + fd.cFileName;
        FILE* mf = nullptr; fopen_s(&mf, manifestPath.c_str(), "r");
        if (!mf) continue;
        char line[512];
        while (fgets(line, sizeof(line), mf)) {
            char* p = strstr(line, "\"installdir\"");
            if (!p) continue;
            p = strchr(p + 12, '"');
            if (!p) continue;
            p++;
            char* end = strchr(p, '"');
            if (!end) continue;
            *end = '\0';
            if (_stricmp(p, gameName.c_str()) == 0) {
                const char* underscore = strchr(fd.cFileName, '_');
                if (underscore) foundAppId = (uint32_t)atoi(underscore + 1);
            }
            break;
        }
        fclose(mf);
        if (foundAppId != 0) break;
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);

    if (foundAppId != 0) {
        real_game_appid = foundAppId;
        char appIdStr[32]; sprintf_s(appIdStr, "%u", foundAppId);
        SetEnvironmentVariableA("SteamAppId", appIdStr);
        SetEnvironmentVariableA("SteamGameId", appIdStr);
        char msg[256]; sprintf_s(msg, "Auto-detected SteamAppId=%u from Steam manifest (game='%s')", foundAppId, gameName.c_str());
        LogMain(msg);
    } else {
        char msg[256]; sprintf_s(msg, "AutoDetect: no manifest matched game dir '%s'", gameName.c_str());
        LogMain(msg);
    }
}

// ============================================================
// Mini HTTP server - serves correct JSON for foliesapp.com API
// ============================================================
static SOCKET CreateMockListenSocket(uint16_t port) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return INVALID_SOCKET;
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        closesocket(s);
        return INVALID_SOCKET;
    }
    listen(s, 8);
    return s;
}

static DWORD WINAPI FoliesApiServerThread(LPVOID) {
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2,2), &wsaData);

    SOCKET srv80 = CreateMockListenSocket(80);
    if (srv80 == INVALID_SOCKET) srv80 = CreateMockListenSocket(8080);
    SOCKET srv443 = INVALID_SOCKET; // port 443 disabled to avoid intercepting TLS

    if (srv80 == INVALID_SOCKET && srv443 == INVALID_SOCKET) {
        LogMain("[MockServer] bind() failed on all ports (80, 443)");
        return 1;
    }

    if (srv80 != INVALID_SOCKET)  LogMain("[MockServer] Listening on 127.0.0.1:80");
    if (srv443 != INVALID_SOCKET) LogMain("[MockServer] Listening on 127.0.0.1:443");

    // Enriched mock payload: besides ownsApp, Mimic Party's lobby panel
    // consults author/admin/level fields. Returning the full set keeps
    // SetUpAddBot & co. from asserting "niveau 0, il en faut 2" and
    // crashing in the il2cpp lazy class init that follows. Extra fields
    // on games that do not read them are ignored.
    const char* jsonBody =
        "{\"success\":true,"
        "\"isNewPlayer\":false,"
        "\"referralUnlocked\":false,"
        "\"referralPending\":\"\","
        "\"referralsEarned\":0,"
        "\"ownsApp\":true,"
        "\"isAuthor\":true,"
        "\"author\":true,"
        "\"isAdmin\":true,"
        "\"admin\":true,"
        "\"isModerator\":true,"
        "\"moderator\":true,"
        "\"adminLevel\":2,"
        "\"authorLevel\":2,"
        "\"level\":2,"
        "\"role\":\"admin\","
        "\"roles\":[\"admin\",\"author\",\"moderator\"],"
        "\"permissions\":[\"all\"],"
        "\"canAddBots\":true,"
        "\"canKick\":true,"
        "\"canStart\":true}";
    char response[512];
    int bodyLen = (int)strlen(jsonBody);
    sprintf_s(response, sizeof(response),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: %d\r\n"
        "Connection: close\r\n"
        "\r\n"
        "%s",
        bodyLen, jsonBody);
    int responseLen = (int)strlen(response);

    while (true) {
        fd_set readSet;
        FD_ZERO(&readSet);
        if (srv80 != INVALID_SOCKET) FD_SET(srv80, &readSet);
        if (srv443 != INVALID_SOCKET) FD_SET(srv443, &readSet);
        timeval tv = {2, 0};
        int sel = select(0, &readSet, nullptr, nullptr, &tv);
        if (sel <= 0) continue;

        SOCKET listenHit = INVALID_SOCKET;
        if (srv80 != INVALID_SOCKET && FD_ISSET(srv80, &readSet)) listenHit = srv80;
        else if (srv443 != INVALID_SOCKET && FD_ISSET(srv443, &readSet)) listenHit = srv443;
        if (listenHit == INVALID_SOCKET) continue;

        SOCKET client = accept(listenHit, nullptr, nullptr);
        if (client == INVALID_SOCKET) continue;

        char reqBuf[4096] = {};
        recv(client, reqBuf, sizeof(reqBuf) - 1, 0);
        LogMain("[MockServer] Incoming request - serving ownsApp:true");
        send(client, response, responseLen, 0);
        closesocket(client);
    }
    if (srv80 != INVALID_SOCKET) closesocket(srv80);
    if (srv443 != INVALID_SOCKET) closesocket(srv443);
    return 0;
}

#ifdef PAYLOAD_SKIP_DLLMAIN
extern "C" void payload_fused_init(HINSTANCE hinstDLL);
extern "C" void payload_fused_shutdown();
static BOOL __payload_body_attach(HINSTANCE hinstDLL);
static BOOL __payload_body_detach();
extern "C" void payload_fused_init(HINSTANCE hinstDLL) { __payload_body_attach(hinstDLL); }
extern "C" void payload_fused_shutdown() { __payload_body_detach(); }
static BOOL __payload_body_attach(HINSTANCE hinstDLL)
#else
BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
#endif
{
#ifndef PAYLOAD_SKIP_DLLMAIN
    switch (fdwReason) {
    case DLL_PROCESS_ATTACH: {
#endif
        DisableThreadLibraryCalls(hinstDLL);
        InitLogging();
        ReadLobbyModeFile();
        ParseCommandLineForConnect(); // may override file (autonomous shift+tab)
        ReadBridgeLobbyFile();        // first attempt; poller below retries while we wait
        CreateThread(nullptr, 0, BridgeLobbyPoller, nullptr, 0, nullptr);
        {
            char b[200]; sprintf_s(b,
                "[LOBBY-MODE] g_lobbyMode=%d (%s), role=%s, join_lobby=0x%016llX",
                g_lobbyMode,
                g_lobbyMode == 2 ? "FULL" : g_lobbyMode == 1 ? "MEDIUM" : "LIGHT",
                g_lobbyRoleJoin ? "JOIN" : "HOST",
                (unsigned long long)g_joinLobbyId);
            LogMain(b);
        }

        // A second copy of the payload (for example one injected from another
        // DLL path while MelonLoader is active) would install a second set of
        // MinHook detours into the same GameAssembly. Claim the current
        // process before touching MinHook so only one payload instance owns
        // hooks.
        char mutexName[96];
        sprintf_s(mutexName, "Local\\PhotonLoader.Payload.%lu",
                  (unsigned long)GetCurrentProcessId());
        g_payloadInstanceMutex = CreateMutexA(nullptr, FALSE, mutexName);
        const DWORD mutexError = GetLastError();
        if (g_payloadInstanceMutex && mutexError == ERROR_ALREADY_EXISTS) {
            OutputDebugStringA("PhotonLoader.Payload: duplicate instance ignored.\n");
            return TRUE;
        }
        g_payloadOwnsHooks = true;

        if (MH_Initialize() != MH_OK) { 
            LogMain("ERROR: MH_Initialize failed."); 
            return TRUE; 
        }
        char attachMsg[96];
        sprintf_s(attachMsg, "=== DLL_PROCESS_ATTACH pid=%lu ===",
                  (unsigned long)GetCurrentProcessId());
        LogMain(attachMsg);

        // -------------------------------------------------------
        // Spoof Steam AppId to 480 (Spacewar) if enabled in ini
        // This MUST be done before steam_api64.dll is loaded to fix Lobby AccessDenied.
        char exePath[MAX_PATH];
        GetModuleFileNameA(NULL, exePath, MAX_PATH);
        std::string iniPath = exePath;
        iniPath = iniPath.substr(0, iniPath.find_last_of("\\/")) + "\\photon_crack.ini";

        LoadRealGameAppIdFromOnlineFix(exePath);
        
        g_spoofSteam = GetPrivateProfileIntA("Photon", "SpoofSteamAuth", 1, iniPath.c_str());
        // The ownership gate is a client-side UI gate.  Default it on for this
        // loader so using the real AppId does not stop the local Photon test
        // before the networking path can be exercised.  It has no effect on
        // games that do not contain Mimick.Core.GameOwnership.
        g_bypassOwnership = GetPrivateProfileIntA("Photon", "BypassOwnership", 1, iniPath.c_str());
        char ownershipMode[128];
        sprintf_s(ownershipMode, "Ownership gate bypass: %s (set Photon/BypassOwnership=0 to disable).",
                  g_bypassOwnership == 1 ? "enabled" : "disabled");
        LogMain(ownershipMode);
        
        if (g_spoofSteam == 1) {
            SetFileAttributesA("steam_appid.txt", FILE_ATTRIBUTE_NORMAL);
            DeleteFileA("steam_appid.txt");
            FILE* f = nullptr;
            fopen_s(&f, "steam_appid.txt", "w");
            if (f) {
                fprintf(f, "480");
                fclose(f);
                LogMain("Created steam_appid.txt with 480 to force Steam AppId (fixes Lobby AccessDenied).");
            } else {
                LogMain("WARNING: Failed to write steam_appid.txt (Permission denied?). Facepunch games might read the old AppId!");
            }
            SetEnvironmentVariableA("SteamAppId", "480");
            SetEnvironmentVariableA("SteamGameId", "480");
        } else {
            AutoDetectAndSetSteamAppId(exePath);
        }

        // ============ CRASH BISECTION FLAGS ============
        // Enable groups one at a time to find which one crashes.
        #define ENABLE_STEAM_HOOKS    1  // Steam API hooks + AppId auto-detect
        #define ENABLE_KERNEL32_HOOKS 0  // CRASHES Phasmophobia — needs bisection later
        #define ENABLE_WS2_32_HOOKS   1  // Network hooks (connect, sendto, getaddrinfo, etc.)
        #define ENABLE_MOCK_SERVER    1  // FoliesApiServerThread on port 80
        #define ENABLE_ENGINE_THREAD  1  // EngineDetection + IL2CPP/Mono patch threads

        {
            char bisectMsg[256];
            sprintf_s(bisectMsg, "BISECT: steam=%d kernel32=%d ws2_32=%d mockserver=%d engine=%d",
                ENABLE_STEAM_HOOKS, ENABLE_KERNEL32_HOOKS, ENABLE_WS2_32_HOOKS,
                ENABLE_MOCK_SERVER, ENABLE_ENGINE_THREAD);
            LogMain(bisectMsg);
        }

        #if ENABLE_STEAM_HOOKS
        // Pre-hook steam_api64.dll / steam_api.dll if it's already loaded by the process statically
        HMODULE hSteam = GetSteamApiModule();
        if (hSteam) {
            HandleSteamLibraryLoad(hSteam);
        }
        #if !ENABLE_KERNEL32_HOOKS
        // Without LoadLibrary hooks, we need a polling thread to catch steam_api64.dll / steam_api.dll
        struct SteamPollHelper {
            static DWORD WINAPI ThreadProc(LPVOID) {
                extern void LogMain(const char*);
                for (int i = 0; i < 300; i++) {
                    HMODULE h = GetSteamApiModule();
                    if (h) {
                        extern void HandleSteamLibraryLoad(HMODULE);
                        HandleSteamLibraryLoad(h);
                        LogMain("SteamPollThread: steam_api module detected and hooked.");
                        return 0;
                    }
                    Sleep(100);
                }
                LogMain("SteamPollThread: timeout after 30s.");
                return 0;
            }
        };
        if (!hSteam) {
            CreateThread(nullptr, 0, SteamPollHelper::ThreadProc, nullptr, 0, nullptr);
            LogMain("SteamPollThread started (kernel32 hooks disabled).");
        }
        #endif
        #endif

        // -------------------------------------------------------
        // STEP 1: Enable LoadLibrary & Environment Variable hooks
        // -------------------------------------------------------
        #if ENABLE_KERNEL32_HOOKS
        {
            void* pLLW  = nullptr, *pLLA  = nullptr;
            void* pLLEW = nullptr, *pLLEA = nullptr;
            void* pSEVA = nullptr, *pSEVW = nullptr;
            void* pGEVA = nullptr, *pGEVW = nullptr;

            auto installApiHook = [&](LPCSTR name, LPVOID detour, LPVOID* original,
                                      void** target) {
                *original = nullptr;
                MH_STATUS createStatus = MH_CreateHookApiEx(L"kernel32", name, detour,
                                                              original, target);
                if (createStatus == MH_ERROR_ALREADY_CREATED) {
                    char msg[192];
                    sprintf_s(msg, "kernel32 hook skipped: %s already owned by another detour", name);
                    LogMain(msg);
                    *target = nullptr;
                    return;
                }
                if (createStatus != MH_OK || !*target || !*original) {
                    char msg[192];
                    sprintf_s(msg, "kernel32 hook skipped: %s create=%d target=%p original=%p",
                              name, (int)createStatus, *target, *original);
                    LogMain(msg);
                    if (createStatus == MH_OK && *target) MH_RemoveHook(*target);
                    *target = nullptr;
                    return;
                }
                MH_STATUS enableStatus = MH_EnableHook(*target);
                if (enableStatus != MH_OK && enableStatus != MH_ERROR_ENABLED) {
                    char msg[192];
                    sprintf_s(msg, "kernel32 hook enable failed: %s status=%d", name,
                              (int)enableStatus);
                    LogMain(msg);
                    MH_RemoveHook(*target);
                    *target = nullptr;
                }
            };

            installApiHook("LoadLibraryW", &hooked_LoadLibraryW,
                           (LPVOID*)&original_loadlib_w, &pLLW);
            installApiHook("LoadLibraryA", &hooked_LoadLibraryA,
                           (LPVOID*)&original_loadlib_a, &pLLA);
            installApiHook("LoadLibraryExW", &hooked_LoadLibraryExW,
                           (LPVOID*)&original_loadlib_ex_w, &pLLEW);
            installApiHook("LoadLibraryExA", &hooked_LoadLibraryExA,
                           (LPVOID*)&original_loadlib_ex_a, &pLLEA);
            installApiHook("SetEnvironmentVariableA", &hooked_SetEnvironmentVariableA,
                           (LPVOID*)&original_SetEnvironmentVariableA, &pSEVA);
            installApiHook("SetEnvironmentVariableW", &hooked_SetEnvironmentVariableW,
                           (LPVOID*)&original_SetEnvironmentVariableW, &pSEVW);
            installApiHook("GetEnvironmentVariableA", &hooked_GetEnvironmentVariableA,
                           (LPVOID*)&original_GetEnvironmentVariableA, &pGEVA);
            installApiHook("GetEnvironmentVariableW", &hooked_GetEnvironmentVariableW,
                           (LPVOID*)&original_GetEnvironmentVariableW, &pGEVW);
            
            LogMain("LoadLibrary and EnvVar hooks ENABLED immediately.");
        }
        #else
        LogMain("BISECT: kernel32 hooks SKIPPED.");
        #endif
        // -------------------------------------------------------
        // STEP 3: Install network hooks
        // Force-load ws2_32.dll and hook via GetProcAddress + individual MH_EnableHook.
        // -------------------------------------------------------
        #if ENABLE_WS2_32_HOOKS
        {
            HMODULE hWs2 = LoadLibraryA("ws2_32.dll");
            if (!hWs2) hWs2 = GetModuleHandleA("ws2_32.dll");
            
            if (hWs2) {
                void* pConnect     = (void*)GetProcAddress(hWs2, "connect");
                void* pWSAConnect  = (void*)GetProcAddress(hWs2, "WSAConnect");
                void* pSendto      = (void*)GetProcAddress(hWs2, "sendto");
                void* pWSASendTo   = (void*)GetProcAddress(hWs2, "WSASendTo");
                void* pGetAddrInfo = (void*)GetProcAddress(hWs2, "getaddrinfo");
                void* pGetAddrInfoW= (void*)GetProcAddress(hWs2, "GetAddrInfoW");
                void* pRecv        = (void*)GetProcAddress(hWs2, "recv");
                void* pSend        = (void*)GetProcAddress(hWs2, "send");
                void* pGethostbyname = (void*)GetProcAddress(hWs2, "gethostbyname");

                char addrBuf[512];
                sprintf_s(addrBuf, "ws2_32 addrs: connect=%p sendto=%p getaddrinfo=%p GetAddrInfoW=%p gethostbyname=%p",
                    pConnect, pSendto, pGetAddrInfo, pGetAddrInfoW, pGethostbyname);
                LogMain(addrBuf);

                // Create hooks
                MH_STATUS sc1 = pConnect      ? MH_CreateHook(pConnect,      &hooked_connect,      (LPVOID*)&original_connect)      : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc2 = pWSAConnect   ? MH_CreateHook(pWSAConnect,   &hooked_WSAConnect,   (LPVOID*)&original_WSAConnect)   : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc3 = pSendto       ? MH_CreateHook(pSendto,       &hooked_sendto,       (LPVOID*)&original_sendto)       : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc4 = pWSASendTo    ? MH_CreateHook(pWSASendTo,    &hooked_WSASendTo,    (LPVOID*)&original_WSASendTo)    : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc5 = pGetAddrInfo  ? MH_CreateHook(pGetAddrInfo,  &hooked_getaddrinfo,  (LPVOID*)&original_getaddrinfo)  : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc6 = pGetAddrInfoW ? MH_CreateHook(pGetAddrInfoW, &hooked_getaddrinfoW, (LPVOID*)&original_getaddrinfoW) : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc7 = pRecv         ? MH_CreateHook(pRecv,         &hooked_recv,         (LPVOID*)&original_recv)         : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc9 = pSend         ? MH_CreateHook(pSend,         &hooked_send,         (LPVOID*)&original_send)         : MH_ERROR_FUNCTION_NOT_FOUND;
                MH_STATUS sc8 = pGethostbyname? MH_CreateHook(pGethostbyname,&hooked_gethostbyname,(LPVOID*)&original_gethostbyname): MH_ERROR_FUNCTION_NOT_FOUND;

                // Enable each one individually and log
                MH_STATUS se1 = (sc1 == MH_OK && pConnect)      ? MH_EnableHook(pConnect)      : MH_ERROR_NOT_CREATED;
                MH_STATUS se2 = (sc2 == MH_OK && pWSAConnect)   ? MH_EnableHook(pWSAConnect)   : MH_ERROR_NOT_CREATED;
                MH_STATUS se3 = (sc3 == MH_OK && pSendto)       ? MH_EnableHook(pSendto)       : MH_ERROR_NOT_CREATED;
                MH_STATUS se4 = (sc4 == MH_OK && pWSASendTo)    ? MH_EnableHook(pWSASendTo)    : MH_ERROR_NOT_CREATED;
                MH_STATUS se5 = (sc5 == MH_OK && pGetAddrInfo)  ? MH_EnableHook(pGetAddrInfo)  : MH_ERROR_NOT_CREATED;
                MH_STATUS se6 = (sc6 == MH_OK && pGetAddrInfoW) ? MH_EnableHook(pGetAddrInfoW) : MH_ERROR_NOT_CREATED;
                MH_STATUS se7 = (sc7 == MH_OK && pRecv)         ? MH_EnableHook(pRecv)         : MH_ERROR_NOT_CREATED;
                MH_STATUS se9 = (sc9 == MH_OK && pSend)         ? MH_EnableHook(pSend)         : MH_ERROR_NOT_CREATED;
                MH_STATUS se8 = (sc8 == MH_OK && pGethostbyname)? MH_EnableHook(pGethostbyname): MH_ERROR_NOT_CREATED;

                char buf[512];
                sprintf_s(buf, "ws2_32 create: c=%d wc=%d st=%d wst=%d gai=%d gaiw=%d recv=%d send=%d ghn=%d", sc1, sc2, sc3, sc4, sc5, sc6, sc7, sc9, sc8);
                LogMain(buf);
                sprintf_s(buf, "ws2_32 enable: c=%d wc=%d st=%d wst=%d gai=%d gaiw=%d recv=%d send=%d ghn=%d", se1, se2, se3, se4, se5, se6, se7, se9, se8);
                LogMain(buf);
                
                // Verify: read first byte of getaddrinfo to confirm hook is active (should be 0xE9 or 0xFF for JMP)
                if (pGetAddrInfo) {
                    uint8_t firstByte = *(uint8_t*)pGetAddrInfo;
                    char vbuf[128]; sprintf_s(vbuf, "ws2_32 verify: getaddrinfo first byte = 0x%02X (0xE9=JMP rel32, 0xFF=JMP indirect)", firstByte);
                    LogMain(vbuf);
                }
                if (pConnect) {
                    uint8_t firstByte = *(uint8_t*)pConnect;
                    char vbuf[128]; sprintf_s(vbuf, "ws2_32 verify: connect first byte = 0x%02X", firstByte);
                    LogMain(vbuf);
                }
                // Expose original (pre-hook trampoline) pointers for TcpBridge
                g_bridge_original_send    = (RawSend_t)original_send;
                g_bridge_original_recv    = (RawRecv_t)original_recv;
                g_bridge_original_connect = (RawConnect_t)original_connect;
            } else {
                LogMain("CRITICAL: ws2_32.dll could not be loaded!");
            }
        }
        #else
        LogMain("BISECT: ws2_32 hooks SKIPPED.");
        #endif

        // -------------------------------------------------------
        // STEP 4: Engine-specific patches (Mono vs IL2CPP)
        // -------------------------------------------------------
        // Because we inject very early via APC, GameAssembly.dll or mono.dll
        // are not loaded yet. We must wait for them in a background thread.
        struct EngineDetection {
            static DWORD WINAPI ThreadProc(LPVOID) {
                extern void LogMain(const char*);
                
                char exePath[MAX_PATH];
                GetModuleFileNameA(NULL, exePath, MAX_PATH);
                std::string basePath = exePath;
                size_t pos = basePath.find_last_of("\\/");
                if (pos != std::string::npos) {
                    basePath = basePath.substr(0, pos + 1);
                } else {
                    basePath = "";
                }
                
                std::string gaPath = basePath + "GameAssembly.dll";
                bool isIl2cpp = (GetFileAttributesA(gaPath.c_str()) != INVALID_FILE_ATTRIBUTES);
                
                char logbuf[512];
                sprintf_s(logbuf, "EngineDetectionThread: Checking for IL2CPP at '%s'. Result: %d", gaPath.c_str(), isIl2cpp);
                LogMain(logbuf);
                
                if (isIl2cpp) {
                    LogMain("EngineDetectionThread: GameAssembly.dll found on disk. Waiting for it to load...");
                    for (int i = 0; i < 600; i++) {
                        if (GetModuleHandleA("GameAssembly.dll")) {
                            LogMain("IL2CPP game loaded. Starting Il2CppPatchThread and FusionPatchThread.");
                            extern DWORD WINAPI Il2CppPatchThread(LPVOID);
                            extern DWORD WINAPI FusionPatchThread(LPVOID);
                            CreateThread(nullptr, 0, Il2CppPatchThread, nullptr, 0, nullptr);
                            CreateThread(nullptr, 0, FusionPatchThread, nullptr, 0, nullptr);
                            return 0;
                        }
                        Sleep(100);
                    }
                } else {
                    LogMain("EngineDetectionThread: Waiting for Mono to load...");
                    for (int i = 0; i < 600; i++) {
                        if (GetModuleHandleA("mono-2.0-bdwgc.dll") || GetModuleHandleA("mono.dll")) {
                            LogMain("Mono game loaded. Starting Mono patch threads.");
                            extern DWORD WINAPI PhotonMonoPatchThread(LPVOID);
                            extern DWORD WINAPI SteamManagerPatchThread(LPVOID);
                            CreateThread(nullptr, 0, PhotonMonoPatchThread, nullptr, 0, nullptr);
                            CreateThread(nullptr, 0, SteamManagerPatchThread, nullptr, 0, nullptr);
                            return 0;
                        }
                        Sleep(100);
                    }
                }
                LogMain("EngineDetectionThread: Timeout after 60s.");
                return 0;
            }
        };
        #if ENABLE_MOCK_SERVER
        CreateThread(nullptr, 0, FoliesApiServerThread, nullptr, 0, nullptr);
        #else
        LogMain("BISECT: MockServer thread SKIPPED.");
        #endif

        // Start TCP-to-ENet bridge for games that speak ENet over TCP (Fusion 2 / WebSocket games)
        {
            extern void TcpBridge_Start();
            TcpBridge_Start();
        }

        #if ENABLE_ENGINE_THREAD
        CreateThread(nullptr, 0, EngineDetection::ThreadProc, nullptr, 0, nullptr);
        #else
        LogMain("BISECT: EngineDetection thread SKIPPED.");
        #endif
#ifdef PAYLOAD_SKIP_DLLMAIN
        return TRUE;
}
static BOOL __payload_body_detach() {
#endif
        if (g_payloadOwnsHooks) {
            MH_DisableHook(MH_ALL_HOOKS);
            MH_Uninitialize();
            g_payloadOwnsHooks = false;
        }
        if (g_payloadInstanceMutex) {
            CloseHandle(g_payloadInstanceMutex);
            g_payloadInstanceMutex = nullptr;
        }
#ifndef PAYLOAD_SKIP_DLLMAIN
        break;
    }
#endif
    return TRUE;
#ifndef PAYLOAD_SKIP_DLLMAIN
}
#else
}
#endif
