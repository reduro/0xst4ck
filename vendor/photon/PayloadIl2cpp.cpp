<USER_REQUEST>
#include "PayloadIl2cpp.h"
#include <cstdio>
#include <cwchar>
            const char* guidStr = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
            Il2CppString* newAppId = g_il2cpp_string_new(guidStr);
            
            FieldInfo* fRealtime = g_il2cpp_class_get_field_from_name(appSettingsClass, "AppIdRealtime");
            if (fRealtime) {
                g_il2cpp_field_set_value(settings, fRealtime, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdRealtime overwritten.");
            }
            FieldInfo* fRealtime = g_il2cpp_class_get_field_from_name(/* 
        const MethodInfo* miOpAuthOnce6 = nullptr;
        for (uint16_t i = 0; i < ppMethCount; i++) {
            const MethodInfo* m = methods[i];
            const char* nm = g_il2cpp_method_get_name(m);
            if (strcmp(nm, "OpAuthenticateOnce") == 0 && g_il2cpp_method_get_param_count(m) == 6) {
                miOpAuthOnce6 = m;
                char logb[256]; sprintf_s(logb, "  [RTC] method: '%s' params=%u ptr=%p", nm, g_il2cpp_method_get_param_count(m), m->methodPointer);
                LogIl2Cpp(logb);
            }
        }
        appSettingsClass, "AppIdRealtime");
            if (fRealtime) {
                g_il2cpp_field_set_value(settings, fRealtime, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdRealtime overwritten.");
            }
            
            FieldInfo* fFusion = g_il2cpp_class_get_field_from_name(appSettingsClass, "AppIdFusion");
            if (fFusion) {
                g_il2cpp_field_set_value(settings, fFusion, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdFusion overwritten.");
            }
            FieldInfo* fFusion = g_il2cpp_class_get_field_from_name(appSettingsClass, "AppIdFusion");
            if (fFusion) {
                g_il2cpp_field_set_value(settings, fFusion, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdFusion overwritten.");
            }
            
            FieldInfo* fVoice = g_il2cpp_class_get_field_from_name(appSettingsClass, "AppIdVoice");
            if (fVoice) {
                const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
                Il2CppString* newVoiceId = g_il2cpp_string_new(voiceGuid);
                g_il2cpp_field_set_value(settings, fVoice, &newVoiceId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdVoice overwritten.");
            }
            FieldInfo* fVoice = g_il2cpp_class_get_field_from_name(appSettingsClass, "AppIdVoice");
            if (fVoice) {
                const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
                Il2CppString* newVoiceId = g_il2cpp_string_new(voiceGuid);
                g_il2cpp_field_set_value(settings, fVoice, &newVoiceId);
                LogIl2Cpp("hook_ConnectUsingSettings: AppIdVoice overwritten.");
            }
            
            FieldInfo* fRegion = g_il2cpp_class_get_field_from_name(appSettingsClass, "FixedRegion");
            if (fRegion) {
                g_il2cpp_field_set_value(settings, fRegion, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: FixedRegion overwritten to match GUID.");
            }
        }
    }
    return orig_ConnectUsingSettings(self, settings, method);
}
            FieldInfo* fRegion = g_il2cpp_class_get_field_from_name(appSettingsClass, "FixedRegion");
            if (fRegion) {
                g_il2cpp_field_set_value(settings, fRegion, &newAppId);
                LogIl2Cpp("hook_ConnectUsingSettings: FixedRegion overwritten to match GUID.");
            }
        }
    }
    return orig_ConnectUsingSettings(self, settings, method);
}

// ============================================================
// Hooks: AppSettings AppId Getters
// ============================================================
typedef Il2CppString* (*pfGetAppId_t)(Il2CppObject* self, const MethodInfo* method);
static pfGetAppId_t orig_GetAppIdRealtime = nullptr;
static pfGetAppId_t orig_GetAppIdFusion = nullptr;
static pfGetAppId_t orig_GetAppIdVoice = nullptr;
// ============================================================
// Hooks: AppSettings AppId Getters
// ============================================================
typedef Il2CppString* (*pfGetAppId_t)(Il2CppObject* self, const MethodInfo* method);
static pfGetAppId_t orig_GetAppIdRealtime = nullptr;
static pfGetAppId_t orig_GetAppIdFusion = nullptr;
static pfGetAppId_t orig_GetAppIdVoice = nullptr;

static Il2CppString* hook_GetAppIdRealtime(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdRealtime intercepted! Forcing GUID.");
    const char* guidStr = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    return g_il2cpp_string_new(guidStr);
}
static Il2CppString* hook_GetAppIdRealtime(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdRealtime intercepted! Forcing GUID.");
    const char* guidStr = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    return g_il2cpp_string_new(guidStr);
}

static Il2CppString* hook_GetAppIdFusion(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdFusion intercepted! Forcing GUID.");
    const char* guidStr = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    return g_il2cpp_string_new(guidStr);
}
static Il2CppString* hook_GetAppIdFusion(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdFusion intercepted! Forcing GUID.");
    const char* guidStr = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    return g_il2cpp_string_new(guidStr);
}

static Il2CppString* hook_GetAppIdVoice(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdVoice intercepted! Forcing GUID.");
    const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
    return g_il2cpp_string_new(voiceGuid);
}
static Il2CppString* hook_GetAppIdVoice(Il2CppObject* self, const MethodInfo* method) {
    LogIl2Cpp("hook_GetAppIdVoice intercepted! Forcing GUID.");
    const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
    return g_il2cpp_string_new(voiceGuid);
}

static void ForcePhotonPeerToUdp(Il2CppObject* peer) {
    if (!peer) return;
    Il2CppClass* ppCls = g_il2cpp_object_get_class(peer);
    if (!ppCls) return;
    const PropertyInfo* propTP = g_il2cpp_class_get_property_from_name(ppCls, "TransportProtocol");
    if (propTP) {
        const MethodInfo* setTP = g_il2cpp_property_get_set_method((PropertyInfo*)propTP);
        if (setTP) {
            uint8_t udpProtocol = 0; // Udp
            void* args[1] = { &udpProtocol };
            Il2CppObject* exc = nullptr;
            g_il2cpp_runtime_invoke(setTP, peer, args, &exc);
            if (!exc) LogIl2Cpp("ForcePhotonPeerToUdp: Forced TransportProtocol to UDP (0).");
        }
    }
}
static void ForcePhotonPeerToUdp(Il2CppObject* peer) {
    if (!peer) return;
    Il2CppClass* ppCls = g_il2cpp_object_get_class(peer);
    if (!ppCls) return;
    const PropertyInfo* propTP = g_il2cpp_class_get_property_from_name(ppCls, "TransportProtocol");
    if (propTP) {
        const MethodInfo* setTP = g_il2cpp_property_get_set_method((PropertyInfo*)propTP);
        if (setTP) {
            uint8_t udpProtocol = 0; // Udp
            void* args[1] = { &udpProtocol };
            Il2CppObject* exc = nullptr;
            g_il2cpp_runtime_invoke(setTP, peer, args, &exc);
            if (!exc) LogIl2Cpp("ForcePhotonPeerToUdp: Forced TransportProtocol to UDP (0).");
        }
    }
}

// ============================================================
// Hook: PhotonPeer.Connect
// ============================================================
typedef bool (*pfPhotonPeer_Connect_t)(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, uint8_t customNodeId, const MethodInfo* method);
static pfPhotonPeer_Connect_t orig_PhotonPeer_Connect = nullptr;
// ============================================================
// Hook: PhotonPeer.Connect
// ============================================================
typedef bool (*pfPhotonPeer_Connect_t)(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, uint8_t customNodeId, const MethodInfo* method);
static pfPhotonPeer_Connect_t orig_PhotonPeer_Connect = nullptr;

static bool hook_PhotonPeer_Connect(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, uint8_t customNodeId, const MethodInfo* method) {
    std::string saddr = serverAddress ? Il2CppStringToStdString(serverAddress) : "";
    std::string appName = applicationName ? Il2CppStringToStdString(applicationName) : "";
    char logb[256]; sprintf_s(logb, "hook_PhotonPeer_Connect intercepted! Address='%s', AppName='%s', NodeId=%u", saddr.c_str(), appName.c_str(), (unsigned int)customNodeId);
    LogIl2Cpp(logb);
static bool hook_PhotonPeer_Connect(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, uint8_t customNodeId, const MethodInfo* method) {
    std::string saddr = serverAddress ? Il2CppStringToStdString(serverAddress) : "";
    std::string appName = applicationName ? Il2CppStringToStdString(applicationName) : "";
    char logb[256]; sprintf_s(logb, "hook_PhotonPeer_Connect intercepted! Address='%s', AppName='%s', NodeId=%u", saddr.c_str(), appName.c_str(), (unsigned int)customNodeId);
    LogIl2Cpp(logb);

    ForcePhotonPeerToUdp(self);
    ForcePhotonPeerToUdp(self);

    if (saddr.find("photonengine.io") != std::string::npos || saddr.find("photonengine.com") != std::string::npos) {
        std::string newAddr = "photonmaster.online-fix.me:5058";
        LogIl2Cpp("hook_PhotonPeer_Connect: Forcing address to UDP photonmaster.online-fix.me:5058");
        serverAddress = g_il2cpp_string_new(newAddr.c_str());
    } else {
        // Strip wss:// or ws:// from Game Server addresses
        size_t wssPos = saddr.find("wss://");
        if (wssPos != std::string::npos) saddr.replace(wssPos, 6, "");
        size_t wsPos = saddr.find("ws://");
        if (wsPos != std::string::npos) saddr.replace(wsPos, 5, "");
    if (saddr.find("photonengine.io") != std::string::npos || saddr.find("photonengine.com") != std::string::npos) {
        std::string newAddr = "photonmaster.online-fix.me:5058";
        LogIl2Cpp("hook_PhotonPeer_Connect: Forcing address to UDP photonmaster.online-fix.me:5058");
        serverAddress = g_il2cpp_string_new(newAddr.c_str());
    } else {
        // Strip wss:// or ws:// from Game Server addresses
        size_t wssPos = saddr.find("wss://");
        if (wssPos != std::string::npos) saddr.replace(wssPos, 6, "");
        size_t wsPos = saddr.find("ws://");
        if (wsPos != std::string::npos) saddr.replace(wsPos, 5, "");
        
        // Strip the Game Server port if it's 443 or something and we want UDP port, but the Master Server usually returns the correct UDP port (e.g. 5055).
        serverAddress = g_il2cpp_string_new(saddr.c_str());
    }
        // Strip the Game Server port if it's 443 or something and we want UDP port, but the Master Server usually returns the correct UDP port (e.g. 5055).
        serverAddress = g_il2cpp_string_new(saddr.c_str());
    }

    return orig_PhotonPeer_Connect(self, serverAddress, applicationName, customNodeId, method);
}
    return orig_PhotonPeer_Connect(self, serverAddress, applicationName, customNodeId, method);
}

// ============================================================
// Hook: PhotonPeer.Connect (Overload 2)
// ============================================================
typedef bool (*pfPhotonPeer_Connect2_t)(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, Il2CppObject* customObject, const MethodInfo* method);
static pfPhotonPeer_Connect2_t orig_PhotonPeer_Connect2 = nullptr;
// ============================================================
// Hook: PhotonPeer.Connect (Overload 2)
// ============================================================
typedef bool (*pfPhotonPeer_Connect2_t)(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, Il2CppObject* customObject, const MethodInfo* method);
static pfPhotonPeer_Connect2_t orig_PhotonPeer_Connect2 = nullptr;

static bool hook_PhotonPeer_Connect2(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, Il2CppObject* customObject, const MethodInfo* method) {
    std::string saddr = serverAddress ? Il2CppStringToStdString(serverAddress) : "";
    std::string appName = applicationName ? Il2CppStringToStdString(applicationName) : "";
    char logb[256]; sprintf_s(logb, "hook_PhotonPeer_Connect2 intercepted! Address='%s', AppName='%s'", saddr.c_str(), appName.c_str());
    LogIl2Cpp(logb);
static bool hook_PhotonPeer_Connect2(Il2CppObject* self, Il2CppString* serverAddress, Il2CppString* applicationName, Il2CppObject* customObject, const MethodInfo* method) {
    std::string saddr = serverAddress ? Il2CppStringToStdString(serverAddress) : "";
    std::string appName = applicationName ? Il2CppStringToStdString(applicationName) : "";
    char logb[256]; sprintf_s(logb, "hook_PhotonPeer_Connect2 intercepted! Address='%s', AppName='%s'", saddr.c_str(), appName.c_str());
    LogIl2Cpp(logb);

    ForcePhotonPeerToUdp(self);
    ForcePhotonPeerToUdp(self);

    if (saddr.find("photonengine.io") != std::string::npos || saddr.find("photonengine.com") != std::string::npos) {
        std::string newAddr = "photonmaster.online-fix.me:5058";
        LogIl2Cpp("hook_PhotonPeer_Connect2: Forcing address to UDP photonmaster.online-fix.me:5058");
        serverAddress = g_il2cpp_string_new(newAddr.c_str());
    } else {
        size_t wssPos = saddr.find("wss://");
        if (wssPos != std::string::npos) saddr.replace(wssPos, 6, "");
        size_t wsPos = saddr.find("ws://");
        if (wsPos != std::string::npos) saddr.replace(wsPos, 5, "");
    if (saddr.find("photonengine.io") != std::string::npos || saddr.find("photonengine.com") != std::string::npos) {
        std::string newAddr = "photonmaster.online-fix.me:5058";
        LogIl2Cpp("hook_PhotonPeer_Connect2: Forcing address to UDP photonmaster.online-fix.me:5058");
        serverAddress = g_il2cpp_string_new(newAddr.c_str());
    } else {
        size_t wssPos = saddr.find("wss://");
        if (wssPos != std::string::npos) saddr.replace(wssPos, 6, "");
        size_t wsPos = saddr.find("ws://");
        if (wsPos != std::string::npos) saddr.replace(wsPos, 5, "");
        
        serverAddress = g_il2cpp_string_new(saddr.c_str());
    }
        serverAddress = g_il2cpp_string_new(saddr.c_str());
    }

    return orig_PhotonPeer_Connect2(self, serverAddress, applicationName, customObject, method);
}
    return orig_PhotonPeer_Connect2(self, serverAddress, applicationName, customObject, method);
}


// ============================================================
// SteamClient.Init (Facepunch.Steamworks) Hook
// Some IL2CPP games call this directly, ignoring steam_appid.txt
// ============================================================
typedef void (*pfSteamClient_Init_t)(uint32_t, bool);
static pfSteamClient_Init_t orig_SteamClient_Init = nullptr;
// ============================================================
// SteamClient.Init (Facepunch.Steamworks) Hook
// Some IL2CPP games call this directly, ignoring steam_appid.txt
// ============================================================
typedef void (*pfSteamClient_Init_t)(uint32_t, bool);
static pfSteamClient_Init_t orig_SteamClient_Init = nullptr;

static void hook_SteamClient_Init(uint32_t appid, bool asyncCallbacks) {
    char buf[256]; sprintf_s(buf, "hook_SteamClient_Init IL2CPP intercepted! Original AppId=%u. Forcing 480.", appid);
    LogIl2Cpp(buf);
static void hook_SteamClient_Init(uint32_t appid, bool asyncCallbacks) {
    char buf[256]; sprintf_s(buf, "hook_SteamClient_Init IL2CPP intercepted! Original AppId=%u. Forcing 480.", appid);
    LogIl2Cpp(buf);
    
    extern uint32_t real_game_appid;
    if (appid != 480 && real_game_appid == 0) {
        real_game_appid = appid;
    }
    extern uint32_t real_game_appid;
    if (appid != 480 && real_game_appid == 0) {
        real_game_appid = appid;
    }
    
    orig_SteamClient_Init(480, asyncCallbacks);
}
    orig_SteamClient_Init(480, asyncCallbacks);
}

typedef void (*pfSteamClient_Init2_t)(uint32_t, bool, const MethodInfo*);
static pfSteamClient_Init2_t orig_SteamClient_Init2 = nullptr;
typedef void (*pfSteamClient_Init2_t)(uint32_t, bool, const MethodInfo*);
static pfSteamClient_Init2_t orig_SteamClient_Init2 = nullptr;

static void hook_SteamClient_Init2(uint32_t appid, bool asyncCallbacks, const MethodInfo* method) {
    char buf[256]; sprintf_s(buf, "hook_SteamClient_Init2 IL2CPP intercepted! Original AppId=%u. Forcing 480.", appid);
    LogIl2Cpp(buf);
static void hook_SteamClient_Init2(uint32_t appid, bool asyncCallbacks, const MethodInfo* method) {
    char buf[256]; sprintf_s(buf, "hook_SteamClient_Init2 IL2CPP intercepted! Original AppId=%u. Forcing 480.", appid);
    LogIl2Cpp(buf);
    
    extern uint32_t real_game_appid;
    if (appid != 480 && real_game_appid == 0) {
        real_game_appid = appid;
    }
    extern uint32_t real_game_appid;
    if (appid != 480 && real_game_appid == 0) {
        real_game_appid = appid;
    }
    
    orig_SteamClient_Init2(480, asyncCallbacks, method);
}
    orig_SteamClient_Init2(480, asyncCallbacks, method);
}

typedef uint32_t (*pfSteamClient_get_AppId_t)(const MethodInfo*);
static pfSteamClient_get_AppId_t orig_SteamClient_get_AppId = nullptr;
typedef uint32_t (*pfSteamClient_get_AppId_t)(const MethodInfo*);
static pfSteamClient_get_AppId_t orig_SteamClient_get_AppId = nullptr;

static uint32_t hook_SteamClient_get_AppId(const MethodInfo* method) {
    LogIl2Cpp("hook_SteamClient_get_AppId IL2CPP intercepted! Forcing 480.");
    return 480;
}
static uint32_t hook_SteamClient_get_AppId(const MethodInfo* method) {
    LogIl2Cpp("hook_SteamClient_get_AppId IL2CPP intercepted! Forcing 480.");
    return 480;
}


// -------------------------------------------------------------
// IL2CPP Method Hooks
// -------------------------------------------------------------
// -------------------------------------------------------------
// IL2CPP Method Hooks
// -------------------------------------------------------------


// Hook: PingMinimumOfRegions â€” bypass (same as Mono)
// ============================================================
typedef bool (*pfPingMinimumOfRegions_t)(Il2CppObject* self, void* methodInfo);
static pfPingMinimumOfRegions_t orig_PingMinimumOfRegions = nullptr;
// Hook: PingMinimumOfRegions â€” bypass (same as Mono)
// ============================================================
typedef bool (*pfPingMinimumOfRegions_t)(Il2CppObject* self, void* methodInfo);
static pfPingMinimumOfRegions_t orig_PingMinimumOfRegions = nullptr;

static const MethodInfo* FindMethodAnyParams(Il2CppClass* cls, const char* name);
static const MethodInfo* FindMethodAnyParams(Il2CppClass* cls, const char* name);

static bool hook_PingMinimumOfRegions(Il2CppObject* self, Il2CppObject* onCompleteCallback, Il2CppString* previousSummary, const MethodInfo* methodInfo) {
    LogIl2Cpp("hook_PingMinimumOfRegions: skipped ping! Firing callback...");
    if (onCompleteCallback) {
        Il2CppClass* cbClass = g_il2cpp_object_get_class(onCompleteCallback);
        if (cbClass) {
            const MethodInfo* invokeM = FindMethodAnyParams(cbClass, "Invoke");
            if (invokeM) {
                void* args[1] = { self };
                g_il2cpp_runtime_invoke(invokeM, onCompleteCallback, args, nullptr);
                LogIl2Cpp("hook_PingMinimumOfRegions: callback fired OK.");
            } else {
                LogIl2Cpp("hook_PingMinimumOfRegions: Invoke not found on delegate.");
            }
        }
    } else {
        LogIl2Cpp("hook_PingMinimumOfRegions: onCompleteCallback is null.");
    }
    return false;
}
static bool hook_PingMinimumOfRegions(Il2CppObject* self, Il2CppObject* onCompleteCallback, Il2CppString* previousSummary, const MethodInfo* methodInfo) {
    LogIl2Cpp("hook_PingMinimumOfRegions: skipped ping! Firing callback...");
    if (onCompleteCallback) {
        Il2CppClass* cbClass = g_il2cpp_object_get_class(onCompleteCallback);
        if (cbClass) {
            const MethodInfo* invokeM = FindMethodAnyParams(cbClass, "Invoke");
            if (invokeM) {
                void* args[1] = { self };
                g_il2cpp_runtime_invoke(invokeM, onCompleteCallback, args, nullptr);
                LogIl2Cpp("hook_PingMinimumOfRegions: callback fired OK.");
            } else {
                LogIl2Cpp("hook_PingMinimumOfRegions: Invoke not found on delegate.");
            }
        }
    } else {
        LogIl2Cpp("hook_PingMinimumOfRegions: onCompleteCallback is null.");
    }
    return false;
}

// ============================================================
// Hook: OpAuthenticate â€” mirrors Mono EXACTLY
// OpAuthenticate(appId, appVersion, authValues, regionCode, getLobbyStats) = 5 params
// IL2CPP adds MethodInfo* at end
// ============================================================
typedef void* (*pfOpAuthenticate4_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, const MethodInfo* method);
static pfOpAuthenticate4_t orig_OpAuthenticate4 = nullptr;
// ============================================================
// Hook: OpAuthenticate â€” mirrors Mono EXACTLY
// OpAuthenticate(appId, appVersion, authValues, regionCode, getLobbyStats) = 5 params
// IL2CPP adds MethodInfo* at end
// ============================================================
typedef void* (*pfOpAuthenticate4_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, const MethodInfo* method);
static pfOpAuthenticate4_t orig_OpAuthenticate4 = nullptr;

static void* hook_OpAuthenticate4(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticate4 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticate4: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);
static void* hook_OpAuthenticate4(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticate4 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticate4: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);

    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }
    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }

    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) {
        authValues = newAuth;
        // Check if we skipped injection because a Token was present (Game Server)
        if (newAuth == authValues) { // wait, newAuth is always assigned if not null. I will just check if Token is present!
            // Actually, PopulateOrUpdateAuthValues returns the object unmodified if Token is present.
            // Let's check explicitly inside the hook.
        }
    }
    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) {
        authValues = newAuth;
        // Check if we skipped injection because a Token was present (Game Server)
        if (newAuth == authValues) { // wait, newAuth is always assigned if not null. I will just check if Token is present!
            // Actually, PopulateOrUpdateAuthValues returns the object unmodified if Token is present.
            // Let's check explicitly inside the hook.
        }
    }
    
    // Check if Token is present
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    // Check if Token is present
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    
    if (isGameServer) {
        finalRegion = regionCode; // use original region for game server
        LogIl2Cpp("hook_OpAuthenticate4: Game Server detected, preserving original regionCode.");
    }
    if (isGameServer) {
        finalRegion = regionCode; // use original region for game server
        LogIl2Cpp("hook_OpAuthenticate4: Game Server detected, preserving original regionCode.");
    }
    
    return orig_OpAuthenticate4(self, forceAppId, appVersion, authValues, finalRegion, method);
}
    return orig_OpAuthenticate4(self, forceAppId, appVersion, authValues, finalRegion, method);
}

typedef void* (*pfOpAuthenticate5_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, bool getLobbyStats, const MethodInfo* method);
static pfOpAuthenticate5_t orig_OpAuthenticate5 = nullptr;
typedef void* (*pfOpAuthenticate5_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, bool getLobbyStats, const MethodInfo* method);
static pfOpAuthenticate5_t orig_OpAuthenticate5 = nullptr;

static void* hook_OpAuthenticate5(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, bool getLobbyStats, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticate5 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticate5: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);
static void* hook_OpAuthenticate5(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, bool getLobbyStats, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticate5 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticate5: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);

    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }
    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }

    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) authValues = newAuth;
    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) authValues = newAuth;

    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    
    if (isGameServer) {
        finalRegion = regionCode;
        LogIl2Cpp("hook_OpAuthenticate5: Game Server detected, preserving original regionCode.");
    }
    if (isGameServer) {
        finalRegion = regionCode;
        LogIl2Cpp("hook_OpAuthenticate5: Game Server detected, preserving original regionCode.");
    }

    return orig_OpAuthenticate5(self, forceAppId, appVersion, authValues, finalRegion, getLobbyStats, method);
}
    return orig_OpAuthenticate5(self, forceAppId, appVersion, authValues, finalRegion, getLobbyStats, method);
}

// ============================================================
// Hook: OpAuthenticateOnce â€” mirrors Mono EXACTLY
// OpAuthenticateOnce(appId, appVersion, authValues, regionCode, encryptionMode, expectedProtocol) = 6 params
// IL2CPP adds MethodInfo* at end
// ============================================================
typedef void* (*pfOpAuthenticateOnce5_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, const MethodInfo* method);
static pfOpAuthenticateOnce5_t orig_OpAuthenticateOnce5 = nullptr;
// ============================================================
// Hook: OpAuthenticateOnce â€” mirrors Mono EXACTLY
// OpAuthenticateOnce(appId, appVersion, authValues, regionCode, encryptionMode, expectedProtocol) = 6 params
// IL2CPP adds MethodInfo* at end
// ============================================================
typedef void* (*pfOpAuthenticateOnce5_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, const MethodInfo* method);
static pfOpAuthenticateOnce5_t orig_OpAuthenticateOnce5 = nullptr;

static void* hook_OpAuthenticateOnce5(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticateOnce5 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticateOnce5: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);
static void* hook_OpAuthenticateOnce5(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticateOnce5 intercepted!");
    std::string appIdStr = Il2CppStringToStdString(appId);
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticateOnce5: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);

    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }
    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-c3a4-4395-9707-b71118816d2b";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }

    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) authValues = newAuth;
    Il2CppString* finalRegion = forceAppId;
    Il2CppObject* newAuth = PopulateOrUpdateAuthValues_il2cpp(authValues);
    if (newAuth) authValues = newAuth;

    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* authValsCls = g_il2cpp_object_get_class(authValues);
        if (authValsCls) {
            const PropertyInfo* propToken = g_il2cpp_class_get_property_from_name(authValsCls, "Token");
            if (propToken) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)propToken);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    
    if (isGameServer) {
        finalRegion = regionCode;
        LogIl2Cpp("hook_OpAuthenticateOnce5: Game Server detected, preserving original regionCode.");
    }
    if (isGameServer) {
        finalRegion = regionCode;
        LogIl2Cpp("hook_OpAuthenticateOnce5: Game Server detected, preserving original regionCode.");
    }

    return orig_OpAuthenticateOnce5(self, forceAppId, appVersion, authValues, finalRegion, encryptionMode, method);
}
    return orig_OpAuthenticateOnce5(self, forceAppId, appVersion, authValues, finalRegion, encryptionMode, method);
}

typedef void* (*pfOpAuthenticateOnce6_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, uint8_t expectedProtocol, const MethodInfo* method);
static pfOpAuthenticateOnce6_t orig_OpAuthenticateOnce6 = nullptr;
typedef void* (*pfOpAuthenticateOnce6_t)(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, uint8_t expectedProtocol, const MethodInfo* method);
static pfOpAuthenticateOnce6_t orig_OpAuthenticateOnce6 = nullptr;

static void* hook_OpAuthenticateOnce6(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, uint8_t expectedProtocol, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticateOnce6 intercepted!");
static void* hook_OpAuthenticateOnce6(Il2CppObject* self, Il2CppString* appId, Il2CppString* appVersion, Il2CppObject* authValues, Il2CppString* regionCode, uint8_t encryptionMode, uint8_t expectedProtocol, const MethodInfo* method) {
    LogIl2Cpp("hook_OpAuthenticateOnce6 intercepted!");
    
    if (method) {
        uint32_t pcount = 0;
        if (g_il2cpp_method_get_param_count) pcount = g_il2cpp_method_get_param_count(method);
        char signLog[256]; sprintf_s(signLog, "OpAuthenticateOnce6 has %u parameters.", pcount);
        LogIl2Cpp(signLog);
    }
    if (method) {
        uint32_t pcount = 0;
        if (g_il2cpp_method_get_param_count) pcount = g_il2cpp_method_get_param_count(method);
        char signLog[256]; sprintf_s(signLog, "OpAuthenticateOnce6 has %u parameters.", pcount);
        LogIl2Cpp(signLog);
    }
    
    // SAFE string read (assuming pointers are valid or NULL)
    std::string appIdStr = appId ? Il2CppStringToStdString(appId) : "";
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    // SAFE string read (assuming pointers are valid or NULL)
    std::string appIdStr = appId ? Il2CppStringToStdString(appId) : "";
    std::string regionStr = regionCode ? Il2CppStringToStdString(regionCode) : "";
    
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticateOnce6: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);
    char logb[256]; sprintf_s(logb, "hook_OpAuthenticateOnce6: original appId='%s', region='%s'", appIdStr.c_str(), regionStr.c_str());
    LogIl2Cpp(logb);

    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);
    const char* regGuid = (g_PhotonAppIdGuid[0] != '\0') ? g_PhotonAppIdGuid : "99515094-45b7-4c98-ab70-a448c548c83d";
    bool isVoice = (appIdStr.find("dfc40a01") != std::string::npos);

    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-4475-4ceb-8b5e-4bbabcc0c2f8";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }
    Il2CppString* forceAppId = nullptr;
    if (isVoice) {
        const char* voiceGuid = (g_PhotonAppIdVoice[0] != '\0') ? g_PhotonAppIdVoice : "dfc40a01-4475-4ceb-8b5e-4bbabcc0c2f8";
        forceAppId = g_il2cpp_string_new(voiceGuid);
    } else {
        forceAppId = g_il2cpp_string_new(regGuid);
    }

    // Determine if this is a Game Server connection
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* avCls = g_il2cpp_object_get_class(authValues);
        if (avCls) {
            const PropertyInfo* tokenProp = g_il2cpp_class_get_property_from_name(avCls, "Token");
            if (tokenProp) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)tokenProp);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }
    // Determine if this is a Game Server connection
    bool isGameServer = false;
    if (authValues) {
        Il2CppClass* avCls = g_il2cpp_object_get_class(authValues);
        if (avCls) {
            const PropertyInfo* tokenProp = g_il2cpp_class_get_property_from_name(avCls, "Token");
            if (tokenProp) {
                const MethodInfo* getToken = g_il2cpp_property_get_get_method((PropertyInfo*)tokenProp);
                if (getToken) {
                    Il2CppObject* exc = nullptr;
                    Il2CppObject* tokenObj = g_il2cpp_runtime_invoke(getToken, authValues, nullptr, &exc);
                    if (!exc && tokenObj) {
                        std::string tokenStr = Il2CppStringToStdString((Il2CppString*)tokenObj);
                        if (!tokenStr.empty()) isGameServer = true;
                    }
                }
            }
        }
    }

    if (isGameServer) {
        LogIl2Cpp("hook_OpAuthenticateOnce6: Game Server detected.");
    }
    if (isGameServer) {
        LogIl2Cpp("hook_OpAuthenticateOnce6: Game Server detected.");
    }

    return orig_OpAuthenticateOnce6(self, forceAppId, appVersion, authValues, regionCode, encryptionMode, expectedProtocol, method);
}
    return orig_OpAuthenticateOnce6(self, forceAppId, appVersion, authValues, regionCode, encryptionMode, expectedProtocol, method);
}






// ============================================================
// Helper: enumerate all methods on a class and log them
// ============================================================
static void DumpClassMethods(Il2CppClass* cls, const char* className) {
    if (!cls || !g_il2cpp_class_get_methods) return;
    void* iter = nullptr;
    const MethodInfo* method = nullptr;
    int count = 0;
    while ((method = (const MethodInfo*)g_il2cpp_class_get_methods(cls, &iter)) != nullptr) {
        const char* mName = g_il2cpp_method_get_name ? g_il2cpp_method_get_name(method) : nullptr;
        uint32_t paramCount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(method) : 0;
        if (mName) {
            char buf[256];
            sprintf_s(buf, "  [%s] method: '%s' params=%u ptr=%p",
                className, mName, paramCount, method->methodPointer);
            LogIl2Cpp(buf);
        }
        count++;
        if (count > 200) break; // safety
    }
    char total[128];
    sprintf_s(total, "  [%s] total methods enumerated: %d", className, count);
    LogIl2Cpp(total);
}
// ============================================================
// Helper: enumerate all methods on a class and log them
// ============================================================
static void DumpClassMethods(Il2CppClass* cls, const char* className) {
    if (!cls || !g_il2cpp_class_get_methods) return;
    void* iter = nullptr;
    const MethodInfo* method = nullptr;
    int count = 0;
    while ((method = (const MethodInfo*)g_il2cpp_class_get_methods(cls, &iter)) != nullptr) {
        const char* mName = g_il2cpp_method_get_name ? g_il2cpp_method_get_name(method) : nullptr;
        uint32_t paramCount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(method) : 0;
        if (mName) {
            char buf[256];
            sprintf_s(buf, "  [%s] method: '%s' params=%u ptr=%p",
                className, mName, paramCount, method->methodPointer);
            LogIl2Cpp(buf);
        }
        count++;
        if (count > 200) break; // safety
    }
    char total[128];
    sprintf_s(total, "  [%s] total methods enumerated: %d", className, count);
    LogIl2Cpp(total);
}

// Helper: find a method by name on a class, trying ALL param counts
static const MethodInfo* FindMethodAnyParams(Il2CppClass* cls, const char* name) {
    if (!cls || !g_il2cpp_class_get_methods) return nullptr;
    void* iter = nullptr;
    const MethodInfo* method = nullptr;
    while ((method = (const MethodInfo*)g_il2cpp_class_get_methods(cls, &iter)) != nullptr) {
        const char* mName = g_il2cpp_method_get_name ? g_il2cpp_method_get_name(method) : nullptr;
        if (mName && strcmp(mName, name) == 0 && method->methodPointer) {
            return method;
        }
    }
    return nullptr;
}
// Helper: find a method by name on a class, trying ALL param counts
static const MethodInfo* FindMethodAnyParams(Il2CppClass* cls, const char* name) {
    if (!cls || !g_il2cpp_class_get_methods) return nullptr;
    void* iter = nullptr;
    const MethodInfo* method = nullptr;
    while ((method = (const MethodInfo*)g_il2cpp_class_get_methods(cls, &iter)) != nullptr) {
        const char* mName = g_il2cpp_method_get_name ? g_il2cpp_method_get_name(method) : nullptr;
   
<truncated 21401 bytes>

NOTE: The output was truncated because it was too long. Use a more targeted query or a smaller range to get the information you need.