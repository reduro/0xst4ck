#include "mode_detect.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace clemtout::detect {

static std::string read_small(const fs::path& path, size_t max_bytes = 4 * 1024 * 1024) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    f.seekg(0, std::ios::end);
    size_t sz = static_cast<size_t>(f.tellg());
    if (max_bytes && sz > max_bytes) sz = max_bytes;
    f.seekg(0);
    std::string s(sz, '\0');
    f.read(s.data(), sz);
    return s;
}

static bool contains_any(const std::string& hay, std::initializer_list<const char*> needles) {
    for (const char* n : needles) {
        if (hay.find(n) != std::string::npos) return true;
    }
    return false;
}

DetectResult detect_from_game_dir(const std::string& game_exe_path) {
    DetectResult r;
    auto slash = game_exe_path.find_last_of("\\/");
    std::string game_dir = (slash == std::string::npos) ? "." : game_exe_path.substr(0, slash);

    try {
        for (auto& entry : fs::recursive_directory_iterator(
                 game_dir, fs::directory_options::skip_permission_denied)) {
            if (!entry.is_regular_file()) continue;
            std::string name = entry.path().filename().string();
            std::string lower = name;
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return static_cast<char>(::tolower(c)); });

            if (lower == "nanosockets.dll" || lower == "opus_egpv.dll" || lower == "photonbridge.dll") {
                r.has_fusion = (lower != "photonbridge.dll");
                r.has_pun = true;
                continue;
            }

            const bool interesting =
                name == "Assembly-CSharp.dll" ||
                name == "Facepunch.Steamworks.Win64.dll" ||
                name == "Steamworks.NET.dll" ||
                name == "PhotonUnityNetworking.dll" ||
                name == "Fusion.Runtime.dll" ||
                name == "ScriptingAssemblies.json" ||
                name == "global-metadata.dat" ||
                lower.rfind("photon", 0) == 0 ||
                lower.rfind("fusion.", 0) == 0;

            if (!interesting) continue;

            auto blob = read_small(entry.path());
            if (contains_any(blob, {"SteamNetworkingSockets", "CreateListenSocketP2P", "ConnectP2P"})) {
                r.mode = LobbyMode::Full;
            } else if (contains_any(blob, {"PhotonNetwork", "FusionBootstrap", "PUN", "LoadBalancingClient"})) {
                if (r.mode == LobbyMode::Light) r.mode = LobbyMode::Medium;
                r.has_pun = true;
            }
        }
    } catch (...) {
    }

    return r;
}

} // namespace clemtout::detect
