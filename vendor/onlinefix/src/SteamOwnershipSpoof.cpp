#include "SteamOwnershipSpoof.h"
#include "SteamApi.h"
#include "Hook.h"
#include "PayloadLog.h"

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

// Steamworks flat API prototypes we care about. `void*` stands in for the
// interface this-pointer; we never dereference it, just forward or ignore.
using AppId_t = unsigned int;
using CSteamID = unsigned long long;

using FnBIsSubscribedApp               = bool (*)(void* self, AppId_t appid);
using FnBIsSubscribed                  = bool (*)(void* self);
using FnBIsDlcInstalled                = bool (*)(void* self, AppId_t appid);
using FnBIsAppInstalled                = bool (*)(void* self, AppId_t appid);
using FnBIsSubscribedFromFreeWeekend   = bool (*)(void* self);
using FnBIsSubscribedFromFamilySharing = bool (*)(void* self);
using FnBIsLowViolence                 = bool (*)(void* self);
using FnBIsCybercafe                   = bool (*)(void* self);
using FnBIsVACBanned                   = bool (*)(void* self);
using FnBIsTimedTrial                  = bool (*)(void* self, unsigned int* secs_allowed, unsigned int* secs_played);
using FnGetAppOwner                    = CSteamID (*)(void* self);
using FnGetAppBuildId                  = int (*)(void* self);
using FnGetAppID                       = AppId_t (*)(void* self);
using FnBLoggedOn                      = bool (*)(void* self);
using FnBIsPhoneVerified               = bool (*)(void* self);
using FnBIsPhoneIdentifying            = bool (*)(void* self);
using FnBIsPhoneRequiringVerification  = bool (*)(void* self);
using FnBIsTwoFactorEnabled            = bool (*)(void* self);
using FnBIsBehindNAT                   = bool (*)(void* self);
using FnUserHasLicenseForApp           = int  (*)(void* self, CSteamID steam_id, AppId_t appid);
using FnGetSteamID                     = CSteamID (*)(void* self);
using FnIsSteamRunning                 = bool (*)();
using FnIsSteamRunningInVR             = bool (*)(void* self);
using FnIsSteamRunningOnSteamDeck      = bool (*)(void* self);
using FnBOverlayNeedsPresent           = bool (*)(void* self);
using FnRequestCurrentStats            = bool (*)(void* self);
using FnBGetAchievement                = bool (*)(void* self, const char* name, bool* achieved);

namespace {
    // Original function pointers Detours fills in. All default to nullptr,
    // meaning "no original to call back to" — our wrappers must be safe
    // without one (they are: they return constants).
    FnBIsSubscribedApp               oBIsSubscribedApp               = nullptr;
    FnBIsSubscribed                  oBIsSubscribed                  = nullptr;
    FnBIsDlcInstalled                oBIsDlcInstalled                = nullptr;
    FnBIsAppInstalled                oBIsAppInstalled                = nullptr;
    FnBIsSubscribedFromFreeWeekend   oBIsSubscribedFromFreeWeekend   = nullptr;
    FnBIsSubscribedFromFamilySharing oBIsSubscribedFromFamilySharing = nullptr;
    FnBIsLowViolence                 oBIsLowViolence                 = nullptr;
    FnBIsCybercafe                   oBIsCybercafe                   = nullptr;
    FnBIsVACBanned                   oBIsVACBanned                   = nullptr;
    FnGetAppOwner                    oGetAppOwner                    = nullptr;
    FnGetAppBuildId                  oGetAppBuildId                  = nullptr;
    FnGetAppID                       oGetAppID                       = nullptr;
    FnBLoggedOn                      oBLoggedOn                      = nullptr;
    FnBIsPhoneVerified               oBIsPhoneVerified               = nullptr;
    FnBIsPhoneIdentifying            oBIsPhoneIdentifying            = nullptr;
    FnBIsPhoneRequiringVerification  oBIsPhoneRequiringVerification  = nullptr;
    FnBIsTwoFactorEnabled            oBIsTwoFactorEnabled            = nullptr;
    FnBIsBehindNAT                   oBIsBehindNAT                   = nullptr;
    FnUserHasLicenseForApp           oUserHasLicenseForApp           = nullptr;
    FnIsSteamRunning                 oIsSteamRunning                 = nullptr;
    FnIsSteamRunningInVR             oIsSteamRunningInVR             = nullptr;
    FnIsSteamRunningOnSteamDeck      oIsSteamRunningOnSteamDeck      = nullptr;
    FnBOverlayNeedsPresent           oBOverlayNeedsPresent           = nullptr;
    FnRequestCurrentStats            oRequestCurrentStats            = nullptr;

    // Resolved once at install() from CLEMTOUT_REAL_APPID (set by the Rust
    // orchestrator). 0 means "fall back to what Steam actually reports".
    std::atomic<AppId_t> g_realAppId{0};

    AppId_t ReadRealAppId() {
        char buf[32] = {};
        DWORD n = GetEnvironmentVariableA("CLEMTOUT_REAL_APPID", buf, sizeof(buf));
        if (!n || n >= sizeof(buf)) return 0;
        char* end = nullptr;
        unsigned long v = std::strtoul(buf, &end, 10);
        return (end && end != buf) ? static_cast<AppId_t>(v) : 0;
    }

    // --- Detour wrappers. All return the user-friendly answer whether or
    //     not Steam itself would have agreed. Games stop gating on them. ---

    bool hkBIsSubscribedApp(void*, AppId_t)                          { return true; }
    bool hkBIsSubscribed(void*)                                      { return true; }
    bool hkBIsDlcInstalled(void*, AppId_t)                           { return true; }
    bool hkBIsAppInstalled(void*, AppId_t)                           { return true; }
    bool hkBIsSubscribedFromFreeWeekend(void*)                       { return false; }
    bool hkBIsSubscribedFromFamilySharing(void*)                     { return false; }
    bool hkBIsLowViolence(void*)                                     { return false; }
    bool hkBIsCybercafe(void*)                                       { return false; }
    bool hkBIsVACBanned(void*)                                       { return false; }
    bool hkBLoggedOn(void*)                                          { return true; }
    bool hkBIsPhoneVerified(void*)                                   { return true; }
    bool hkBIsPhoneIdentifying(void*)                                { return false; }
    bool hkBIsPhoneRequiringVerification(void*)                      { return false; }
    bool hkBIsTwoFactorEnabled(void*)                                { return true; }
    bool hkBIsBehindNAT(void*)                                       { return false; }
    bool hkIsSteamRunning()                                          { return true; }
    bool hkIsSteamRunningInVR(void*)                                 { return false; }
    bool hkIsSteamRunningOnSteamDeck(void*)                          { return false; }
    bool hkBOverlayNeedsPresent(void* self)                          { return oBOverlayNeedsPresent ? oBOverlayNeedsPresent(self) : false; }
    bool hkRequestCurrentStats(void*)                                { return true; }

    int hkUserHasLicenseForApp(void*, CSteamID, AppId_t) {
        return 0; // k_EUserHasLicenseResultHasLicense
    }

    int hkGetAppBuildId(void* self) {
        // Keep whatever Steam says if we can; else synth a non-zero so games
        // that use build id as freshness marker don't refuse to start.
        if (oGetAppBuildId) return oGetAppBuildId(self);
        return 1;
    }

    AppId_t hkGetAppID(void* self) {
        AppId_t real = g_realAppId.load();
        if (real != 0) return real;
        return oGetAppID ? oGetAppID(self) : 480;
    }

    CSteamID hkGetAppOwner(void* self) {
        auto getLocalId = reinterpret_cast<CSteamID (*)(void*)>(
            SteamApi::Export("SteamAPI_ISteamUser_GetSteamID"));
        void* user = SteamApi::Interface("SteamAPI_SteamUser", "SteamUser");
        if (getLocalId && user) {
            if (CSteamID id = getLocalId(user)) return id;
        }
        return oGetAppOwner ? oGetAppOwner(self) : 0ULL;
    }

    // Try both the regular and the Virt entrypoint, since some steam_api
    // builds expose one or the other. Returns true if a detour was added.
    template <typename Fn>
    bool Resolve(const char* name, Fn& slot, std::vector<Hook::Pair>& out, void* hook) {
        Fn target = reinterpret_cast<Fn>(SteamApi::Export(name));
        if (!target) return false;
        slot = target;
        out.push_back({ reinterpret_cast<void**>(&slot), hook });
        return true;
    }

    std::atomic_flag g_installed = ATOMIC_FLAG_INIT;
}

namespace SteamOwnershipSpoof {

    void Install() {
        if (g_installed.test_and_set()) return;

        g_realAppId.store(ReadRealAppId());

        std::vector<Hook::Pair> hooks;
        hooks.reserve(32);

        int attached = 0;

        attached += Resolve("SteamAPI_ISteamApps_BIsSubscribedApp",               oBIsSubscribedApp,               hooks, reinterpret_cast<void*>(hkBIsSubscribedApp));
        attached += Resolve("SteamAPI_ISteamApps_BIsSubscribed",                  oBIsSubscribed,                  hooks, reinterpret_cast<void*>(hkBIsSubscribed));
        attached += Resolve("SteamAPI_ISteamApps_BIsDlcInstalled",                oBIsDlcInstalled,                hooks, reinterpret_cast<void*>(hkBIsDlcInstalled));
        attached += Resolve("SteamAPI_ISteamApps_BIsAppInstalled",                oBIsAppInstalled,                hooks, reinterpret_cast<void*>(hkBIsAppInstalled));
        attached += Resolve("SteamAPI_ISteamApps_BIsSubscribedFromFreeWeekend",   oBIsSubscribedFromFreeWeekend,   hooks, reinterpret_cast<void*>(hkBIsSubscribedFromFreeWeekend));
        attached += Resolve("SteamAPI_ISteamApps_BIsSubscribedFromFamilySharing", oBIsSubscribedFromFamilySharing, hooks, reinterpret_cast<void*>(hkBIsSubscribedFromFamilySharing));
        attached += Resolve("SteamAPI_ISteamApps_BIsLowViolence",                 oBIsLowViolence,                 hooks, reinterpret_cast<void*>(hkBIsLowViolence));
        attached += Resolve("SteamAPI_ISteamApps_BIsCybercafe",                   oBIsCybercafe,                   hooks, reinterpret_cast<void*>(hkBIsCybercafe));
        attached += Resolve("SteamAPI_ISteamApps_GetAppOwner",                    oGetAppOwner,                    hooks, reinterpret_cast<void*>(hkGetAppOwner));
        attached += Resolve("SteamAPI_ISteamApps_GetAppBuildId",                  oGetAppBuildId,                  hooks, reinterpret_cast<void*>(hkGetAppBuildId));

        attached += Resolve("SteamAPI_ISteamUser_BLoggedOn",                      oBLoggedOn,                      hooks, reinterpret_cast<void*>(hkBLoggedOn));
        attached += Resolve("SteamAPI_ISteamUser_UserHasLicenseForApp",           oUserHasLicenseForApp,           hooks, reinterpret_cast<void*>(hkUserHasLicenseForApp));
        attached += Resolve("SteamAPI_ISteamUser_BIsPhoneVerified",               oBIsPhoneVerified,               hooks, reinterpret_cast<void*>(hkBIsPhoneVerified));
        attached += Resolve("SteamAPI_ISteamUser_BIsPhoneIdentifying",            oBIsPhoneIdentifying,            hooks, reinterpret_cast<void*>(hkBIsPhoneIdentifying));
        attached += Resolve("SteamAPI_ISteamUser_BIsPhoneRequiringVerification",  oBIsPhoneRequiringVerification,  hooks, reinterpret_cast<void*>(hkBIsPhoneRequiringVerification));
        attached += Resolve("SteamAPI_ISteamUser_BIsTwoFactorEnabled",            oBIsTwoFactorEnabled,            hooks, reinterpret_cast<void*>(hkBIsTwoFactorEnabled));
        attached += Resolve("SteamAPI_ISteamUser_BIsBehindNAT",                   oBIsBehindNAT,                   hooks, reinterpret_cast<void*>(hkBIsBehindNAT));

        // GetAppID is OFF by default: hooking it also changes the "Playing X" display Steam shows to friends.
        // Opt-in per-game via CLEMTOUT_SPOOF_GETAPPID=1 (the Rust orchestrator sets it only when a game's DRM needs it).
        if (GetEnvironmentVariableA("CLEMTOUT_SPOOF_GETAPPID", nullptr, 0) > 0) {
            attached += Resolve("SteamAPI_ISteamUtils_GetAppID",                  oGetAppID,                       hooks, reinterpret_cast<void*>(hkGetAppID));
        }
        attached += Resolve("SteamAPI_ISteamUtils_IsSteamRunningInVR",            oIsSteamRunningInVR,             hooks, reinterpret_cast<void*>(hkIsSteamRunningInVR));
        attached += Resolve("SteamAPI_ISteamUtils_IsSteamRunningOnSteamDeck",     oIsSteamRunningOnSteamDeck,      hooks, reinterpret_cast<void*>(hkIsSteamRunningOnSteamDeck));
        attached += Resolve("SteamAPI_ISteamUtils_BOverlayNeedsPresent",          oBOverlayNeedsPresent,           hooks, reinterpret_cast<void*>(hkBOverlayNeedsPresent));

        attached += Resolve("SteamAPI_ISteamUserStats_RequestCurrentStats",       oRequestCurrentStats,            hooks, reinterpret_cast<void*>(hkRequestCurrentStats));

        // Flat-module exports (no interface pointer).
        auto fnIsSteamRunning = reinterpret_cast<FnIsSteamRunning>(SteamApi::Export("SteamAPI_IsSteamRunning"));
        if (fnIsSteamRunning) {
            oIsSteamRunning = fnIsSteamRunning;
            hooks.push_back({ reinterpret_cast<void**>(&oIsSteamRunning), reinterpret_cast<void*>(hkIsSteamRunning) });
            ++attached;
        }

        if (!hooks.empty() && Hook::Attach(hooks.data(), hooks.size())) {
            PayloadLog::Write("SteamOwnershipSpoof: installed " + std::to_string(attached) +
                              " hooks (real_appid=" + std::to_string(g_realAppId.load()) + ")");
        } else if (hooks.empty()) {
            PayloadLog::Write("SteamOwnershipSpoof: no exports resolved; skipping");
        } else {
            PayloadLog::Write("SteamOwnershipSpoof: transaction failed");
        }
    }

} // namespace SteamOwnershipSpoof
