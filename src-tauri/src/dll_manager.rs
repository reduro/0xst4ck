use sha2::{Digest, Sha256};
use std::fs;
use std::os::windows::process::CommandExt;
use std::path::Path;
use std::process::Command;
use serde::{Deserialize, Serialize};
use crate::steam_importer::detect_steam_install_path;

pub static EMBEDDED_OPENSTEAMTOOL_DLL: &[u8] = include_bytes!("../tools/launchertools/OpenSteamTool.dll");
pub static EMBEDDED_XINPUT_DLL: &[u8] = include_bytes!("../tools/launchertools/xinput1_4.dll");
pub static EMBEDDED_TOML: &[u8] = include_bytes!("../tools/launchertools/opensteamtool.toml");
// CloudRedirect (huanyuejue/CloudRedirect fork, v2.7.0) — third-party DLL that
// OST loads at init when [cloud].enabled = true in opensteamtool.toml. It drives
// stats sync + achievements + cloud saves for lua-added ("unlocked") games.
pub static EMBEDDED_CLOUD_REDIRECT_DLL: &[u8] = include_bytes!("../tools/launchertools/cloud_redirect.dll");

// CloudRedirect's own user config, read from %APPDATA%\CloudRedirect\config.json.
// provider=local keeps everything on disk (no third-party cloud account needed).
// sync_achievements/sync_playtime are the real switches that actually make CR
// capture SetAchievement → StoreUserStats2 flows and serve them back to Steam's
// Player.GetUserStats#1 reads so the overlay/library reflect the unlock.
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
    // Only write the baseline config when none exists; never overwrite a user's
    // own CloudRedirect setup (cloud provider, tokens, custom tweaks).
    if cfg_path.exists() {
        return;
    }
    if let Err(_) = fs::create_dir_all(&cfg_dir) {
        return;
    }
    let _ = fs::write(&cfg_path, CLOUDREDIRECT_USER_CONFIG);
}

// NOTE: dwmapi.dll was previously installed alongside xinput1_4.dll as a
// second hook surface. Starting with the Steam Client build dated 2026-12-16,
// Steam's updated anti-tampering shuts the client down (bootstrap exits with
// a clean "Shutdown" line in logs/bootstrap_log.txt) as soon as a dwmapi.dll
// is present in the Steam root folder — the client never even reaches the
// SteamUI load, so OpenSteamTool is never given a chance to initialise.
//
// xinput1_4.dll is not touched by the new check and OST only needs one hook
// to install all its detours, so we now install xinput1_4.dll only. The
// file still lives in tools/launchertools for history, but it is no longer
// embedded, and we actively purge any dwmapi.dll a previous launcher install
// left behind.

const CREATE_NO_WINDOW: u32 = 0x08000000;

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct DllStatusItem {
    pub name: String,
    pub path: String,
    pub expected_hash: String,
    pub current_hash: Option<String>,
    pub status: String, // "synced", "updated", "failed", "locked"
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

/// Spawn Steam detached from our process so it survives the launcher.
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

/// Make sure Steam is running (no-op if it already is).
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

    // Check OpenSteamTool files in Steam folder
    let ost_path = steam_path.join("OpenSteamTool.dll");
    let ost_expected = compute_sha256(EMBEDDED_OPENSTEAMTOOL_DLL);
    let ost_curr = compute_file_sha256(&ost_path);
    let ost_mismatch = ost_curr.as_deref() != Some(&ost_expected);

    // Steam anti-tampering (>= 2026-12-16) refuses to boot when dwmapi.dll is
    // present in the root folder. Purge it on sight — we only use xinput1_4.dll
    // as the hook surface now.
    let dwm_path = steam_path.join("dwmapi.dll");
    let dwm_stale = dwm_path.exists();

    let xin_path = steam_path.join("xinput1_4.dll");
    let xin_expected = compute_sha256(EMBEDDED_XINPUT_DLL);
    let xin_curr = compute_file_sha256(&xin_path);
    let xin_mismatch = xin_curr.as_deref() != Some(&xin_expected);

    let cr_path = steam_path.join("cloud_redirect.dll");
    let cr_expected = compute_sha256(EMBEDDED_CLOUD_REDIRECT_DLL);
    let cr_curr = compute_file_sha256(&cr_path);
    let cr_mismatch = cr_curr.as_deref() != Some(&cr_expected);

    let toml_path = steam_path.join("opensteamtool.toml");
    let toml_missing = !toml_path.exists();
    // Always re-sync the TOML when the embedded copy changes so a stale
    // enabled=false on disk doesn't keep CloudRedirect disabled after an update.
    let toml_curr = compute_file_sha256(&toml_path);
    let toml_expected = compute_sha256(EMBEDDED_TOML);
    let toml_mismatch = toml_missing || toml_curr.as_deref() != Some(&toml_expected);

    let needs_steam_update = ost_mismatch || dwm_stale || xin_mismatch || cr_mismatch || toml_mismatch;

    // If any Steam DLL is missing or mismatched, close Steam if running and update.
    // Track whether Steam was running so we can bring it back up after the swap.
    let steam_was_running = needs_steam_update && is_steam_running();
    if needs_steam_update {
        if steam_was_running {
            kill_steam();
        }

        // OpenSteamTool.dll
        if ost_mismatch {
            match write_with_retry(&ost_path, EMBEDDED_OPENSTEAMTOOL_DLL) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: "OpenSteamTool.dll".to_string(),
                        path: ost_path.to_string_lossy().to_string(),
                        expected_hash: ost_expected.clone(),
                        current_hash: Some(ost_expected.clone()),
                        status: "updated".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: "OpenSteamTool.dll".to_string(),
                        path: ost_path.to_string_lossy().to_string(),
                        expected_hash: ost_expected,
                        current_hash: ost_curr,
                        status: "locked".to_string(),
                    });
                }
            }
        } else {
            items.push(DllStatusItem {
                name: "OpenSteamTool.dll".to_string(),
                path: ost_path.to_string_lossy().to_string(),
                expected_hash: ost_expected,
                current_hash: ost_curr,
                status: "synced".to_string(),
            });
        }

        // dwmapi.dll: never install, actively purge if present (post-16/12 Steam shuts down on it).
        if dwm_stale {
            match fs::remove_file(&dwm_path) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: "dwmapi.dll".to_string(),
                        path: dwm_path.to_string_lossy().to_string(),
                        expected_hash: String::new(),
                        current_hash: None,
                        status: "removed".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: "dwmapi.dll".to_string(),
                        path: dwm_path.to_string_lossy().to_string(),
                        expected_hash: String::new(),
                        current_hash: compute_file_sha256(&dwm_path),
                        status: "locked".to_string(),
                    });
                }
            }
        }

        // xinput1_4.dll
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

        // cloud_redirect.dll — hosted by OST when [cloud].enabled = true.
        if cr_mismatch {
            match write_with_retry(&cr_path, EMBEDDED_CLOUD_REDIRECT_DLL) {
                Ok(_) => {
                    items.push(DllStatusItem {
                        name: "cloud_redirect.dll".to_string(),
                        path: cr_path.to_string_lossy().to_string(),
                        expected_hash: cr_expected.clone(),
                        current_hash: Some(cr_expected.clone()),
                        status: "updated".to_string(),
                    });
                }
                Err(_) => {
                    all_ok = false;
                    items.push(DllStatusItem {
                        name: "cloud_redirect.dll".to_string(),
                        path: cr_path.to_string_lossy().to_string(),
                        expected_hash: cr_expected,
                        current_hash: cr_curr,
                        status: "locked".to_string(),
                    });
                }
            }
        } else {
            items.push(DllStatusItem {
                name: "cloud_redirect.dll".to_string(),
                path: cr_path.to_string_lossy().to_string(),
                expected_hash: cr_expected,
                current_hash: cr_curr,
                status: "synced".to_string(),
            });
        }

        if toml_mismatch {
            let _ = write_with_retry(&toml_path, EMBEDDED_TOML);
        }
    } else {
        // All files exist and match hashes, no stale dwmapi: DO NOT TOUCH STEAM AT ALL!
        items.push(DllStatusItem {
            name: "OpenSteamTool.dll".to_string(),
            path: ost_path.to_string_lossy().to_string(),
            expected_hash: ost_expected,
            current_hash: ost_curr,
            status: "synced".to_string(),
        });
        items.push(DllStatusItem {
            name: "xinput1_4.dll".to_string(),
            path: xin_path.to_string_lossy().to_string(),
            expected_hash: xin_expected,
            current_hash: xin_curr,
            status: "synced".to_string(),
        });
        items.push(DllStatusItem {
            name: "cloud_redirect.dll".to_string(),
            path: cr_path.to_string_lossy().to_string(),
            expected_hash: cr_expected,
            current_hash: cr_curr,
            status: "synced".to_string(),
        });
    }

    // CloudRedirect's own user config — writes %APPDATA%\CloudRedirect\config.json
    // the first time only (never overwrites a user-tuned file). sync_achievements
    // is OFF by default in CR 2.7.0, and without it OST's `CR_NotifyStatsStored`
    // call becomes a no-op even though the DLL is loaded, so this is the piece
    // that actually makes achievements flow through CloudRedirect.
    ensure_cloud_redirect_user_config();

    // Dynamic pattern & signature resolution for Steam updates
    crate::steam_signature_resolver::ensure_signatures_resolved(&steam_path);

    // If we killed Steam to swap its DLLs, bring it back up now.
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
    let ost_path = steam_path.join("OpenSteamTool.dll");

    let has_dwm = dwm_path.exists();
    let has_xin = xin_path.exists();
    let has_ost = ost_path.exists();

    let installed = (has_dwm || has_xin) && has_ost;
    let hook_type = match (has_dwm, has_xin) {
        (true, true) => "both",
        (true, false) => "dwmapi",
        (false, true) => "xinput1_4",
        (false, false) => "none",
    }.to_string();

    let dll_hash = compute_file_sha256(&ost_path);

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
    let dwm_path = steam_path.join("dwmapi.dll");
    let xin_path = steam_path.join("xinput1_4.dll");
    let ost_path = steam_path.join("OpenSteamTool.dll");
    let cr_path = steam_path.join("cloud_redirect.dll");

    if is_steam_running() {
        kill_steam();
    }

    let mut removed = Vec::new();
    if dwm_path.exists() {
        fs::remove_file(&dwm_path).map_err(|e| format!("Impossible de supprimer dwmapi.dll: {}", e))?;
        removed.push("dwmapi.dll");
    }
    if xin_path.exists() {
        fs::remove_file(&xin_path).map_err(|e| format!("Impossible de supprimer xinput1_4.dll: {}", e))?;
        removed.push("xinput1_4.dll");
    }
    if ost_path.exists() {
        fs::remove_file(&ost_path).map_err(|e| format!("Impossible de supprimer OpenSteamTool.dll: {}", e))?;
        removed.push("OpenSteamTool.dll");
    }
    if cr_path.exists() {
        fs::remove_file(&cr_path).map_err(|e| format!("Impossible de supprimer cloud_redirect.dll: {}", e))?;
        removed.push("cloud_redirect.dll");
    }

    if removed.is_empty() {
        Ok("Aucun hook OpenSteamTool n'était présent dans le répertoire Steam.".to_string())
    } else {
        Ok(format!("Hook désinstallé avec succès (supprimé : {}). Steam est revenu à l'état vanilla.", removed.join(", ")))
    }
}
