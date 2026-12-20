#pragma once

#include "clemtout_fused.h"
#include <string>

namespace clemtout::detect {

struct DetectResult {
    LobbyMode mode = LobbyMode::Light;
    bool photon_redirect = true;
    bool has_pun = false;
    bool has_fusion = false;
};

DetectResult detect_from_game_dir(const std::string& game_exe_path);

} // namespace clemtout::detect
