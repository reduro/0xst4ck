#pragma once

#include <cstdint>
#include <string>

namespace clemtout {

enum class LobbyMode : int {
    Light   = 0,
    Medium  = 1,
    Full    = 2,
};

enum class PhotonBackend : int {
    Relay      = 0,
    Rendezvous = 1,
};

enum class SteamP2PBackend : int {
    Relay    = 0,
    Spacewar = 1,
};

struct FusedConfig {
    LobbyMode       lobby_mode       = LobbyMode::Light;
    PhotonBackend   photon_backend   = PhotonBackend::Relay;
    SteamP2PBackend steam_p2p        = SteamP2PBackend::Relay;
    uint32_t        real_game_appid  = 0;
    bool            role_join        = false;
    uint64_t        join_lobby_id    = 0;
    std::string     photon_nameserver = "127.0.0.1";
    std::string     runtime_root;   // %LOCALAPPDATA%\Clemtout\runtime\<hash>
};

FusedConfig& config();

void init_fused(void* dll_module);
void shutdown_fused();

namespace photon {
    bool should_inhibit_mono_diverter();
}

} // namespace clemtout
