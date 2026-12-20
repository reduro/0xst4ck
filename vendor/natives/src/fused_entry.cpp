#include "clemtout_fused.h"
#include "photon_backend.h"
#include "mode_detect.h"
#include "../../photon/SteamBridge.h"

#include <windows.h>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <string>

#if defined(CLEMTOUT_FUSED_BUILD)
extern "C" void payload_fused_init(HMODULE self);
extern "C" void payload_fused_shutdown();
#endif

namespace clemtout {

void install_appid_file_hook();
void remove_appid_file_hook();

static HMODULE g_self = nullptr;
static bool    g_bridge_started = false;
static bool    g_payload_started = false;

static LobbyMode parse_mode_name(const char* s) {
    if (!s) return LobbyMode::Light;
    if (_stricmp(s, "FULL")   == 0) return LobbyMode::Full;
    if (_stricmp(s, "MEDIUM") == 0) return LobbyMode::Medium;
    return LobbyMode::Light;
}

static bool env_wants_luxon_redirect() {
    if (const char* r = std::getenv("CLEMTOUT_PHOTON_REDIRECT")) {
        return _stricmp(r, "yes") == 0 || std::strcmp(r, "1") == 0;
    }
    if (const char* b = std::getenv("CLEMTOUT_PHOTON_BACKEND")) {
        return _stricmp(b, "rendezvous") == 0;
    }
    return false;
}

static void read_env_overrides() {
    auto& c = config();
    if (env_wants_luxon_redirect()) {
        c.photon_backend = PhotonBackend::Rendezvous;
    } else {
        c.photon_backend = PhotonBackend::Relay;
    }
    if (const char* p = std::getenv("CLEMTOUT_STEAM_P2P")) {
        if (std::strcmp(p, "spacewar") == 0) c.steam_p2p = SteamP2PBackend::Spacewar;
        else                                 c.steam_p2p = SteamP2PBackend::Relay;
    }
    if (const char* m = std::getenv("CLEMTOUT_LOBBY_MODE")) {
        if (m[0] >= '0' && m[0] <= '9') {
            int v = std::atoi(m);
            c.lobby_mode = static_cast<LobbyMode>(v < 0 ? 0 : (v > 2 ? 2 : v));
        } else {
            c.lobby_mode = parse_mode_name(m);
        }
    }
    if (const char* ns = std::getenv("CLEMTOUT_PHOTON_NAMESERVER")) {
        c.photon_nameserver = ns;
    }
    if (const char* appid = std::getenv("CLEMTOUT_APPID")) {
        c.real_game_appid = static_cast<uint32_t>(std::atoi(appid));
    } else if (const char* legacy = std::getenv("CLEMTOUT_REAL_APPID")) {
        c.real_game_appid = static_cast<uint32_t>(std::atoi(legacy));
    }
    if (const char* role = std::getenv("CLEMTOUT_BRIDGE_ROLE")) {
        c.role_join = (_stricmp(role, "join") == 0);
    }
    if (const char* lobby = std::getenv("CLEMTOUT_JOIN_LOBBY")) {
        c.join_lobby_id = _strtoui64(lobby, nullptr, 0);
    }
    if (const char* root = std::getenv("CLEMTOUT_RUNTIME_ROOT")) {
        c.runtime_root = root;
    }
}

static void maybe_start_steambridge() {
    const auto& c = config();
    // SteamBridge proxies UDP 5058/5055/5056 <-> LuxonCore 15058/15055/15056;
    // start it only when LuxonCore rendezvous redirect is active.
    if (c.photon_backend != PhotonBackend::Rendezvous) return;
    if (c.lobby_mode == LobbyMode::Light) return;

    SteamBridgeInProcessConfig scfg = {};
    scfg.force_host   = !c.role_join;
    scfg.join_target  = c.role_join ? c.join_lobby_id : 0;
    scfg.runtime_root = c.runtime_root.empty() ? nullptr : c.runtime_root.c_str();
    g_bridge_started  = SteamBridge_StartInProcess(&scfg);
}

void init_fused(void* dll_module) {
    g_self = static_cast<HMODULE>(dll_module);
    read_env_overrides();

    // Install steam_appid.txt redirector first for all games (Photon, PlayFab, EOS).
    install_appid_file_hook();

    // Ensure OnlineFix's in-process Photon diverter stays enabled when Relay is active
    // and the game actually loads Photon.Realtime (harmless no-op on non-Photon games).
    if (config().photon_backend == PhotonBackend::Relay && config().lobby_mode == LobbyMode::Light) {
        config().lobby_mode = LobbyMode::Medium;
    }
    photon::start_backend(config().photon_backend);

#if defined(CLEMTOUT_FUSED_BUILD)
    // Always initialize the fused Payload (AppId enforcement, SteamClient.Init hook,
    // Ownership bypass, MockServer, PhotonSetAppId guard, IL2CPP/Fusion patches).
    // LuxonCore port redirection inside Payload is gated by CLEMTOUT_PHOTON_REDIRECT.
    g_payload_started = true;
    payload_fused_init(g_self);
#endif

    maybe_start_steambridge();
}

void shutdown_fused() {
    if (g_bridge_started) {
        SteamBridge_StopInProcess();
        g_bridge_started = false;
    }
#if defined(CLEMTOUT_FUSED_BUILD)
    if (g_payload_started) {
        payload_fused_shutdown();
        g_payload_started = false;
    }
#endif
    photon::stop_backend();
    remove_appid_file_hook();
}

} // namespace clemtout
