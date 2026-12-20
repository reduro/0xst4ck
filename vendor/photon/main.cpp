#include <iostream>
#include <string>
#include <fstream>
#include <filesystem>
#include <windows.h>
#include <tlhelp32.h>
#include "ProcessHelper.h"
#include "ManualMapper.h"

namespace fs = std::filesystem;

// ============================================================================
// Lobby-emulation mode auto-detection
// ============================================================================
// Three modes:
//   LIGHT  - passthrough CreateLobby to Steam (works for games like Content
//            Warning that happily create lobbies under Spacewar AppID 480).
//   MEDIUM - passthrough + Photon rendezvous emulated locally.
//   FULL   - synthesize everything (synthetic lobby IDs, injected
//            LobbyCreated_t callbacks, GetLobbyData served locally). Needed
//            when the game uses SteamNetworkingSockets P2P directly, or
//            when CreateLobby is rejected under 480 (REPO).
// Detection is static (scan managed DLLs for API surface), then confirmed at
// runtime by the Payload probing the first CreateLobby result.
// ============================================================================
static const char* ModeName(int m) {
    switch (m) { case 2: return "FULL"; case 1: return "MEDIUM"; default: return "LIGHT"; }
}

static std::string LoadFileSmall(const std::string& path, size_t maxBytes = 0) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    f.seekg(0, std::ios::end);
    size_t sz = (size_t)f.tellg();
    if (maxBytes && sz > maxBytes) sz = maxBytes;
    f.seekg(0);
    std::string s(sz, '\0');
    f.read(s.data(), sz);
    return s;
}

static bool ContainsAny(const std::string& hay, std::initializer_list<const char*> needles) {
    for (const char* n : needles) if (hay.find(n) != std::string::npos) return true;
    return false;
}

struct DetectResult {
    int mode = 0;           // 0=LIGHT, 1=MEDIUM, 2=FULL
    bool photonRedirect = true; // redirect Photon ports to LuxonCore (default yes for Fusion games)
    bool hasPUN = false;
    bool hasFusion = false;
};

static DetectResult DetectLobbyMode(const std::string& gameExe) {
    std::string gameDir = gameExe.substr(0, gameExe.find_last_of("\\/"));
    DetectResult r;
    try {
        for (auto& e : fs::recursive_directory_iterator(gameDir,
                        fs::directory_options::skip_permission_denied)) {
            if (!e.is_regular_file()) continue;
            auto name = e.path().filename().string();
            std::string lowerName = name;
            for (auto& c : lowerName) c = (char)::tolower((unsigned char)c);

            // Native Photon plugins
            if (lowerName == "nanosockets.dll" || lowerName == "opus_egpv.dll" || lowerName == "photonbridge.dll") {
                r.hasFusion = (lowerName != "photonbridge.dll");
                r.hasPUN = true;
            }

            if (name != "Assembly-CSharp.dll" &&
                name != "Facepunch.Steamworks.Win64.dll" &&
                name != "Steamworks.NET.dll" &&
                name != "PhotonUnityNetworking.dll" &&
                name != "Fusion.Runtime.dll" &&
                name != "ScriptingAssemblies.json" &&
                name != "global-metadata.dat" &&
                !lowerName.starts_with("photon") &&
                !lowerName.starts_with("fusion.")) continue;

            auto blob = LoadFileSmall(e.path().string(), 24 * 1024 * 1024);
            if (blob.empty()) continue;

            if (ContainsAny(blob, {
                    "CreateListenSocketP2P", "ConnectP2P",
                    "SteamNetworkingSockets_v012", "SteamNetworkingSockets_v013",
                    "InitRelayNetworkAccess", "GetRelayNetworkStatus",
                    "ISteamNetworkingSockets" })) r.mode = 2;

            if (ContainsAny(blob, {
                    "Fusion.NetworkRunner", "Fusion.CloudServices",
                    "Fusion.Runtime", "Fusion.Realtime", "Fusion.Sockets",
                    "Mimick.Fusion" })) r.hasFusion = true;

            if (ContainsAny(blob, {
                    "PhotonNetwork", "Photon.Pun.PhotonNetwork",
                    "PhotonUnityNetworking", "Photon.Realtime.LoadBalancingClient",
                    "Photon.Realtime", "PhotonVoice", "PhotonClient",
                    "ExitGames", "connectToNameServer", "opJoinOrCreateRoom" })) r.hasPUN = true;
        }
    } catch (...) {}

    // Decision tree:
    //   Fusion or PUN present -> MEDIUM/FULL, redirect Photon traffic to SteamBridge/LuxonCore.
    //   Nothing               -> LIGHT, no redirect.
    if (r.mode < 1 && (r.hasPUN || r.hasFusion)) r.mode = 1;
    r.photonRedirect = (r.mode >= 1);
    return r;
}

static void WriteModeFile(const std::string& gameDir, const DetectResult& det,
                          bool joining, const std::string& joinLobbyHex) {
    // 1. Pass configuration via environment variables (inherited by game process)
    SetEnvironmentVariableA("PHOTON_LOADER_MODE", ModeName(det.mode));
    SetEnvironmentVariableA("PHOTON_LOADER_ROLE", joining ? "JOIN" : "HOST");
    SetEnvironmentVariableA("PHOTON_REDIRECT", det.photonRedirect ? "yes" : "no");
    SetEnvironmentVariableA("PHOTON_HAS_PUN", det.hasPUN ? "1" : "0");
    SetEnvironmentVariableA("PHOTON_HAS_FUSION", det.hasFusion ? "1" : "0");
    if (joining) SetEnvironmentVariableA("PHOTON_JOIN_LOBBY", joinLobbyHex.c_str());

    // 2. Remove any legacy mode file in game directory that might trigger AC scans
    std::string legacyFile = gameDir + "\\photon_loader_mode.txt";
    DeleteFileA(legacyFile.c_str());

    // 3. Fallback: write to %TEMP% so game folder stays untouched
    char tempPath[MAX_PATH];
    DWORD tempLen = GetTempPathA(MAX_PATH, tempPath);
    if (tempLen > 0 && tempLen < MAX_PATH) {
        std::ofstream f(std::string(tempPath) + "photon_loader_mode.txt", std::ios::trunc);
        if (f) {
            f << "MODE=" << ModeName(det.mode) << "\n";
            f << "ROLE=" << (joining ? "JOIN" : "HOST") << "\n";
            f << "PHOTON_REDIRECT=" << (det.photonRedirect ? "yes" : "no") << "\n";
            f << "HAS_PUN="    << (det.hasPUN    ? "1" : "0") << "\n";
            f << "HAS_FUSION=" << (det.hasFusion ? "1" : "0") << "\n";
            if (joining) f << "JOIN_LOBBY=" << joinLobbyHex << "\n";
        }
    }
}

// ============================================================================
// APC Injection
// ============================================================================
static bool APCInject(HANDLE hProcess, HANDLE hThread, const std::string& dllPath) {
    char fullPath[MAX_PATH];
    GetFullPathNameA(dllPath.c_str(), MAX_PATH, fullPath, nullptr);

    LPVOID pRemotePath = VirtualAllocEx(hProcess, NULL, strlen(fullPath) + 1, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!pRemotePath) return false;

    WriteProcessMemory(hProcess, pRemotePath, fullPath, strlen(fullPath) + 1, NULL);

    LPVOID pLoadLibrary = (LPVOID)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA");

    if (QueueUserAPC((PAPCFUNC)pLoadLibrary, hThread, (ULONG_PTR)pRemotePath) == 0) {
        VirtualFreeEx(hProcess, pRemotePath, 0, MEM_RELEASE);
        return false;
    }
    return true;
}

// ============================================================================
// Launch a child process (non-blocking). Returns PROCESS_INFORMATION.
// ============================================================================
static PROCESS_INFORMATION LaunchChild(const std::string& exe, const std::string& args,
                                       const std::string& workDir, bool showConsole = true) {
    PROCESS_INFORMATION pi = {};
    STARTUPINFOA si = {};
    si.cb = sizeof(si);

    std::string cmdLine = "\"" + exe + "\" " + args;
    DWORD flags = showConsole ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW;

    if (!CreateProcessA(
            nullptr, cmdLine.data(), nullptr, nullptr, FALSE,
            flags, nullptr,
            workDir.empty() ? nullptr : workDir.c_str(),
            &si, &pi)) {
        std::cerr << "[-] Failed to launch: " << exe << " (err=" << GetLastError() << ")" << std::endl;
        memset(&pi, 0, sizeof(pi));
    }
    return pi;
}

static void TerminateChild(PROCESS_INFORMATION& pi) {
    if (pi.hProcess) {
        TerminateProcess(pi.hProcess, 0);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        memset(&pi, 0, sizeof(pi));
    }
}

static bool IsActiveSessionRunning() {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    DWORD myPid = GetCurrentProcessId();
    bool hasOtherLoader = false;
    bool hasLuxon = false;
    bool hasBridge = false;
    if (Process32First(hSnap, &pe)) {
        do {
            if (pe.th32ProcessID != myPid) {
                if (_stricmp(pe.szExeFile, "Loader.exe") == 0) hasOtherLoader = true;
                else if (_stricmp(pe.szExeFile, "luxon_server.exe") == 0) hasLuxon = true;
                else if (_stricmp(pe.szExeFile, "SteamBridge.exe") == 0) hasBridge = true;
            }
        } while (Process32Next(hSnap, &pe));
    }
    CloseHandle(hSnap);
    return hasOtherLoader && hasLuxon && hasBridge;
}

static void KillOrphans() {
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    if (Process32First(hSnap, &pe)) {
        DWORD myPid = GetCurrentProcessId();
        do {
            if (pe.th32ProcessID != myPid &&
                (_stricmp(pe.szExeFile, "luxon_server.exe") == 0 ||
                 _stricmp(pe.szExeFile, "SteamBridge.exe") == 0)) {
                HANDLE hP = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hP) {
                    TerminateProcess(hP, 0);
                    CloseHandle(hP);
                }
            }
        } while (Process32Next(hSnap, &pe));
    }
    CloseHandle(hSnap);
}

// ============================================================================
// Usage
// ============================================================================
static void PrintUsage() {
    std::cout << "Photon Loader — Universal Photon game launcher with P2P\n\n";
    std::cout << "Usage:\n";
    std::cout << "  Loader.exe <game.exe>                    Host; auto-detect lobby mode\n";
    std::cout << "  Loader.exe <game.exe> --join <lobbyID>   Join a friend's synthesized lobby\n";
    std::cout << "\nLobby-emulation mode is auto-detected from the game's Assembly-CSharp.dll:\n";
    std::cout << "  FULL   — synthesize every Steam lobby call (REPO, strict SDR games)\n";
    std::cout << "  MEDIUM — synth + Photon rendezvous (Fusion/PUN games)\n";
    std::cout << "  LIGHT  — passthrough CreateLobby via Spacewar (Content Warning et al.)\n";
    std::cout << "You can force a mode with --mode FULL|MEDIUM|LIGHT.\n";
    std::cout << "\nOptional overrides:\n";
    std::cout << "  --host                Force host mode (skip lobby search)\n";
    std::cout << "  --join <lobbyID>      Join target. Hex (0x...) = synth lobby, else SteamID.\n";
    std::cout << "  --mode <mode>         Override auto-detected lobby mode.\n";
    std::cout << "\nFlags:\n";
    std::cout << "  --debug       Show SteamBridge/LuxonCore console windows\n";
    std::cout << "  --overlay     Inject Steam overlay\n";
    std::cout << "  --payload <path>  Custom Payload.dll path\n";
}

// ============================================================================
// Main
// ============================================================================
int main(int argc, char* argv[]) {
    bool isSecondInstance = IsActiveSessionRunning();
    if (!isSecondInstance) {
        // Clean up any stale instances before launching
        KillOrphans();
    } else {
        SetEnvironmentVariableA("PHOTON_LOCAL_MULTI", "1");
        std::cout << "[+] Active local session detected — attaching as 2nd local instance" << std::endl;
    }

    if (argc < 2) {
        PrintUsage();
        return 1;
    }

    HANDLE hJob = CreateJobObjectA(NULL, NULL);
    if (hJob) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = {};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    std::string targetExe = argv[1];
    std::string payloadDll;
    bool injectOverlay = false; // opt-in — hooking GameOverlayRenderer64 was triggering
                                 // transient Application.isFocused=false events (Photon then
                                 // logs "AppOutOfFocusRecent" and drops reliable ACKs).
    bool debugMode = false;
    bool forceRedirect = false;
    bool forceNoRedirect = false;
    std::string bridgeMode; // "", "host", or "join"
    std::string joinTarget; // SteamID for --join
    std::string forcedMode; // "FULL" / "MEDIUM" / "LIGHT" or empty for auto

    // Parse arguments
    for (int i = 2; i < argc; i++) {
        if (_stricmp(argv[i], "--overlay") == 0) {
            injectOverlay = true;
        } else if (_stricmp(argv[i], "--no-overlay") == 0) {
            injectOverlay = false;
        } else if (_stricmp(argv[i], "--payload") == 0 && i + 1 < argc) {
            payloadDll = argv[++i];
        } else if (_stricmp(argv[i], "--host") == 0) {
            bridgeMode = "host";
        } else if (_stricmp(argv[i], "--join") == 0) {
            bridgeMode = "join";
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                joinTarget = argv[++i];
            }
        } else if (_stricmp(argv[i], "+connect_lobby") == 0 && i + 1 < argc) {
            bridgeMode = "join";
            joinTarget = argv[++i];
        } else if (_stricmp(argv[i], "--debug") == 0) {
            debugMode = true;
        } else if (_stricmp(argv[i], "--redirect") == 0) {
            forceRedirect = true;
        } else if (_stricmp(argv[i], "--no-redirect") == 0) {
            forceNoRedirect = true;
        } else if (_stricmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            forcedMode = argv[++i];
        }
    }

    // ---------------------------------------------------------------
    // Lobby-mode detection + mode file (read by Payload at DLL_ATTACH)
    // ---------------------------------------------------------------
    DetectResult det = DetectLobbyMode(targetExe);
    if (_stricmp(forcedMode.c_str(), "FULL") == 0)        det.mode = 2;
    else if (_stricmp(forcedMode.c_str(), "MEDIUM") == 0) det.mode = 1;
    else if (_stricmp(forcedMode.c_str(), "LIGHT") == 0)  det.mode = 0;

    if (forceRedirect)   det.photonRedirect = true;
    if (forceNoRedirect) det.photonRedirect = false;

    bool joining = (bridgeMode == "join" && !joinTarget.empty());
    std::string gameDirForMode = targetExe.substr(0, targetExe.find_last_of("\\/"));
    WriteModeFile(gameDirForMode, det, joining, joinTarget);
    std::cout << "[+] Lobby mode    : " << ModeName(det.mode)
              << (forcedMode.empty() ? " (auto)" : " (forced)")
              << " [PUN=" << det.hasPUN << " Fusion=" << det.hasFusion
              << " photon_redirect=" << (det.photonRedirect ? "yes" : "no") << "]"
              << std::endl;
    if (joining) std::cout << "[+] Join target   : " << joinTarget << std::endl;

    // Default payload path: next to Loader.exe
    if (payloadDll.empty()) {
        char loaderPath[MAX_PATH];
        GetModuleFileNameA(NULL, loaderPath, MAX_PATH);
        std::string loaderDir(loaderPath);
        loaderDir = loaderDir.substr(0, loaderDir.find_last_of("\\/"));
        payloadDll = loaderDir + "\\Payload.dll";
    }

    std::string gameDir = targetExe.substr(0, targetExe.find_last_of("\\/"));

    // Resolve paths for sibling executables (next to Loader.exe)
    char loaderExePath[MAX_PATH];
    GetModuleFileNameA(NULL, loaderExePath, MAX_PATH);
    std::string loaderDir(loaderExePath);
    loaderDir = loaderDir.substr(0, loaderDir.find_last_of("\\/"));

    std::string luxonExe  = loaderDir + "\\luxon_server.exe";
    std::string bridgeExe = loaderDir + "\\SteamBridge.exe";
    std::string configYml  = loaderDir + "\\config.yml";
    std::string readyFile = loaderDir + "\\bridge_ready.txt";

    std::cout << "=== Photon Loader ===" << std::endl;
    std::cout << "[+] Target     : " << targetExe << std::endl;
    std::cout << "[+] Payload    : " << payloadDll << std::endl;
    std::cout << "[+] Game dir   : " << gameDir << std::endl;

    // ---------------------------------------------------------------
    // Steam AppId handling
    // ---------------------------------------------------------------
    const std::string photonConfig = gameDir + "\\photon_crack.ini";
    const std::string onlineFixConfig = gameDir + "\\OnlineFix.ini";
    const int spoofSteam = GetPrivateProfileIntA("Photon", "SpoofSteamAuth", 0, photonConfig.c_str());
    const DWORD configuredRealAppId = GetPrivateProfileIntA("Main", "RealAppId", 0, onlineFixConfig.c_str());

    if (spoofSteam == 1) {
        SetEnvironmentVariableA("SteamAppId", "480");
        SetEnvironmentVariableA("SteamGameId", "480");
        SetEnvironmentVariableA("SteamOverlayGameId", "480");
        std::cout << "[*] Steam AppId: 480 (spoof enabled)" << std::endl;
    } else if (configuredRealAppId != 0) {
        std::string appIdStr = std::to_string(configuredRealAppId);
        SetEnvironmentVariableA("SteamAppId", appIdStr.c_str());
        SetEnvironmentVariableA("SteamGameId", appIdStr.c_str());
        SetEnvironmentVariableA("SteamOverlayGameId", appIdStr.c_str());
        std::cout << "[*] Steam AppId: " << configuredRealAppId << " (from config)" << std::endl;
    } else {
        std::cout << "[*] Steam AppId: system default" << std::endl;
    }

    // ---------------------------------------------------------------
    // Start LuxonCore (always — it listens on 15058/15055/15056,
    // SteamBridge proxies on 5058/5055/5056, no port conflict)
    // ---------------------------------------------------------------
    PROCESS_INFORMATION luxonPI = {};
    if (!isSecondInstance) {
        if (GetFileAttributesA(luxonExe.c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesA(configYml.c_str()) != INVALID_FILE_ATTRIBUTES) {
            luxonPI = LaunchChild(luxonExe, "", loaderDir, debugMode);
            if (luxonPI.hProcess) {
                if (hJob) AssignProcessToJobObject(hJob, luxonPI.hProcess);
                std::cout << "[+] LuxonCore started (ports 15058/15055/15056)"
                          << (debugMode ? " (debug)" : "") << std::endl;
                Sleep(1000);
            }
        } else {
            std::cout << "[!] LuxonCore not found" << std::endl;
        }
    }

    // ---------------------------------------------------------------
    // Start SteamBridge (transparent proxy — auto-detects host/join)
    // ---------------------------------------------------------------
    PROCESS_INFORMATION bridgePI = {};
    if (!isSecondInstance) {
        DeleteFileA(readyFile.c_str());

        if (GetFileAttributesA(bridgeExe.c_str()) != INVALID_FILE_ATTRIBUTES) {
            std::string appIdFile = loaderDir + "\\steam_appid.txt";
            FILE* f = fopen(appIdFile.c_str(), "w");
            if (f) { fprintf(f, "480"); fclose(f); }

            std::string bridgeSteamDll = loaderDir + "\\steam_api64.dll";
            if (GetFileAttributesA(bridgeSteamDll.c_str()) == INVALID_FILE_ATTRIBUTES) {
                bool copied = false;
                char steamPath[MAX_PATH] = {};
                DWORD steamPathSize = sizeof(steamPath);
                HKEY hSteamKey;
                if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_READ, &hSteamKey) == ERROR_SUCCESS) {
                    RegQueryValueExA(hSteamKey, "SteamPath", NULL, NULL, (LPBYTE)steamPath, &steamPathSize);
                    RegCloseKey(hSteamKey);
                }
                if (steamPath[0]) {
                    for (char* p = steamPath; *p; p++) if (*p == '/') *p = '\\';
                    std::string commonDir = std::string(steamPath) + "\\steamapps\\common";
                    WIN32_FIND_DATAA fd;
                    HANDLE hFind = FindFirstFileA((commonDir + "\\*").c_str(), &fd);
                    if (hFind != INVALID_HANDLE_VALUE) {
                        do {
                            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                            if (fd.cFileName[0] == '.') continue;
                            std::string candidate = commonDir + "\\" + fd.cFileName + "\\steam_api64.dll";
                            if (GetFileAttributesA(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                            HMODULE hTest = LoadLibraryExA(candidate.c_str(), NULL, DONT_RESOLVE_DLL_REFERENCES);
                            if (hTest) {
                                bool hasInit = GetProcAddress(hTest, "SteamAPI_Init") != nullptr
                                            || GetProcAddress(hTest, "SteamAPI_InitFlat") != nullptr;
                                bool hasCb   = GetProcAddress(hTest, "SteamAPI_RunCallbacks") != nullptr;
                                FreeLibrary(hTest);
                                if (hasInit && hasCb) {
                                    CopyFileA(candidate.c_str(), bridgeSteamDll.c_str(), TRUE);
                                    std::cout << "[+] Found real steam_api64.dll in: " << fd.cFileName << std::endl;
                                    copied = true;
                                }
                            }
                            if (copied) break;
                        } while (FindNextFileA(hFind, &fd));
                        FindClose(hFind);
                    }
                }
                if (!copied) {
                    std::cerr << "[!] No real steam_api64.dll found — SteamBridge may fail" << std::endl;
                }
            }

            std::string bridgeArgs;
            if (bridgeMode == "join" && !joinTarget.empty())
                bridgeArgs = "--join " + joinTarget;
            else if (bridgeMode == "host")
                bridgeArgs = "--host";

            bridgePI = LaunchChild(bridgeExe, bridgeArgs, loaderDir, debugMode);
            if (bridgePI.hProcess) {
                if (hJob) AssignProcessToJobObject(hJob, bridgePI.hProcess);
                std::cout << "[+] SteamBridge started" << (debugMode ? " (debug)" : "") << std::endl;

                // Wait for SteamBridge to finish lobby search and bind proxy ports
                std::cout << "[*] Waiting for SteamBridge..." << std::endl;
                for (int i = 0; i < 150; i++) {
                    if (GetFileAttributesA(readyFile.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        std::cout << "[+] SteamBridge ready" << std::endl;
                        break;
                    }
                    Sleep(100);
                }
            }
        }
    }

    // ---------------------------------------------------------------
    // Launch game
    // ---------------------------------------------------------------
    // Ensure game directory has steam_appid.txt = 480 so SteamAPI_Init always succeeds
    std::string gameAppId = gameDir + "\\steam_appid.txt";
    FILE* fg = fopen(gameAppId.c_str(), "w");
    if (fg) { fprintf(fg, "480"); fclose(fg); }
    SetEnvironmentVariableA("SteamAppId", "480");
    SetEnvironmentVariableA("SteamGameId", "480");
    SetEnvironmentVariableA("SteamClientAppId", "480");

    PROCESS_INFORMATION gamePI = {};
    std::cout << "[*] Launching game in SUSPENDED state..." << std::endl;
    // Pass "+connect_lobby <id>" to the game when joining, so the Payload
    // can pick it up from GetCommandLineA regardless of launch path
    // (Steam shift+tab "Join Game" uses the exact same mechanism).
    std::string extraArgs;
    if (joining) extraArgs = "+connect_lobby " + joinTarget;
    bool ok = joining
        ? ProcessHelper::CreateSuspendedProcessWithArgs(targetExe, extraArgs, gameDir, gamePI)
        : ProcessHelper::CreateSuspendedProcess(targetExe, gameDir, gamePI);
    if (!ok) {
        std::cerr << "[-] Failed to launch game." << std::endl;
        TerminateChild(luxonPI);
        TerminateChild(bridgePI);
        return 1;
    }
    std::cout << "[+] Game launched (PID: " << gamePI.dwProcessId << ")" << std::endl;
    Sleep(1000);

    // Overlay injection (optional)
    if (injectOverlay) {
        char steamPath[MAX_PATH] = {};
        DWORD dataSize = sizeof(steamPath);
        HKEY hKey;
        if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            RegQueryValueExA(hKey, "SteamPath", NULL, NULL, (LPBYTE)steamPath, &dataSize);
            RegCloseKey(hKey);
        }
        if (steamPath[0]) {
            std::string overlayDll = std::string(steamPath) + "/GameOverlayRenderer64.dll";
            if (APCInject(gamePI.hProcess, gamePI.hThread, overlayDll))
                std::cout << "[+] Steam Overlay injected" << std::endl;
        }
    }

    // Payload injection
    std::cout << "[*] Injecting Payload.dll..." << std::endl;
    if (!APCInject(gamePI.hProcess, gamePI.hThread, payloadDll)) {
        std::cerr << "[-] Payload injection failed." << std::endl;
        ProcessHelper::TerminateProcessIfRunning(gamePI);
        TerminateChild(luxonPI);
        TerminateChild(bridgePI);
        return 1;
    }
    std::cout << "[+] Payload injected" << std::endl;

    // Resume game
    std::cout << "[*] Resuming game..." << std::endl;
    if (!ProcessHelper::ResumeProcess(gamePI)) {
        std::cerr << "[-] Failed to resume game." << std::endl;
        ProcessHelper::TerminateProcessIfRunning(gamePI);
        TerminateChild(luxonPI);
        TerminateChild(bridgePI);
        return 1;
    }

    std::cout << "[*] Game running. Waiting for exit..." << std::endl;
    WaitForSingleObject(gamePI.hProcess, INFINITE);
    std::cout << "[*] Game exited." << std::endl;

    // Cleanup child processes
    CloseHandle(gamePI.hProcess);
    CloseHandle(gamePI.hThread);
    if (!isSecondInstance) {
        TerminateChild(bridgePI);
        TerminateChild(luxonPI);
        KillOrphans();
    }
    if (hJob) CloseHandle(hJob);

    return 0;
}
