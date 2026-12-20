with open(r'E:\photon\Loader\Payload.cpp', 'r', encoding='utf-8') as f:
    txt = f.read()

target = '            LogMain("HookSteamAPINatively: CancelAuthTicket natively hooked!");\n        }\n    }'

patch = '''            LogMain("HookSteamAPINatively: CancelAuthTicket natively hooked!");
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
    }'''

assert target in txt, 'target string not found'
txt = txt.replace(target, patch, 1)

with open(r'E:\photon\Loader\Payload.cpp', 'w', encoding='utf-8') as f:
    f.write(txt)
print("HookSteamAPINatively patched!")
