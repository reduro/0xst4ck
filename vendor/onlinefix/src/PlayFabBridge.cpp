#include "PlayFabBridge.h"
#include "MonoBridge.h"
#include "SteamApi.h"
#include "PayloadLog.h"

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

namespace {
    std::atomic_bool g_monoInstalled{false};
    std::atomic_bool g_raftFallbackInstalled{false};

    std::string SteamIdString() {
        uint64_t id = SteamApi::LocalSteamId();
        return id ? std::to_string(id) : std::string("76561197960287930");
    }

    void* g_clientApiClass      = nullptr;  // PlayFab.PlayFabClientAPI
    void* g_loginCustomIdMethod = nullptr;  // LoginWithCustomID(...)
    void* g_customIdReqClass    = nullptr;  // PlayFab.ClientModels.LoginWithCustomIDRequest

    void* g_loginSuccessMethod  = nullptr;  // PlayFabManager.OnSteamLoginSuccess(LoginResult)
    void* g_loginResultClass    = nullptr;  // PlayFab.ClientModels.LoginResult
    void* g_entityTokRespClass  = nullptr;  // PlayFab.ClientModels.EntityTokenResponse
    void* g_entityKeyClass      = nullptr;  // PlayFab.ClientModels.EntityKey
    void* g_authCtxClass        = nullptr;  // PlayFab.PlayFabAuthenticationContext

    void CopyRefFieldIfPresent(void* src, void* dst, const char* fieldName) {
        if (!src || !dst) return;
        void* refVal = nullptr;
        if (MonoBridge::GetField(src, fieldName, &refVal) && refVal) {
            MonoBridge::SetField(dst, fieldName, refVal);
        }
    }

    void hkLoginWithSteam(void* request, void* resultCb, void* errorCb, void* customData, void* extraHeaders)
    {
        MonoBridge::AttachThread();
        PayloadLog::Write("PlayFab[Mono]: LoginWithSteam intercepted -> LoginWithCustomID");

        void* req = MonoBridge::NewObject(g_customIdReqClass);
        if (!req || !g_loginCustomIdMethod) {
            PayloadLog::Write("PlayFab[Mono]: cannot build CustomID request");
            return;
        }

        CopyRefFieldIfPresent(request, req, "TitleId");
        CopyRefFieldIfPresent(request, req, "InfoRequestParameters");
        CopyRefFieldIfPresent(request, req, "CustomTags");
        CopyRefFieldIfPresent(request, req, "AuthenticationContext");

        std::string id = SteamIdString();
        if (void* s = MonoBridge::NewString(id.c_str()))
            MonoBridge::SetField(req, "CustomId", s);

        uint8_t createAccount[2] = { 1, 1 };
        MonoBridge::SetField(req, "CreateAccount", createAccount);

        void* args[5] = { req, resultCb, errorCb, customData, extraHeaders };
        MonoBridge::Invoke(g_loginCustomIdMethod, nullptr, args);
    }

    bool hkReturnTrue() { return true; }

    void hkOnSteamLoginFailure(void* self, void* /*error*/)
    {
        MonoBridge::AttachThread();
        PayloadLog::Write("PlayFab[Mono]: OnSteamLoginFailure intercepted -> synthesizing LoginResult");

        if (!self || !g_loginSuccessMethod || !g_loginResultClass) return;

        void* res = MonoBridge::NewObject(g_loginResultClass);
        if (!res) return;

        const std::string sid = SteamIdString();
        char hexId[32] = {};
        uint64_t rawSid = SteamApi::LocalSteamId();
        if (!rawSid) rawSid = 76561197960287930ULL;
        std::snprintf(hexId, sizeof(hexId), "%016llX", static_cast<unsigned long long>(rawSid));

        void* sPlayFabId = MonoBridge::NewString(hexId);
        void* sTicket    = MonoBridge::NewString("SIMULATED_SESSION_TICKET");
        void* sEntToken  = MonoBridge::NewString("SIMULATED_ENTITY_TOKEN");
        void* sEntType   = MonoBridge::NewString("title_player_account");
        (void)sid;

        if (sPlayFabId) MonoBridge::SetField(res, "PlayFabId", sPlayFabId);
        if (sTicket)    MonoBridge::SetField(res, "SessionTicket", sTicket);

        if (g_entityTokRespClass) {
            if (void* etr = MonoBridge::NewObject(g_entityTokRespClass)) {
                if (sEntToken) MonoBridge::SetField(etr, "EntityToken", sEntToken);
                if (g_entityKeyClass) {
                    if (void* ek = MonoBridge::NewObject(g_entityKeyClass)) {
                        if (sPlayFabId) MonoBridge::SetField(ek, "Id", sPlayFabId);
                        if (sEntType)   MonoBridge::SetField(ek, "Type", sEntType);
                        MonoBridge::SetField(etr, "Entity", ek);
                    }
                }
                MonoBridge::SetField(res, "EntityToken", etr);
            }
        }

        if (g_authCtxClass) {
            if (void* ctx = MonoBridge::NewObject(g_authCtxClass)) {
                if (sTicket)    MonoBridge::SetField(ctx, "ClientSessionTicket", sTicket);
                if (sPlayFabId) MonoBridge::SetField(ctx, "PlayFabId", sPlayFabId);
                if (sEntToken)  MonoBridge::SetField(ctx, "EntityToken", sEntToken);
                if (sPlayFabId) MonoBridge::SetField(ctx, "EntityId", sPlayFabId);
                if (sEntType)   MonoBridge::SetField(ctx, "EntityType", sEntType);
                MonoBridge::SetField(res, "AuthenticationContext", ctx);
            }
        }

        // Also populate PlayFabSettings.staticPlayer so ExecuteCloudScript / IsClientLoggedIn see a valid session
        if (void* cSettings = MonoBridge::FindClass("PlayFab", "PlayFabSettings")) {
            if (void* mGetPlayer = MonoBridge::FindMethod(cSettings, "get_staticPlayer", 0)) {
                if (void* sp = MonoBridge::Invoke(mGetPlayer, nullptr, nullptr)) {
                    if (sTicket)    MonoBridge::SetField(sp, "ClientSessionTicket", sTicket);
                    if (sPlayFabId) MonoBridge::SetField(sp, "PlayFabId", sPlayFabId);
                    if (sEntToken)  MonoBridge::SetField(sp, "EntityToken", sEntToken);
                    if (sPlayFabId) MonoBridge::SetField(sp, "EntityId", sPlayFabId);
                    if (sEntType)   MonoBridge::SetField(sp, "EntityType", sEntType);
                }
            }
        }

        void* args[1] = { res };
        MonoBridge::Invoke(g_loginSuccessMethod, self, args);
    }

    void OnAssembly() {
        if (!MonoBridge::Ready()) return;

        if (!g_monoInstalled.load()) {
            void* api = MonoBridge::FindClass("PlayFab", "PlayFabClientAPI");
            if (api) {
                void* loginCustomId = MonoBridge::FindMethod(api, "LoginWithCustomID", -1);
                void* customIdReq   = MonoBridge::FindClass("PlayFab.ClientModels", "LoginWithCustomIDRequest");
                void* loginSteam    = MonoBridge::FindMethod(api, "LoginWithSteam", -1);
                if (loginSteam && loginCustomId && customIdReq) {
                    g_clientApiClass      = api;
                    g_loginCustomIdMethod = loginCustomId;
                    g_customIdReqClass    = customIdReq;
                    if (MonoBridge::PatchMethod(loginSteam, reinterpret_cast<void*>(hkLoginWithSteam))) {
                        g_monoInstalled.store(true);
                        PayloadLog::Write("PlayFab[Mono]: LoginWithSteam patched via absolute jump");
                    }
                }
            }
        }

        if (!g_raftFallbackInstalled.load()) {
            void* pfm = MonoBridge::FindClass("", "PlayFabManager");
            if (pfm) {
                void* mFail = MonoBridge::FindMethod(pfm, "OnSteamLoginFailure", 1);
                void* mSucc = MonoBridge::FindMethod(pfm, "OnSteamLoginSuccess", 1);
                void* cRes  = MonoBridge::FindClass("PlayFab.ClientModels", "LoginResult");
                void* cEtr  = MonoBridge::FindClass("PlayFab.ClientModels", "EntityTokenResponse");
                void* cEk   = MonoBridge::FindClass("PlayFab.ClientModels", "EntityKey");
                void* cCtx  = MonoBridge::FindClass("PlayFab", "PlayFabAuthenticationContext");
                if (mFail && mSucc && cRes) {
                    g_loginSuccessMethod = mSucc;
                    g_loginResultClass   = cRes;
                    g_entityTokRespClass = cEtr;
                    g_entityKeyClass     = cEk;
                    g_authCtxClass       = cCtx;
                    if (MonoBridge::PatchMethod(mFail, reinterpret_cast<void*>(hkOnSteamLoginFailure))) {
                        g_raftFallbackInstalled.store(true);
                        PayloadLog::Write("PlayFab[Mono]: PlayFabManager.OnSteamLoginFailure patched -> synthetic LoginResult");
                    }
                }
                if (void* cApi = MonoBridge::FindClass("PlayFab", "PlayFabClientAPI")) {
                    if (void* mLogged = MonoBridge::FindMethod(cApi, "IsClientLoggedIn", 0)) {
                        if (MonoBridge::PatchMethod(mLogged, reinterpret_cast<void*>(hkReturnTrue))) {
                            PayloadLog::Write("PlayFab[Mono]: PlayFabClientAPI.IsClientLoggedIn patched -> true");
                        }
                    }
                }
                if (cCtx) {
                    if (void* mCtxLogged = MonoBridge::FindMethod(cCtx, "IsClientLoggedIn", 0)) {
                        if (MonoBridge::PatchMethod(mCtxLogged, reinterpret_cast<void*>(hkReturnTrue))) {
                            PayloadLog::Write("PlayFab[Mono]: PlayFabAuthenticationContext.IsClientLoggedIn patched -> true");
                        }
                    }
                }
            }
        }
    }
}

namespace PlayFabBridge {

    void InstallMono() {
        MonoBridge::OnAssemblyLoaded(OnAssembly);
    }

} // namespace PlayFabBridge
