#pragma once

// Ownership spoofing for games that gate on Steam's "do you own this app"
// APIs. Installed when steam_api[64].dll loads; detours the flat C exports
// so every subscription / license / app-id probe reports the game as owned
// by the current user at CLEMTOUT_REAL_APPID.

namespace SteamOwnershipSpoof {
    void Install();
}
