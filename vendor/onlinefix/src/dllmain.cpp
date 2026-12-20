// ClemtoutHook.dll — Unified multiplayer hook DLL (Photon PUN/Fusion + PlayFab + EOS + Steamworks).
// Watches the process's modules and routes each multiplayer backend to its fix as its runtime/SDK appears:
//   • exports mono_get_root_domain  -> MonoBridge -> PlayFabBridge + PhotonBridge (managed)
//   • exports EOS_Initialize        -> EosBridge  (native EOS hooks)
//   • exports il2cpp_init           -> Payload IL2CPP + Fusion hooks
//   • exports SteamAPI_RunCallbacks -> SteamApi + Payload Steam hooks

#include "EosBridge.h"
#include "MonoBridge.h"
#include "PlayFabBridge.h"
#include "PhotonBridge.h"
#include "SteamApi.h"
#include "SteamEnv.h"
#include "SteamOwnershipSpoof.h"
#include "TlsIntercept.h"
#include "Pe.h"
#include "PayloadLog.h"

#if defined(CLEMTOUT_FUSED_BUILD)
#include "clemtout_fused.h"
#include "photon_backend.h"
#endif

#include <windows.h>
#include <psapi.h>
#include <atomic>
#include <cstdlib>
#include <cstring>

namespace {
    // TlsIntercept patches Schannel/OpenSSL for native HTTP PlayFab/EOS games.
    // Skip it only when Photon P2P mode was explicitly detected so Facepunch's
    // HTTP stack stays untouched (Mono PlayFab is already hooked via PlayFabBridge).
    bool HasPhotonRuntimeEnv() {
        const char* p = std::getenv("CLEMTOUT_HAS_PHOTON");
        return p && (_stricmp(p, "1") == 0 || _stricmp(p, "yes") == 0);
    }

    struct UNICODE_STRING_ { USHORT Length, MaximumLength; PWSTR Buffer; };
    struct LDR_DLL_NOTIF {
        ULONG  Flags;
        const UNICODE_STRING_* FullDllName;
        const UNICODE_STRING_* BaseDllName;
        PVOID  DllBase;
        ULONG  SizeOfImage;
    };
    using LdrNotifyFn   = VOID(CALLBACK*)(ULONG, const LDR_DLL_NOTIF*, PVOID);
    using LdrRegisterFn = LONG(NTAPI*)(ULONG, LdrNotifyFn, PVOID, PVOID*);
    constexpr ULONG LDR_LOADED = 1;

    enum Backend { Mono, Eos, Il2cpp, Steam, BackendCount };

    Backend Classify(HMODULE m) {
        if (Pe::HasExport(m, "mono_get_root_domain"))  return Mono;
        if (Pe::HasExport(m, "EOS_Initialize"))        return Eos;
        if (Pe::HasExport(m, "il2cpp_init"))           return Il2cpp;
        if (Pe::HasExport(m, "SteamAPI_RunCallbacks")) return Steam;
        return BackendCount;
    }

    std::atomic<HMODULE>  g_mod[BackendCount]{};
    std::atomic<uint32_t> g_pending{0};
    HANDLE                g_work = nullptr;

    DWORD WINAPI InstallWorker(LPVOID) {
        while (WaitForSingleObject(g_work, INFINITE) == WAIT_OBJECT_0) {
            const uint32_t due = g_pending.exchange(0);

            // Unified: EOS, PlayFab, and Photon are ALWAYS armed and activate
            // automatically when their respective module/assembly is present.
            if ((due & (1u << Eos)) && g_mod[Eos].load()) {
                EosBridge::InstallOn(g_mod[Eos].load());
            }

            if ((due & (1u << Mono)) && g_mod[Mono].load()) {
                MonoBridge::InstallOn(g_mod[Mono].load());
                MonoBridge::AttachThread();
                static std::atomic_flag subscribed = ATOMIC_FLAG_INIT;
                if (!subscribed.test_and_set()) {
                    PlayFabBridge::InstallMono();
#if defined(CLEMTOUT_FUSED_BUILD)
                    if (!clemtout::photon::should_inhibit_mono_diverter())
                        PhotonBridge::InstallMono();
                    else
                        PayloadLog::Write("fused: Luxon rendezvous active, deferring Photon to Payload+Luxon");
#else
                    PhotonBridge::InstallMono();
#endif
                }
            }

            if (due & (1u << Steam)) {
                SteamApi::OnLoaded();
                SteamOwnershipSpoof::Install();
            }

            if (due & (1u << Il2cpp)) {
                static std::atomic_flag noted = ATOMIC_FLAG_INIT;
                if (!noted.test_and_set())
                    PayloadLog::Write("IL2CPP runtime detected — handled by fused Payload Il2Cpp/Fusion threads");
            }
        }
        return 0;
    }

    void Post(Backend b) {
        g_pending.fetch_or(1u << b);
        if (g_work) SetEvent(g_work);
    }

    void RouteModule(HMODULE mod) {
        switch (Classify(mod)) {
        case Mono:   if (!g_mod[Mono].exchange(mod))   Post(Mono);   break;
        case Eos:    if (!g_mod[Eos].exchange(mod))    Post(Eos);    break;
        case Il2cpp: if (!g_mod[Il2cpp].exchange(mod)) Post(Il2cpp); break;
        case Steam:  if (!g_mod[Steam].exchange(mod))  Post(Steam);  break;
        default:     break;
        }
    }

    VOID CALLBACK OnDllLoad(ULONG reason, const LDR_DLL_NOTIF* d, PVOID) {
        if (reason == LDR_LOADED && d && d->DllBase)
            RouteModule(reinterpret_cast<HMODULE>(d->DllBase));
    }

    void SubscribeToDllLoads() {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return;
        if (auto reg = reinterpret_cast<LdrRegisterFn>(GetProcAddress(ntdll, "LdrRegisterDllNotification"))) {
            PVOID cookie = nullptr;
            reg(0, OnDllLoad, nullptr, &cookie);
        }
    }

    void ScanLoadedModules() {
        HMODULE mods[1024];
        DWORD needed = 0;
        if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) return;
        const DWORD n = (needed / sizeof(HMODULE) < 1024) ? needed / sizeof(HMODULE) : 1024;
        for (DWORD i = 0; i < n; ++i) RouteModule(mods[i]);
    }

    void LoadSteamOverlayIfPresent() {
#ifdef _WIN64
        const wchar_t* dllName = L"GameOverlayRenderer64.dll";
        const char*    logMsg  = "SteamOverlay: loaded GameOverlayRenderer64.dll";
#else
        const wchar_t* dllName = L"GameOverlayRenderer.dll";
        const char*    logMsg  = "SteamOverlay: loaded GameOverlayRenderer.dll";
#endif
        if (GetModuleHandleW(dllName)) return;
        HKEY key{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            return;
        wchar_t steamPath[MAX_PATH] = {};
        DWORD bytes = sizeof(steamPath), type = 0;
        LONG r = RegQueryValueExW(key, L"SteamPath", nullptr, &type, reinterpret_cast<LPBYTE>(steamPath), &bytes);
        RegCloseKey(key);
        if (r != ERROR_SUCCESS || type != REG_SZ || !steamPath[0]) return;
        std::wstring overlay = std::wstring(steamPath) + L"\\" + dllName;
        if (LoadLibraryW(overlay.c_str()))
            PayloadLog::Write(logMsg);
    }

    DWORD WINAPI PayloadMain(LPVOID hSelf) {
        PayloadLog::Init(static_cast<HMODULE>(hSelf));
        PayloadLog::Write("ClemtoutHook attached");

        LoadSteamOverlayIfPresent();
        SteamEnv::Install();

        g_work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (HANDLE t = CreateThread(nullptr, 0, InstallWorker, nullptr, 0, nullptr)) CloseHandle(t);

#if defined(CLEMTOUT_FUSED_BUILD)
        clemtout::init_fused(hSelf);
#endif

        if (!HasPhotonRuntimeEnv()) {
            TlsIntercept::Install();
        }

        SubscribeToDllLoads();
        ScanLoadedModules();
        return 0;
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        if (HANDLE h = CreateThread(nullptr, 0, PayloadMain, hModule, 0, nullptr))
            CloseHandle(h);
    } else if (reason == DLL_PROCESS_DETACH) {
#if defined(CLEMTOUT_FUSED_BUILD)
        clemtout::shutdown_fused();
#endif
    }
    return TRUE;
}
