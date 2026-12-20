#include "mono_thread_guard.h"

#include <windows.h>

namespace clemtout {

typedef void* (*mono_get_root_domain_t)();
typedef void* (*mono_thread_attach_t)(void*);

static bool try_attach_now() {
    // Check every known Unity Mono module name. Unity ships mono-2.0-bdwgc.dll
    // these days; older or embedded Mono builds may use mono.dll or mono-2.0.dll.
    const wchar_t* candidates[] = {
        L"mono-2.0-bdwgc.dll",
        L"mono.dll",
        L"mono-2.0.dll",
    };

    HMODULE mono = nullptr;
    for (auto name : candidates) {
        mono = GetModuleHandleW(name);
        if (mono) break;
    }
    if (!mono) {
        return false;
    }

    auto p_root = reinterpret_cast<mono_get_root_domain_t>(
        GetProcAddress(mono, "mono_get_root_domain"));
    auto p_attach = reinterpret_cast<mono_thread_attach_t>(
        GetProcAddress(mono, "mono_thread_attach"));

    if (!p_root || !p_attach) {
        // Mono is present but the API we need is not — nothing we can do.
        // Treat as "handled" so we stop polling.
        return true;
    }

    void* domain = p_root();
    if (!domain) {
        return false; // Mono up but runtime not initialised yet; retry.
    }

    p_attach(domain);
    return true;
}

void attach_current_thread_to_mono_if_present() {
    // Poll for ~10s. Our worker threads start from DllMain, which runs before
    // Unity has had a chance to spin up Mono; the first collection cycle (when
    // things explode if we're not attached) comes only after the game has
    // allocated a few MB of managed memory, so we have time.
    for (int i = 0; i < 100; ++i) {
        if (try_attach_now()) {
            return;
        }
        Sleep(100);
    }
    // 10 seconds went by without seeing Mono — treat as a non-Mono game
    // (IL2CPP, native, UE). No attach needed.
}

} // namespace clemtout
