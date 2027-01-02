use sha2::{Digest, Sha256};
use std::fs;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::Command;
use serde::{Deserialize, Serialize};
use crate::steam_importer::detect_steam_install_path;

// SteamDaddy v4.0.8 (Contrary-v2/SteamDaddy-Dll) — fork of OpenSteamTool with
// multi-pattern signature scanner, remote-TOML signature cache, SEH crash fuse
// on CheckAppOwnership, 15s watchdog that falls back to the original steamclient,
// and CloudRedirect baked in (no separate cloud_redirect.dll needed).
//
// SteamDaddy reads `steamdaddy.toml` first and falls back to `opensteamtool.toml`,
// so the existing server-selection logic in steam_importer.rs keeps working
// unchanged.
pub static EMBEDDED_STEAMDADDY_DLL: &[u8] = include_bytes!("../tools/launchertools/SteamDaddy.dll");
pub static EMBEDDED_XINPUT_DLL: &[u8] = include_bytes!("../tools/launchertools/xinput1_4.dll");
pub static EMBEDDED_TOML: &[u8] = include_bytes!("../tools/launchertools/opensteamtool.toml");

// SteamDaddy's embedded CloudRedirect reads %APPDATA%\CloudRedirect\config.json
// just like the standalone cloud_redirect.dll it replaces. sync_achievements is
// OFF in the defaults, so we seed it ON once so achievements flow through for
// lua-added ("unlocked") games. Never overwrites a user-tuned file.
const CLOUDREDIRECT_USER_CONFIG: &str = r#"{
  "provider": "local",
  "sync_achievements": true,
  "sync_playtime": true
}
"#;

fn ensure_cloud_redirect_user_config() {
    let appdata = match std::env::var("APPDATA") {
        Ok(p) => p,
        Err(_) => return,
    };
    let cfg_dir = Path::new(&appdata).join("CloudRedirect");
    let cfg_path = cfg_dir.join("config.json");
    if cfg_path.exists() {
        return;
    }
    if let Err(_) = fs::create_dir_all(&cfg_dir) {
        return;
    }
    let _ = fs::write(&cfg_path, CLOUDREDIRECT_USER_CONFIG);
}

// Steam's anti-tampering (>= 2026-12-16) refuses to boot when a dwmapi.dll
// proxy is present in the root folder. SteamDaddy ships a dwmapi.dll proxy too
// but we stick with xinput1_4.dll which is not touched by the check. We purge
// any dwmapi.dll on sight so an older install or manual copy doesn't kill Steam.

const CREATE_NO_WINDOW: u32 = 0x08000000;

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct DllStatusItem {
    pub name: String,
    pub path: String,
    pub expected_hash: String,
    pub current_hash: Option<String>,
    pub status: String, // "synced", "updated", "failed", "locked", "removed"
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct DllSyncResult {
    pub all_synced: bool,
    pub items: Vec<DllStatusItem>,
    pub message: String,
}

pub fn compute_sha256(bytes: &[u8]) -> String {
    let mut hasher = Sha256::new();
    hasher.update(bytes);
    format!("{:x}", hasher.finalize())
}

pub fn compute_file_sha256(path: &Path) -> Option<String> {
    if !path.exists() {
        return None;
    }
    let bytes = fs::read(path).ok()?;
    Some(compute_sha256(&bytes))
}

fn write_with_retry(target: &Path, bytes: &[u8]) -> Result<(), String> {
    if let Some(parent) = target.parent() {
        let _ = fs::create_dir_all(parent);
    }
    fs::write(target, bytes).map_err(|e| format!("Failed to write {}: {}", target.display(), e))
}

pub fn is_steam_running() -> bool {
    let output = Command::new("tasklist")
        .args(["/FI", "IMAGENAME eq steam.exe", "/NH"])
        .creation_flags(CREATE_NO_WINDOW)
        .output();
    if let Ok(out) = output {
        let stdout = String::from_utf8_lossy(&out.stdout).to_lowercase();
        return stdout.contains("steam.exe");
    }
    false
}

pub fn kill_steam() {
    let _ = Command::new("taskkill")
        .args(["/F", "/IM", "steam.exe"])
        .creation_flags(CREATE_NO_WINDOW)
        .status();
    std::thread::sleep(std::time::Duration::from_millis(600));
}

const DETACHED_PROCESS: u32 = 0x00000008;
const CREATE_NEW_PROCESS_GROUP: u32 = 0x00000200;

pub fn start_steam() -> bool {
    let steam_path = detect_steam_install_path();
    let steam_exe = steam_path.join("steam.exe");
    if !steam_exe.exists() {
        return false;
    }
    Command::new(&steam_exe)
        .current_dir(&steam_path)
        .creation_flags(DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP)
        .spawn()
        .is_ok()
}

pub fn ensure_steam_running() -> bool {
    if is_steam_running() {
        return true;
    }
    start_steam()
}

pub fn verify_and_sync_all_dlls() -> DllSyncResult {
    let steam_path = detect_steam_install_path();
    let mut items = Vec::new();
    let mut all_ok = true;

    let sd_path = steam_path.join("SteamDaddy.dll");
    let sd_expected = compute_sha256(EMBEDDED_STEAMDADDY_DLL);
    let sd_curr = compute_file_sha256(&sd_path);
    let sd_mismatch = sd_curr.as_deref() != Some(&sd_expected);

    let dwm_path = steam_path.join("dwmapi.dll");
    let dwm_stale = dwm_path.exists();

    let xin_path = steam_path.join("xinput1_4.dll");
    let xin_expected = compute_sha256(EMBEDDED_XINPUT_DLL);
    let xin_curr = compute_file_sha256(&xin_path);
    let xin_mismatch = xin_curr.as_deref() != Some(&xin_expected);

    // Legacy OpenSteamTool.dll / cloud_redirect.dll from previous launcher
    // versions — purge on sight so SteamDaddy is the only hook in play.
    let legacy_ost_path = steam_path.join("OpenSteamTool.dll");
    let legacy_ost_stale = legacy_ost_path.exists();
    let legacy_cr_path = steam_path.join("cloud_redirect.dll");
    let legacy_cr_stale = legacy_cr_path.exists();
    let legacy_winmm_path = steam_path.join("winmm.dll");
    let legacy_winmm_stale = legacy_winmm_path.exists();

    let toml_path = steam_path.join("opensteamtool.toml");
    let toml_missing = !toml_path.exists();
    let toml_curr = compute_file_sha256(&toml_path);
    let toml_expected = compute_sha256(EMBEDDED_TOML);
    let toml_mismatch = toml_missing || toml_curr.as_deref() != Some(&toml_expected);

    let needs_steam_update = sd_mismatch
        || dwm_stale
        || xin_mismatch
        || legacy_ost_stale
        || legacy_cr_stale
        || legacy_winmm_stale
        || toml_mismatch;

    let steam_was_running = needs_steam_update && is_steam_running();
    if needs_steam_update {
        if steam_was_running {
            kill_steam();
        }

        // SteamDaddy.dll
        if sd_mismatch {
            match write_with_retry(&sd_path, EMBEDDED_STEAMDADDY_DLL) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: "SteamDaddy.dll".to_string(),
                        path: sd_path.to_string_lossy().to_string(),
                        expected_hash: sd_expected.clone(),
                        current_hash: Some(sd_expected.clone()),
                        status: "updated".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: "SteamDaddy.dll".to_string(),
                        path: sd_path.to_string_lossy().to_string(),
                        expected_hash: sd_expected,
                        current_hash: sd_curr,
                        status: "locked".to_string(),
                    });
                }
            }
        } else {
            items.push(DllStatusItem {
                name: "SteamDaddy.dll".to_string(),
                path: sd_path.to_string_lossy().to_string(),
                expected_hash: sd_expected,
                current_hash: sd_curr,
                status: "synced".to_string(),
            });
        }

        // Purge stale proxies and legacy files
        for (name, path, stale) in [
            ("dwmapi.dll", &dwm_path, dwm_stale),
            ("OpenSteamTool.dll", &legacy_ost_path, legacy_ost_stale),
            ("cloud_redirect.dll", &legacy_cr_path, legacy_cr_stale),
            ("winmm.dll", &legacy_winmm_path, legacy_winmm_stale),
        ] {
            if !stale {
                continue;
            }
            match fs::remove_file(path) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: name.to_string(),
                        path: path.to_string_lossy().to_string(),
                        expected_hash: String::new(),
                        current_hash: None,
                        status: "removed".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: name.to_string(),
                        path: path.to_string_lossy().to_string(),
                        expected_hash: String::new(),
                        current_hash: compute_file_sha256(path),
                        status: "locked".to_string(),
                    });
                }
            }
        }

        // xinput1_4.dll (SteamDaddy proxy)
        if xin_mismatch {
            match write_with_retry(&xin_path, EMBEDDED_XINPUT_DLL) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: "xinput1_4.dll".to_string(),
                        path: xin_path.to_string_lossy().to_string(),
                        expected_hash: xin_expected.clone(),
                        current_hash: Some(xin_expected.clone()),
                        status: "updated".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: "xinput1_4.dll".to_string(),
                        path: xin_path.to_string_lossy().to_string(),
                        expected_hash: xin_expected,
                        current_hash: xin_curr,
                        status: "locked".to_string(),
                    });
                }
            }
        } else {
            items.push(DllStatusItem {
                name: "xinput1_4.dll".to_string(),
                path: xin_path.to_string_lossy().to_string(),
                expected_hash: xin_expected,
                current_hash: xin_curr,
                status: "synced".to_string(),
            });
        }

        if toml_mismatch {
            let _ = write_with_retry(&toml_path, EMBEDDED_TOML);
        }
    } else {
        // Everything synced and no legacy files: do not touch Steam.
        items.push(DllStatusItem {
            name: "SteamDaddy.dll".to_string(),
            path: sd_path.to_string_lossy().to_string(),
            expected_hash: sd_expected,
            current_hash: sd_curr,
            status: "synced".to_string(),
        });
        items.push(DllStatusItem {
            name: "xinput1_4.dll".to_string(),
            path: xin_path.to_string_lossy().to_string(),
            expected_hash: xin_expected,
            current_hash: xin_curr,
            status: "synced".to_string(),
        });
    }

    ensure_cloud_redirect_user_config();

    crate::steam_signature_resolver::ensure_signatures_resolved(&steam_path);

    if steam_was_running && all_ok {
        let _ = start_steam();
    }

    let message = if all_ok {
        "Toutes les DLLs et hooks sont vérifiés et synchronisés avec succès (SHA-256 valide).".to_string()
    } else {
        "Certaines DLLs n'ont pas pu être mises à jour (fichier verrouillé par Steam ou processus actif).".to_string()
    };

    DllSyncResult {
        all_synced: all_ok,
        items,
        message,
    }
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct OpenSteamToolStatus {
    pub installed: bool,
    pub hook_type: String,
    pub dll_hash: Option<String>,
    pub steam_path: String,
    pub fallback_enabled: bool,
}

pub fn get_opensteamtool_hook_status() -> OpenSteamToolStatus {
    let steam_path = detect_steam_install_path();
    let dwm_path = steam_path.join("dwmapi.dll");
    let xin_path = steam_path.join("xinput1_4.dll");
    let sd_path = steam_path.join("SteamDaddy.dll");

    let has_dwm = dwm_path.exists();
    let has_xin = xin_path.exists();
    let has_sd = sd_path.exists();

    let installed = (has_dwm || has_xin) && has_sd;
    let hook_type = match (has_dwm, has_xin) {
        (true, true) => "both",
        (true, false) => "dwmapi",
        (false, true) => "xinput1_4",
        (false, false) => "none",
    }.to_string();

    let dll_hash = compute_file_sha256(&sd_path);

    OpenSteamToolStatus {
        installed,
        hook_type,
        dll_hash,
        steam_path: steam_path.to_string_lossy().to_string(),
        fallback_enabled: true,
    }
}

pub fn uninstall_opensteamtool_hook() -> Result<String, String> {
    let steam_path = detect_steam_install_path();
    let paths: Vec<(&str, std::path::PathBuf)> = vec![
        ("dwmapi.dll", steam_path.join("dwmapi.dll")),
        ("xinput1_4.dll", steam_path.join("xinput1_4.dll")),
        ("winmm.dll", steam_path.join("winmm.dll")),
        ("SteamDaddy.dll", steam_path.join("SteamDaddy.dll")),
        ("OpenSteamTool.dll", steam_path.join("OpenSteamTool.dll")),
        ("cloud_redirect.dll", steam_path.join("cloud_redirect.dll")),
    ];

    if is_steam_running() {
        kill_steam();
    }

    let mut removed = Vec::new();
    for (name, p) in &paths {
        if p.exists() {
            fs::remove_file(p).map_err(|e| format!("Impossible de supprimer {}: {}", name, e))?;
            removed.push(*name);
        }
    }

    if removed.is_empty() {
        Ok("Aucun hook SteamDaddy n'était présent dans le répertoire Steam.".to_string())
    } else {
        Ok(format!("Hook désinstallé avec succès (supprimé : {}). Steam est revenu à l'état vanilla.", removed.join(", ")))
    }
}
