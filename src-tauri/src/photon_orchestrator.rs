// Fused-DLL orchestrator for Photon games. No external helper exes, no files
// dropped in the game dir: we create the game suspended, APC-inject
// ClemtoutHook.dll which carries OnlineFix + Payload + SteamBridge + the
// appid-file redirector, then resume.

use std::path::{Path, PathBuf};
use std::process::Child;
use std::thread;
use std::time::Duration;

use crate::embedded;
use crate::injection;
use crate::mode_detect::{self, LobbyMode};

#[derive(Clone, Debug)]
pub enum BridgeMode {
    None,
    Host,
    Join(String),
}

pub struct Orchestration {
    pub game_process: windows::Win32::Foundation::HANDLE,
    pub game_pid: u32,
    pub helpers: Vec<Child>,
    pub runtime_root: PathBuf,
}

// HANDLE is a *mut c_void. Sending it across threads is a Windows-level
// no-op; we only use it from a single thread after construction.
unsafe impl Send for Orchestration {}

pub fn launch(
    game_exe: &Path,
    extra_args: &str,
    bridge_mode: BridgeMode,
    forced_mode: Option<LobbyMode>,
    steam_appid: Option<&str>,
) -> Result<Orchestration, String> {
    let natives = embedded::extract_all();
    let runtime_root = natives.root.clone();

    let det = {
        let mut d = mode_detect::detect(game_exe);
        if let Some(m) = forced_mode {
            d.mode = m;
        }
        d
    };

    let joining = matches!(bridge_mode, BridgeMode::Join(_));
    let join_hex = match &bridge_mode {
        BridgeMode::Join(id) => id.clone(),
        _ => String::new(),
    };

    let game_dir = game_exe.parent().ok_or("game exe has no parent dir")?;
    // Debug copy of the mode decision — handy for triage, never read by the
    // injected DLL (that reads env vars).
    mode_detect::write_mode_file(&runtime_root, &det, joining, &join_hex);

    eprintln!(
        "[photon] mode={} redirect={} pun={} fusion={}",
        det.mode.name(),
        det.photon_redirect,
        det.has_pun,
        det.has_fusion
    );

    // Mono games use Spacewar (480) so real Steam lobbies + SteamRelay P2P
    // succeed natively (SteamEnv holds 480 at init). Only IL2CPP FULL mode
    // uses the real appid with synthetic lobby emulation.
    let is_il2cpp = game_dir.join("GameAssembly.dll").exists();
    let is_mono = !is_il2cpp && (
        game_dir.join("MonoBleedingEdge").exists()
        || game_dir.join("Mono").exists()
        || walkdir::WalkDir::new(game_dir).max_depth(3).into_iter().flatten().any(|e| {
            let n = e.file_name().to_string_lossy().to_lowercase();
            n == "mono-2.0-bdwgc.dll" || n == "mono.dll"
        })
    );
    let _ = steam_appid;
    let effective_appid = "480".to_string();
    eprintln!("[photon] steam_appid={} (mode={}, mono={}, il2cpp={})", effective_appid, det.mode.name(), is_mono, is_il2cpp);
    // Only written inside the runtime root. The CreateFileA/W hook inside the
    // fused DLL redirects the game's "steam_appid.txt" open to this file, so
    // Steamworks picks up the right AppID without us touching the game dir.
    injection::write_steam_appid(&runtime_root, &effective_appid);

    let helpers: Vec<Child> = Vec::new();
    // Mono games normally go through the OnlineFix in-process PhotonRelay,
    // which hooks PUN v2 (PhotonNetwork). That hook does nothing on classic
    // Photon3 Loadbalancing games (Photon3Unity3D.dll, pre-PUN), so for
    // those we fall back to the socket-level Luxon pipeline — same as
    // IL2CPP MEDIUM — which rewrites DNS for *.exitgames.com to 127.0.0.1.
    let force_luxon_classic = is_mono && det.has_photon_classic && !det.has_fusion;
    let use_luxon = (!is_mono || force_luxon_classic) && !matches!(det.mode, LobbyMode::Light);
    if force_luxon_classic {
        eprintln!("[photon] classic Photon3 detected on Mono -> forcing Luxon pipeline");
    }
    if use_luxon {
        ensure_bridge_steam_api(&runtime_root);
        eprintln!("[photon] Non-Mono mode ({}): embedded LuxonCore + SteamBridge in ClemtoutHook.dll", det.mode.name());
    } else if !matches!(det.mode, LobbyMode::Light) {
        ensure_bridge_steam_api(&runtime_root);
        eprintln!("[photon] Mono mode ({}): OnlineFix in-process PhotonRelay in ClemtoutHook.dll", det.mode.name());
    } else {
        eprintln!("[photon] LIGHT mode");
    }

    let full_args = if joining {
        format!("+connect_lobby {} {}", join_hex, extra_args)
    } else {
        extra_args.to_string()
    };

    // Config propagated to the injected DLL + the full Steam launch context,
    // otherwise Steam Client refuses to vend SteamUser023 and Facepunch dies
    // with VersionMismatch at SteamAPI_Init().
    let runtime_str = runtime_root.to_string_lossy().to_string();
    let photon_backend = if use_luxon { "rendezvous" } else { "relay" };
    let photon_redirect = if use_luxon { "yes" } else { "no" };
    let has_photon_flag = if use_luxon { "0" } else { "1" };
    let env_pairs: Vec<(&str, &str)> = vec![
        ("CLEMTOUT_LOBBY_MODE", det.mode.name()),
        ("CLEMTOUT_PHOTON_BACKEND", photon_backend),
        ("CLEMTOUT_PHOTON_REDIRECT", photon_redirect),
        ("CLEMTOUT_HAS_PHOTON", has_photon_flag),
        ("CLEMTOUT_BRIDGE_ROLE", if joining { "join" } else { "host" }),
        ("CLEMTOUT_JOIN_LOBBY", &join_hex),
        ("CLEMTOUT_APPID", &effective_appid),
        ("CLEMTOUT_RUNTIME_ROOT", &runtime_str),
        // Steam launch context — required for SteamAPI_Init to talk to Steam Client.
        ("SteamAppId",          &effective_appid),
        ("SteamGameId",         &effective_appid),
        ("SteamOverlayGameId",  &effective_appid),
        ("SteamClientLaunch",   "1"),
        ("SteamEnv",            "1"),
        ("SteamNoAppIdCheck",   "1"),
        ("ENABLE_STEAM_OVERLAY", "1"),
    ];

    let sp = injection::create_suspended(game_exe, &full_args, game_dir, &env_pairs)
        .map_err(|e| format!("CreateSuspended game: {}", e))?;
    eprintln!("[photon] game pid {} launched suspended", sp.pid);
    thread::sleep(Duration::from_millis(500));

    // Inject the unified ClemtoutHook.dll. One APC, one DLL, no helpers.
    let is_64 = crate::overlay_inject::is_pe_64bit(game_exe).unwrap_or(true);
    let hook_dll = if is_64 { natives.hook_dll.clone() } else { embedded::hook32_dll_path() };
    let inject_res = if is_64 {
        injection::inject_dll_apc(&sp, &hook_dll)
    } else {
        unsafe { crate::overlay_inject::inject_dll_with_arch(sp.process, &hook_dll, false) }
    };
    if let Err(e) = inject_res {
        injection::terminate(&sp);
        injection::close_handles(sp);
        return Err(format!("Inject {:?}: {}", hook_dll.file_name().unwrap_or_default(), e));
    }
    eprintln!("[photon] {:?} injected", hook_dll.file_name().unwrap_or_default());

    if let Err(e) = injection::resume(&sp) {
        injection::terminate(&sp);
        injection::close_handles(sp);
        return Err(format!("ResumeThread: {}", e));
    }
    eprintln!("[photon] game resumed");

    let game_process = sp.process;
    let game_pid = sp.pid;
    unsafe {
        let _ = windows::Win32::Foundation::CloseHandle(sp.thread);
    }

    Ok(Orchestration {
        game_process,
        game_pid,
        helpers,
        runtime_root,
    })
}

fn ensure_bridge_steam_api(runtime_root: &Path) {
    let target = runtime_root.join("steam_api64.dll");
    if target.exists() && std::fs::metadata(&target).map(|m| m.len() > 10_000).unwrap_or(false) {
        return;
    }
    let steam = crate::steam_importer::detect_steam_install_path();
    let common = steam.join("steamapps").join("common");
    let Ok(entries) = std::fs::read_dir(&common) else { return; };
    for entry in entries.filter_map(|e| e.ok()) {
        let candidate = entry.path().join("steam_api64.dll");
        if candidate.exists() && std::fs::metadata(&candidate).map(|m| m.len() > 100_000).unwrap_or(false) {
            let _ = std::fs::copy(&candidate, &target);
            eprintln!("[photon] copied steam_api64.dll from {:?}", entry.path());
            return;
        }
    }
    eprintln!("[photon] no real steam_api64.dll found in Steam common");
}

pub fn wait_and_cleanup(orch: Orchestration) -> i32 {
    let code = unsafe {
        use windows::Win32::System::Threading::{GetExitCodeProcess, WaitForSingleObject, INFINITE};
        let _ = WaitForSingleObject(orch.game_process, INFINITE);
        let mut c: u32 = 0;
        let _ = GetExitCodeProcess(orch.game_process, &mut c);
        let _ = windows::Win32::Foundation::CloseHandle(orch.game_process);
        c as i32
    };

    for mut h in orch.helpers {
        let _ = h.kill();
    }

    code
}
