// Universal game test harness. Lets the launcher boot every game in sequence,
// wait a configurable window, collect crash evidence, then kill the process —
// so the user can see in minutes which games actually work without clicking
// them one by one.
//
// What we look at (per game):
//   - exit code and elapsed time before early exit (reuses the same heuristics
//     as the real launch path via crash_handler)
//   - UnityCrashHandler child spawned
//   - well-known error signatures in Player.log / SteamBridge log / stdout
//     (Error in GC, VersionMismatch, Collecting from unknown thread, etc.)
//
// The harness launches via the standard `loader::launch_game_dynamic` path, so
// the result reflects real launcher behavior: DLL injection, Photon
// orchestration, Spacewar mode — not a synthetic bypass.

use serde::{Deserialize, Serialize};
use std::fs;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum TestVerdict {
    /// Process still running after the window closed. Good sign for most
    /// games — they boot past their main menu within 20s.
    Running,
    /// Process exited cleanly with elapsed < 2s. Looks like a launcher stub
    /// that handed off to another exe.
    HandedOff,
    /// Process exited with a crash code the crash_handler module recognized.
    Crashed,
    /// Process exited cleanly but far too quickly to have reached a menu.
    EarlyExit,
    /// Known failure signature matched in captured logs.
    DiagnosedFail,
    /// Could not even spawn.
    LaunchFailed,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct TestReport {
    pub game_id: String,
    pub game_name: String,
    pub verdict: TestVerdict,
    pub elapsed_secs: f64,
    pub exit_code: Option<i32>,
    pub exit_code_hex: Option<String>,
    pub crash_category: Option<String>,
    pub diagnostic: Option<String>,
    pub matched_signatures: Vec<String>,
    pub unity_crash_handler_seen: bool,
    pub log_tail: Option<String>,
    pub log_source: Option<String>,
}

/// Failure signatures grepped out of Player.log / SteamBridge_log.txt /
/// output_log.txt. Mixed case so we lowercase-match in both directions.
const FAILURE_SIGNATURES: &[&str] = &[
    "fatal error in gc",
    "collecting from unknown thread",
    "threads explicit registering is not previously enabled",
    "versionmismatch",
    "steamapi_init failed",
    "steamapi_init returned false",
    "timed out waiting for game to initialize steam_api64.dll",
    "unhandled exception",
    "unity player.log",
    "unitycrashhandler",
    "stack overflow",
    "access violation",
    "d3d device lost",
    "assertion failed",
    "0xc0000005",
    "0xc0000135",
    "0xc000007b",
    "0xe0000001",
];

fn find_player_log(game_name: &str) -> Option<(PathBuf, String)> {
    let user_profile = std::env::var("USERPROFILE").ok()?;
    let locallow = PathBuf::from(user_profile).join("AppData").join("LocalLow");
    if !locallow.exists() {
        return None;
    }

    let name_lower = game_name.to_lowercase();
    let mut best: Option<(PathBuf, std::time::SystemTime)> = None;

    for entry in walkdir::WalkDir::new(&locallow).max_depth(3).into_iter().filter_map(|e| e.ok()) {
        if entry.file_name().to_string_lossy().to_lowercase() != "player.log" {
            continue;
        }
        let path_str = entry.path().to_string_lossy().to_lowercase();
        // Prefer a Player.log sitting under a folder whose name contains the game name.
        let is_match = name_lower
            .split_whitespace()
            .any(|word| word.len() >= 4 && path_str.contains(word));
        if !is_match {
            continue;
        }
        if let Ok(meta) = entry.metadata() {
            if let Ok(mtime) = meta.modified() {
                if best.as_ref().map_or(true, |(_, t)| mtime > *t) {
                    best = Some((entry.path().to_path_buf(), mtime));
                }
            }
        }
    }

    let (path, _) = best?;
    let content = fs::read_to_string(&path).ok()?;
    Some((path, content))
}

fn tail(content: &str, lines: usize) -> String {
    let all: Vec<&str> = content.lines().collect();
    let start = all.len().saturating_sub(lines);
    all[start..].join("\n")
}

fn match_signatures(text: &str) -> Vec<String> {
    let lower = text.to_lowercase();
    FAILURE_SIGNATURES
        .iter()
        .filter(|sig| lower.contains(*sig))
        .map(|s| s.to_string())
        .collect()
}

fn unity_crash_handler_running() -> bool {
    // tasklist + grep; cheap and portable.
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let out = std::process::Command::new("tasklist")
            .args(["/FI", "IMAGENAME eq UnityCrashHandler64.exe", "/NH"])
            .creation_flags(0x0800_0000)
            .output();
        if let Ok(out) = out {
            let stdout = String::from_utf8_lossy(&out.stdout).to_lowercase();
            return stdout.contains("unitycrashhandler64.exe");
        }
    }
    false
}

fn kill_game_by_exe(exe_path: &str) {
    let name = Path::new(exe_path)
        .file_name()
        .map(|n| n.to_string_lossy().to_string())
        .unwrap_or_default();
    if name.is_empty() {
        return;
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let _ = std::process::Command::new("taskkill")
            .args(["/F", "/IM", &name])
            .creation_flags(0x0800_0000)
            .output();
    }
}

fn is_process_running(exe_path: &str) -> bool {
    let name = Path::new(exe_path)
        .file_name()
        .map(|n| n.to_string_lossy().to_string())
        .unwrap_or_default();
    if name.is_empty() {
        return false;
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        let out = std::process::Command::new("tasklist")
            .args(["/FI", &format!("IMAGENAME eq {}", name), "/NH"])
            .creation_flags(0x0800_0000)
            .output();
        if let Ok(out) = out {
            let stdout = String::from_utf8_lossy(&out.stdout).to_lowercase();
            return stdout.contains(&name.to_lowercase());
        }
    }
    false
}

pub async fn test_one(game_id: &str, timeout_secs: u64) -> Result<TestReport, String> {
    let games = crate::storage::load_games();
    let game = games
        .iter()
        .find(|g| g.id == game_id)
        .ok_or_else(|| "Jeu introuvable".to_string())?
        .clone();

    // Clear any stale crash so we see only what this test produces.
    crate::crash_handler::clear_last_crash();

    let settings = crate::storage::load_settings();
    let mode = settings.default_launch_mode.clone();

    let start = Instant::now();
    let launch_res = crate::loader::launch_game_dynamic(&game.id, &mode);

    if let Err(e) = launch_res {
        return Ok(TestReport {
            game_id: game.id,
            game_name: game.name,
            verdict: TestVerdict::LaunchFailed,
            elapsed_secs: start.elapsed().as_secs_f64(),
            exit_code: None,
            exit_code_hex: None,
            crash_category: None,
            diagnostic: Some(e),
            matched_signatures: Vec::new(),
            unity_crash_handler_seen: false,
            log_tail: None,
            log_source: None,
        });
    }

    // Poll: either the loader-side track thread records a crash, or the game
    // keeps running past the window.
    let deadline = Instant::now() + Duration::from_secs(timeout_secs);
    let mut crash_seen: Option<crate::models::CrashReport> = None;

    while Instant::now() < deadline {
        tokio::time::sleep(Duration::from_millis(500)).await;
        if let Some(c) = crate::crash_handler::get_last_crash() {
            if c.game_id == game.id {
                crash_seen = Some(c);
                break;
            }
        }
        if !is_process_running(&game.path) {
            // Process gone, loader will emit a crash entry if it was premature.
            tokio::time::sleep(Duration::from_millis(600)).await;
            if let Some(c) = crate::crash_handler::get_last_crash() {
                if c.game_id == game.id {
                    crash_seen = Some(c);
                }
            }
            break;
        }
    }

    let elapsed = start.elapsed().as_secs_f64();
    let unity_handler = unity_crash_handler_running();
    let (player_log_path, player_log_content) = find_player_log(&game.name)
        .map(|(p, c)| (Some(p), Some(c)))
        .unwrap_or((None, None));

    let mut sig_hits = Vec::new();
    if let Some(ref content) = player_log_content {
        sig_hits.extend(match_signatures(content));
    }
    if let Some(ref c) = crash_seen {
        if let Some(ref logs) = c.recent_logs {
            sig_hits.extend(match_signatures(logs));
        }
    }
    sig_hits.sort();
    sig_hits.dedup();

    let still_running = is_process_running(&game.path);
    kill_game_by_exe(&game.path);

    let verdict = if let Some(ref c) = crash_seen {
        if c.elapsed_secs < 2.0 && c.exit_code == 0 {
            TestVerdict::HandedOff
        } else if c.elapsed_secs < 5.0 {
            TestVerdict::Crashed
        } else {
            TestVerdict::EarlyExit
        }
    } else if !sig_hits.is_empty() || unity_handler {
        TestVerdict::DiagnosedFail
    } else if still_running {
        TestVerdict::Running
    } else {
        TestVerdict::EarlyExit
    };

    let (log_tail_str, log_source_str) = if let Some(ref c) = crash_seen {
        (c.recent_logs.clone(), c.log_source.clone())
    } else if let Some(content) = player_log_content {
        (
            Some(tail(&content, 25)),
            player_log_path.map(|p| p.file_name().unwrap_or_default().to_string_lossy().to_string()),
        )
    } else {
        (None, None)
    };

    Ok(TestReport {
        game_id: game.id,
        game_name: game.name,
        verdict,
        elapsed_secs: elapsed,
        exit_code: crash_seen.as_ref().map(|c| c.exit_code),
        exit_code_hex: crash_seen.as_ref().map(|c| c.exit_code_hex.clone()),
        crash_category: crash_seen.as_ref().map(|c| c.error_category.clone()),
        diagnostic: crash_seen.as_ref().map(|c| c.error_description.clone()),
        matched_signatures: sig_hits,
        unity_crash_handler_seen: unity_handler,
        log_tail: log_tail_str,
        log_source: log_source_str,
    })
}

pub async fn test_all(timeout_secs: u64) -> Result<Vec<TestReport>, String> {
    let games = crate::storage::load_games();
    let mut results = Vec::new();
    for g in games {
        match test_one(&g.id, timeout_secs).await {
            Ok(r) => results.push(r),
            Err(e) => {
                results.push(TestReport {
                    game_id: g.id,
                    game_name: g.name,
                    verdict: TestVerdict::LaunchFailed,
                    elapsed_secs: 0.0,
                    exit_code: None,
                    exit_code_hex: None,
                    crash_category: None,
                    diagnostic: Some(e),
                    matched_signatures: Vec::new(),
                    unity_crash_handler_seen: false,
                    log_tail: None,
                    log_source: None,
                });
            }
        }
        // Breath between games so Steam/overlay/OST can tear down.
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
    Ok(results)
}
