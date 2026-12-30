// Pure Rust version.dll proxy & Steam achievements interceptor
// Universal loader-level injection without CreateRemoteThread.
// Hooks SteamAPI_ISteamUserStats_SetAchievement via EAT without ICF collisions.

#![cfg(windows)]

use std::ffi::{c_void, CStr};
use std::fs::OpenOptions;
use std::io::Write;
use std::path::PathBuf;
use std::sync::OnceLock;
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use windows::core::PCSTR;
use windows::Win32::Foundation::{BOOL, HINSTANCE, HMODULE, TRUE};
use windows::Win32::System::LibraryLoader::{GetModuleHandleA, GetProcAddress, LoadLibraryA};
use windows::Win32::System::Memory::{VirtualProtect, PAGE_EXECUTE_READWRITE, PAGE_PROTECTION_FLAGS};
use windows::Win32::System::Threading::{CreateThread, THREAD_CREATION_FLAGS};

const DLL_PROCESS_ATTACH: u32 = 1;

static REAL_VERSION: OnceLock<usize> = OnceLock::new();
static mut ORIGINAL_SET_ACHIEVEMENT: usize = 0;
static mut ORIGINAL_STEAMAPI_INIT: usize = 0;
static mut ORIGINAL_STEAMAPI_INITSAFE: usize = 0;
static mut ORIGINAL_BISSUBSCRIBED: usize = 0;
static mut ORIGINAL_BISSUBSCRIBED_APP: usize = 0;
static mut ORIGINAL_GET_APPID: usize = 0;

fn get_real_version() -> usize {
    *REAL_VERSION.get_or_init(|| {
        let path = b"C:\\Windows\\System32\\version.dll\0";
        let h = unsafe { LoadLibraryA(PCSTR(path.as_ptr())) };
        h.map(|m| m.0 as usize).unwrap_or(0)
    })
}

macro_rules! forward_export {
    ($name:ident, $sym:expr, ($($param:ident: $pty:ty),*) -> $rty:ty) => {
        #[unsafe(no_mangle)]
        pub unsafe extern "system" fn $name($($param: $pty),*) -> $rty {
            let h = get_real_version();
            if h != 0 {
                let func_name = concat!($sym, "\0");
                if let Some(p) = GetProcAddress(HMODULE(h as *mut _), PCSTR(func_name.as_ptr())) {
                    let f: unsafe extern "system" fn($($pty),*) -> $rty = std::mem::transmute(p);
                    return f($($param),*);
                }
            }
            std::mem::zeroed()
        }
    };
}

forward_export!(GetFileVersionInfoA, "GetFileVersionInfoA", (lptstrfilename: *const u8, dwlocalhandle: u32, dwlen: u32, lpdata: *mut c_void) -> BOOL);
forward_export!(GetFileVersionInfoByHandle, "GetFileVersionInfoByHandle", (unknown1: i32, unknown2: *mut c_void, unknown3: *mut c_void, unknown4: *mut c_void) -> BOOL);
forward_export!(GetFileVersionInfoExA, "GetFileVersionInfoExA", (dwflags: u32, lpwstrfilename: *const u8, dwhandle: u32, dwlen: u32, lpdata: *mut c_void) -> BOOL);
forward_export!(GetFileVersionInfoExW, "GetFileVersionInfoExW", (dwflags: u32, lpwstrfilename: *const u16, dwhandle: u32, dwlen: u32, lpdata: *mut c_void) -> BOOL);
forward_export!(GetFileVersionInfoSizeA, "GetFileVersionInfoSizeA", (lptstrfilename: *const u8, lpdwsize: *mut u32) -> u32);
forward_export!(GetFileVersionInfoSizeExA, "GetFileVersionInfoSizeExA", (dwflags: u32, lpwstrfilename: *const u8, lpdwsize: *mut u32) -> u32);
forward_export!(GetFileVersionInfoSizeExW, "GetFileVersionInfoSizeExW", (dwflags: u32, lpwstrfilename: *const u16, lpdwsize: *mut u32) -> u32);
forward_export!(GetFileVersionInfoSizeW, "GetFileVersionInfoSizeW", (lptstrfilename: *const u16, lpdwsize: *mut u32) -> u32);
forward_export!(GetFileVersionInfoW, "GetFileVersionInfoW", (lptstrfilename: *const u16, dwlocalhandle: u32, dwlen: u32, lpdata: *mut c_void) -> BOOL);
forward_export!(VerFindFileA, "VerFindFileA", (uflags: u32, szfilename: *const u8, szwindir: *const u8, szappdir: *const u8, szcurdir: *mut u8, pucurdirle: *mut u32, szdestdir: *mut u8, pudestdirle: *mut u32) -> u32);
forward_export!(VerFindFileW, "VerFindFileW", (uflags: u32, szfilename: *const u16, szwindir: *const u16, szappdir: *const u16, szcurdir: *mut u16, pucurdirle: *mut u32, szdestdir: *mut u16, pudestdirle: *mut u32) -> u32);
forward_export!(VerInstallFileA, "VerInstallFileA", (uflags: u32, szsrcfilename: *const u8, szdestfilename: *const u8, szsrcdir: *const u8, szdestdir: *const u8, szcurdir: *const u8, sztmpfile: *mut u8, putmpfilele: *mut u32) -> u32);
forward_export!(VerInstallFileW, "VerInstallFileW", (uflags: u32, szsrcfilename: *const u16, szdestfilename: *const u16, szsrcdir: *const u16, szdestdir: *const u16, szcurdir: *const u16, sztmpfile: *mut u16, putmpfilele: *mut u32) -> u32);
forward_export!(VerLanguageNameA, "VerLanguageNameA", (wlang: u32, szlang: *mut u8, nsize: u32) -> u32);
forward_export!(VerLanguageNameW, "VerLanguageNameW", (wlang: u32, szlang: *mut u16, nsize: u32) -> u32);
forward_export!(VerQueryValueA, "VerQueryValueA", (pblock: *const c_void, lpsubblock: *const u8, lplpbuffer: *mut *mut c_void, pulen: *mut u32) -> BOOL);
forward_export!(VerQueryValueW, "VerQueryValueW", (pblock: *const c_void, lpsubblock: *const u16, lplpbuffer: *mut *mut c_void, pulen: *mut u32) -> BOOL);

#[unsafe(no_mangle)]
pub extern "system" fn DllMain(_h: HINSTANCE, reason: u32, _r: *mut c_void) -> BOOL {
    if reason == DLL_PROCESS_ATTACH {
        unsafe {
            // CRITICAL: patch synchronously, HERE, while we are still inside
            // the remote CreateRemoteThread → LoadLibraryW call. The launcher
            // does not call ResumeThread on the game's main thread until
            // CreateRemoteThread returns, so every byte we flip here lands
            // before a single game instruction runs. This closes the race
            // where SteamAPI_Init fired before the hook landed.
            //
            // steam_api64.dll lives in the game's exe directory; because this
            // DLL is loaded inside the game process, Windows DLL search order
            // resolves bare "steam_api64.dll" from that directory first.
            // LoadLibraryA from within DllMain is tolerated here because
            // steam_api64.dll's own DllMain is minimal — no cross-thread
            // dependencies that would deadlock on the loader lock.
            let _ = LoadLibraryA(PCSTR(b"steam_api64.dll\0".as_ptr()));
            let _ = LoadLibraryA(PCSTR(b"steam_api.dll\0".as_ptr()));
            patch_steam_api_now();

            // Debug trace for sync-tool mode so we can see what hooked.
            if std::env::var("CLEMTOUT_ACH_SYNC_MODE").map(|v| v == "1").unwrap_or(false) {
                if let Ok(appdata) = std::env::var("APPDATA") {
                    let diag = PathBuf::from(&appdata)
                        .join("clemtoutlauncher").join("achievements").join("hook_trace.log");
                    let _ = std::fs::create_dir_all(diag.parent().unwrap());
                    if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(&diag) {
                        let _ = writeln!(f,
                            "DllMain CLEMTOUT_ACH_SYNC_MODE: SET_ACH={:#x} BIS_APP={:#x} BIS={:#x} GET_APPID={:#x} INIT={:#x}",
                            ORIGINAL_SET_ACHIEVEMENT, ORIGINAL_BISSUBSCRIBED_APP,
                            ORIGINAL_BISSUBSCRIBED, ORIGINAL_GET_APPID, ORIGINAL_STEAMAPI_INIT);
                    }
                }
            }

            // Fallback worker for games that LoadLibrary steam_api64.dll later
            // (lazy-loaded via a plugin DLL, reflection, etc.). Skip it when
            // we're loaded inside steam_ach_sync.exe — the host already did
            // the one-shot LoadLibrary before us, patching is done, and the
            // 30-second poll just wastes a thread + can race with our main
            // thread's RunCallbacks loop.
            let is_sync_tool = std::env::var("CLEMTOUT_ACH_SYNC_MODE")
                .map(|v| v == "1")
                .unwrap_or(false);
            if !is_sync_tool {
                let _ = CreateThread(None, 0, Some(worker_entry), None, THREAD_CREATION_FLAGS(0), None);
            }
        }
    }
    TRUE
}

unsafe fn patch_steam_api_now() {
    let module = if let Ok(m) = GetModuleHandleA(PCSTR(b"steam_api64.dll\0".as_ptr())) {
        if !m.is_invalid() { Some(m) } else { None }
    } else if let Ok(m) = GetModuleHandleA(PCSTR(b"steam_api.dll\0".as_ptr())) {
        if !m.is_invalid() { Some(m) } else { None }
    } else {
        None
    };

    if let Some(m) = module {
        apply_all_patches(m);
    }
}

unsafe fn apply_all_patches(m: HMODULE) {
    // Universal Spacewar fiction, launcher-injected, no per-game proxy.
    // The game runs as appid 480 (Spacewar Demo) from top to bottom:
    //   - Steam.exe sees 480 via SteamAppId / steam_appid.txt → ownership OK
    //   - Game's SteamAPI_Init → forced true (bypasses real-Steam state)
    //   - Game's GetAppID → returns 480 (game believes it IS Spacewar)
    //   - Game's ownership checks (BIsSubscribed*) → forced true
    //   - RestartAppIfNecessary → no-op (never re-exec through Steam shell)
    //
    // Everyone running the same game via this launcher converges on appid 480
    // lobbies, so Steam P2P / Matchmaking with other Clemtout players works
    // without any per-game crack.
    patch_export(m, b"SteamAPI_RestartAppIfNecessary\0", &[0x31, 0xC0, 0xC3]);
    patch_export(m, b"SteamAPI_RestartApp\0", &[0x31, 0xC0, 0xC3]);
    patch_export(m, b"SteamAPI_IsSteamRunning\0", &[0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3]);

    if let Some(orig) = hook_eat(m, b"SteamAPI_Init\0", hook_steamapi_init as *const () as usize) {
        ORIGINAL_STEAMAPI_INIT = orig;
    }
    if let Some(orig) = hook_eat(m, b"SteamAPI_InitSafe\0", hook_steamapi_initsafe as *const () as usize) {
        ORIGINAL_STEAMAPI_INITSAFE = orig;
    }
    if let Some(orig) = hook_eat(m, b"SteamAPI_ISteamApps_BIsSubscribed\0", hook_bis_subscribed as *const () as usize) {
        ORIGINAL_BISSUBSCRIBED = orig;
    }
    if let Some(orig) = hook_eat(m, b"SteamAPI_ISteamApps_BIsSubscribedApp\0", hook_bis_subscribed_app as *const () as usize) {
        ORIGINAL_BISSUBSCRIBED_APP = orig;
    }
    if let Some(orig) = hook_eat(m, b"SteamAPI_ISteamUtils_GetAppID\0", hook_get_appid as *const () as usize) {
        ORIGINAL_GET_APPID = orig;
    }
    if let Some(orig) = hook_eat(m, b"SteamAPI_ISteamUserStats_SetAchievement\0", hook_set_achievement as *const () as usize) {
        ORIGINAL_SET_ACHIEVEMENT = orig;
    }
}

unsafe extern "system" fn hook_steamapi_init() -> bool {
    if ORIGINAL_STEAMAPI_INIT != 0 {
        let orig: unsafe extern "system" fn() -> bool = std::mem::transmute(ORIGINAL_STEAMAPI_INIT);
        let _ = orig();
    }
    true
}

unsafe extern "system" fn hook_steamapi_initsafe() -> bool {
    if ORIGINAL_STEAMAPI_INITSAFE != 0 {
        let orig: unsafe extern "system" fn() -> bool = std::mem::transmute(ORIGINAL_STEAMAPI_INITSAFE);
        let _ = orig();
    }
    true
}

unsafe extern "system" fn hook_bis_subscribed(_apps: usize) -> bool {
    true
}

unsafe extern "system" fn hook_bis_subscribed_app(_apps: usize, _appid: u32) -> bool {
    true
}

/// Return the game's REAL appid so its internal logic (achievement gating,
/// DLC checks, stats batching) sees the expected value. The Spacewar fiction
/// stays at the Steam IPC layer only — steam_appid.txt / SteamAppId env = 480
/// ensures matchmaking / P2P converges on 480 lobbies for every player,
/// while the game process itself believes it's running under REAL_APPID.
///
/// Why this matters: Schedule I-style games gate SetAchievement on
/// `GetAppID() == EXPECTED_APPID`. Returning 480 made them skip every
/// unlock. Returning REAL_APPID lets the flat-API path through, our EAT
/// hook on SetAchievement catches the call, and steam_ach_sync.exe pushes
/// the unlock under the real appid via its own SteamAPI_Init.
unsafe extern "system" fn hook_get_appid(_utils: usize) -> u32 {
    // The launcher stuffs this into the game's env before we spawn.
    static CACHED: OnceLock<u32> = OnceLock::new();
    *CACHED.get_or_init(|| {
        std::env::var("CLEMTOUT_REAL_APPID")
            .ok()
            .and_then(|s| s.parse::<u32>().ok())
            .unwrap_or(480)
    })
}

unsafe extern "system" fn worker_entry(_param: *mut c_void) -> u32 {
    // Fallback long-poll: if the primary synchronous patch in DllMain did
    // not find steam_api64.dll (game lazy-loads it through a plugin wrapper,
    // or bundles a renamed copy), keep watching for 30s and patch as soon
    // as it appears.
    let mut patched = false;
    for _ in 0..600 {
        if !patched {
            let module = if let Ok(m) = GetModuleHandleA(PCSTR(b"steam_api64.dll\0".as_ptr())) {
                if !m.is_invalid() { Some(m) } else { None }
            } else if let Ok(m) = GetModuleHandleA(PCSTR(b"steam_api.dll\0".as_ptr())) {
                if !m.is_invalid() { Some(m) } else { None }
            } else {
                None
            };
            if let Some(m) = module {
                apply_all_patches(m);
                patched = true;
            }
        }
        thread::sleep(Duration::from_millis(50));
    }
    0
}

unsafe extern "system" fn hook_set_achievement(stats: usize, pch_name: *const u8) -> bool {
    // When we're RUNNING INSIDE steam_ach_sync.exe (CLEMTOUT_ACH_SYNC_MODE=1),
    // the only reason SetAchievement gets called is because the launcher's
    // "unlock" UI already decided to unlock this ach. Skip on_achievement_unlocked
    // to avoid: (a) recursive spawning of another steam_ach_sync process, and
    // (b) duplicate writes to events.log / local JSON store.
    let is_sync_tool = std::env::var("CLEMTOUT_ACH_SYNC_MODE")
        .map(|v| v == "1")
        .unwrap_or(false);

    if !is_sync_tool && !pch_name.is_null() {
        let ach_name = CStr::from_ptr(pch_name as *const i8).to_string_lossy().to_string();
        on_achievement_unlocked(&ach_name);
    }

    if ORIGINAL_SET_ACHIEVEMENT != 0 {
        let orig: unsafe extern "system" fn(usize, *const u8) -> bool = std::mem::transmute(ORIGINAL_SET_ACHIEVEMENT);
        orig(stats, pch_name)
    } else {
        true
    }
}

fn on_achievement_unlocked(apiname: &str) {
    let appid = std::env::var("CLEMTOUT_REAL_APPID")
        .or_else(|_| std::env::var("SteamAppId"))
        .unwrap_or_else(|_| "1012880".to_string());

    // 1. Append to events.log
    if let Ok(appdata) = std::env::var("APPDATA") {
        let ach_dir = PathBuf::from(&appdata).join("clemtoutlauncher").join("achievements");
        let _ = std::fs::create_dir_all(&ach_dir);

        let events_path = ach_dir.join("events.log");
        if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(&events_path) {
            let _ = writeln!(f, "{}:UNLOCK:{}", appid, apiname);
        }

        // Also update local JSON store directly
        let store_file = ach_dir.join(format!("{}.json", appid));
        let mut store: serde_json::Value = if store_file.exists() {
            std::fs::read_to_string(&store_file)
                .ok()
                .and_then(|s| serde_json::from_str(&s).ok())
                .unwrap_or_else(|| serde_json::json!({ "appid": appid, "unlocked": [], "manual_locked": [] }))
        } else {
            serde_json::json!({ "appid": appid, "unlocked": [], "manual_locked": [] })
        };

        if let Some(manual_locked) = store.get_mut("manual_locked").and_then(|m| m.as_array_mut()) {
            manual_locked.retain(|v| !v.as_str().map(|s| s.eq_ignore_ascii_case(apiname)).unwrap_or(false));
        }

        let now = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);

        let already = store.get("unlocked")
            .and_then(|u| u.as_array())
            .map(|arr| arr.iter().any(|item| item.get("apiname").and_then(|a| a.as_str()).map(|s| s.eq_ignore_ascii_case(apiname)).unwrap_or(false)))
            .unwrap_or(false);

        if !already {
            if let Some(unlocked_arr) = store.get_mut("unlocked").and_then(|u| u.as_array_mut()) {
                unlocked_arr.push(serde_json::json!({
                    "apiname": apiname,
                    "unlocked_at": now
                }));
            }
        }
        let _ = std::fs::write(&store_file, serde_json::to_string_pretty(&store).unwrap_or_default());
    }

    // 2. Call steam_ach_sync in background to unlock directly on Steam!
    // Portable path resolution — works on the dev box, in an installed
    // launcher, AND on any user's PC. Order: runtime extracted by launcher
    // (CLEMTOUT_RUNTIME_ROOT) → next to the launcher exe (PATH) → cwd. The
    // old hard-coded "C:\\Serveur\\..." path only worked on the dev machine.
    let mut candidates: Vec<PathBuf> = Vec::new();

    if let Ok(root) = std::env::var("CLEMTOUT_RUNTIME_ROOT") {
        candidates.push(PathBuf::from(&root).join("steam_ach_sync.exe"));
        candidates.push(PathBuf::from(&root).join("tools").join("steam_ach_sync.exe"));
    }
    if let Ok(appdata) = std::env::var("APPDATA") {
        candidates.push(PathBuf::from(appdata)
            .join("clemtoutlauncher")
            .join("runtime")
            .join("steam_ach_sync.exe"));
    }
    if let Ok(local) = std::env::var("LOCALAPPDATA") {
        candidates.push(PathBuf::from(local)
            .join("Clemtout")
            .join("runtime")
            .join("steam_ach_sync.exe"));
    }
    candidates.push(PathBuf::from("tools\\steam_ach_sync.exe"));
    candidates.push(PathBuf::from("steam_ach_sync.exe"));

    for p in &candidates {
        if p.exists() {
            use std::os::windows::process::CommandExt;
            const CREATE_NO_WINDOW: u32 = 0x08000000;
            let _ = std::process::Command::new(p)
                .arg(&appid)
                .arg("unlock")
                .arg(apiname)
                .creation_flags(CREATE_NO_WINDOW)
                .spawn();
            return;
        }
    }

    // None found — append a diagnostic line so you can see on any PC why it
    // didn't fire. Opens next to the events.log we already write.
    if let Ok(appdata) = std::env::var("APPDATA") {
        let diag = PathBuf::from(&appdata)
            .join("clemtoutlauncher")
            .join("achievements")
            .join("ach_sync_errors.log");
        if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(&diag) {
            let _ = writeln!(f, "{}:NOT_FOUND:{} (tried {} paths)", appid, apiname, candidates.len());
        }
    }
}

unsafe fn hook_eat(module: HMODULE, target_name: &[u8], detour: usize) -> Option<usize> {
    let base = module.0 as *const u8;
    let e_magic = *(base as *const u16);
    if e_magic != 0x5A4D { // 'MZ'
        return None;
    }

    let e_lfanew = *(base.add(0x3C) as *const i32) as usize;
    let pe_sig = *(base.add(e_lfanew) as *const u32);
    if pe_sig != 0x00004550 { // 'PE\0\0'
        return None;
    }

    let magic_opt = *(base.add(e_lfanew + 24) as *const u16);
    let exp_data_dir_offset = if magic_opt == 0x20B { // PE32+ (64-bit)
        e_lfanew + 24 + 112
    } else { // PE32 (32-bit)
        e_lfanew + 24 + 96
    };

    let exp_va = *(base.add(exp_data_dir_offset) as *const u32) as usize;
    let exp_size = *(base.add(exp_data_dir_offset + 4) as *const u32) as usize;
    if exp_va == 0 || exp_size == 0 {
        return None;
    }

    let exp_dir = base.add(exp_va);
    let num_names = *(exp_dir.add(24) as *const u32) as usize;
    let a_funcs_rva = *(exp_dir.add(28) as *const u32) as usize;
    let a_names_rva = *(exp_dir.add(32) as *const u32) as usize;
    let a_ord_rva = *(exp_dir.add(36) as *const u32) as usize;

    let functions = base.add(a_funcs_rva) as *mut u32;
    let names = base.add(a_names_rva) as *const u32;
    let ordinals = base.add(a_ord_rva) as *const u16;

    for i in 0..num_names {
        let name_rva = *names.add(i) as usize;
        let c_str = CStr::from_ptr(base.add(name_rva) as *const i8);
        if c_str.to_bytes_with_nul() == target_name {
            let ordinal = *ordinals.add(i) as usize;
            let original_rva = *functions.add(ordinal) as usize;
            let original_func = base.add(original_rva) as usize;

            let detour_rva = (detour - base as usize) as u32;
            let target_addr = functions.add(ordinal) as *mut c_void;

            let mut old = PAGE_PROTECTION_FLAGS(0);
            if VirtualProtect(target_addr, 4, PAGE_EXECUTE_READWRITE, &mut old).is_ok() {
                *functions.add(ordinal) = detour_rva;
                let mut _restore = PAGE_PROTECTION_FLAGS(0);
                let _ = VirtualProtect(target_addr, 4, old, &mut _restore);
                return Some(original_func);
            }
        }
    }
    None
}

unsafe fn patch_export(module: HMODULE, name: &[u8], bytes: &[u8]) {
    let Some(func) = GetProcAddress(module, PCSTR(name.as_ptr())) else {
        return;
    };
    let p = func as *mut u8;
    let mut old = PAGE_PROTECTION_FLAGS(0);
    if VirtualProtect(p as *const c_void, bytes.len(), PAGE_EXECUTE_READWRITE, &mut old).is_err() {
        return;
    }
    std::ptr::copy_nonoverlapping(bytes.as_ptr(), p, bytes.len());
    let mut _restore = PAGE_PROTECTION_FLAGS(0);
    let _ = VirtualProtect(p as *const c_void, bytes.len(), old, &mut _restore);
}
