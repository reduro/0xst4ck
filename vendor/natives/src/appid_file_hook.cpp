// Redirects any attempt to open "steam_appid.txt" from the game's current
// directory to our runtime root, so Steamworks can find it without us having
// to drop the file next to the game's exe.
//
// Three APIs cover the ~100% of Steamworks builds in the wild:
//   - CreateFileA / CreateFileW  (Windows, used internally by MSVCRT)
//   - fopen                      (CRT, some Steamworks builds use this directly)
//
// We don't care what the game does with the handle afterwards; we just make
// sure the handle returned is the one from the runtime root file.

#include "clemtout_fused.h"

#include <windows.h>
#include <detours.h>

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace clemtout {

static decltype(&CreateFileA) real_CreateFileA = nullptr;
static decltype(&CreateFileW) real_CreateFileW = nullptr;
typedef FILE* (__cdecl *fopen_t)(const char*, const char*);
static fopen_t real_fopen = nullptr;

static bool ends_with_ci_a(const char* s, const char* suffix) {
    if (!s || !suffix) return false;
    size_t sl = std::strlen(s);
    size_t xl = std::strlen(suffix);
    if (sl < xl) return false;
    for (size_t i = 0; i < xl; ++i) {
        char a = s[sl - xl + i]; if (a >= 'A' && a <= 'Z') a += 32;
        char b = suffix[i];      if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

static bool ends_with_ci_w(const wchar_t* s, const wchar_t* suffix) {
    if (!s || !suffix) return false;
    size_t sl = std::wcslen(s);
    size_t xl = std::wcslen(suffix);
    if (sl < xl) return false;
    for (size_t i = 0; i < xl; ++i) {
        wchar_t a = s[sl - xl + i]; if (a >= L'A' && a <= L'Z') a += 32;
        wchar_t b = suffix[i];      if (b >= L'A' && b <= L'Z') b += 32;
        if (a != b) return false;
    }
    return true;
}

static std::string runtime_appid_path_a() {
    const auto& c = config();
    if (c.runtime_root.empty()) return {};
    std::string p = c.runtime_root;
    if (p.back() != '\\' && p.back() != '/') p.push_back('\\');
    p += "steam_appid.txt";
    return p;
}

static std::wstring runtime_appid_path_w() {
    std::string a = runtime_appid_path_a();
    if (a.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, a.c_str(), -1, &w[0], n);
    return w;
}

static HANDLE WINAPI Hook_CreateFileA(LPCSTR name, DWORD access, DWORD share,
                                     LPSECURITY_ATTRIBUTES sa, DWORD create,
                                     DWORD flags, HANDLE tmpl) {
    if (name && (std::strcmp(name, "steam_appid.txt") == 0 || ends_with_ci_a(name, "\\steam_appid.txt"))) {
        auto redirected = runtime_appid_path_a();
        if (!redirected.empty()) {
            return real_CreateFileA(redirected.c_str(), access, share, sa, create, flags, tmpl);
        }
    }
    return real_CreateFileA(name, access, share, sa, create, flags, tmpl);
}

static HANDLE WINAPI Hook_CreateFileW(LPCWSTR name, DWORD access, DWORD share,
                                     LPSECURITY_ATTRIBUTES sa, DWORD create,
                                     DWORD flags, HANDLE tmpl) {
    if (name && (std::wcscmp(name, L"steam_appid.txt") == 0 || ends_with_ci_w(name, L"\\steam_appid.txt"))) {
        auto redirected = runtime_appid_path_w();
        if (!redirected.empty()) {
            return real_CreateFileW(redirected.c_str(), access, share, sa, create, flags, tmpl);
        }
    }
    return real_CreateFileW(name, access, share, sa, create, flags, tmpl);
}

static FILE* __cdecl Hook_fopen(const char* name, const char* mode) {
    if (name && (std::strcmp(name, "steam_appid.txt") == 0 || ends_with_ci_a(name, "\\steam_appid.txt"))) {
        auto redirected = runtime_appid_path_a();
        if (!redirected.empty()) {
            return real_fopen(redirected.c_str(), mode);
        }
    }
    return real_fopen(name, mode);
}

void install_appid_file_hook() {
    real_CreateFileA = CreateFileA;
    real_CreateFileW = CreateFileW;
    HMODULE crt = GetModuleHandleW(L"msvcrt.dll");
    if (crt) real_fopen = reinterpret_cast<fopen_t>(GetProcAddress(crt, "fopen"));

    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    DetourAttach(&(PVOID&)real_CreateFileA, (PVOID)Hook_CreateFileA);
    DetourAttach(&(PVOID&)real_CreateFileW, (PVOID)Hook_CreateFileW);
    if (real_fopen) {
        DetourAttach(&(PVOID&)real_fopen, (PVOID)Hook_fopen);
    }
    DetourTransactionCommit();
}

void remove_appid_file_hook() {
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    DetourDetach(&(PVOID&)real_CreateFileA, (PVOID)Hook_CreateFileA);
    DetourDetach(&(PVOID&)real_CreateFileW, (PVOID)Hook_CreateFileW);
    if (real_fopen) {
        DetourDetach(&(PVOID&)real_fopen, (PVOID)Hook_fopen);
    }
    DetourTransactionCommit();
}

} // namespace clemtout
