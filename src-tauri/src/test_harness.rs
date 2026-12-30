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
use std::time::{Duration, Instant, SystemTime};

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
    /// "ok" = Steam initialized successfully, multiplayer should work.
    /// "failed" = SteamAPI_Init failed — game may run solo but no online.
    /// "unknown" = no Steam signal in the log (non-Steam game or no log).
    pub steam_online: Option<String>,
}

/// STRONG signatures — point at a real crash or unrecoverable fault. A hit
/// here flips the verdict to DiagnosedFail (when the process is gone).
const STRONG_FAILURE_SIGNATURES: &[&str] = &[
    "fatal error in gc",
    "collecting from unknown thread",
    "threads explicit registering is not previously enabled",
    "versionmismatch",
    "unhandled exception",
    "stack overflow",
    "access violation",
    "d3d device lost",
    "assertion failed",
    "========== end of stacktrace ===========",
    "a crash has been intercepted by the crash handler",
    "========== outputting stack trace ==================",
    "syminit: symbol-searchpath",
    "il2cpp_class_get_image",
    "il2cpp_runtime_class_init",
    "mono_array_element_size",
    "0xc0000005",
    "0xc0000135",
    "0xc000007b",
    "0xe0000001",
];

/// Steam online signals in Player.log. We care about three states:
/// Ok     = SteamAPI_Init succeeded AND we didn't later see "failed to
///          initialize" — multiplayer/lobbies/invites should work.
/// Failed = Explicit init failure or "Steam failed to initialize".
/// Unknown= No Steam-related lines at all.
fn classify_steam_online(content: &str) -> &'static str {
    let lower = content.to_lowercase();
    let has_failure = lower.contains("steam failed to initialize")
        || lower.contains("steamapi_init() failed")
        || lower.contains("steamapi_init failed")
        || lower.contains("steamapi_init returned false");
    if has_failure {
        return "failed";
    }
    let has_success = lower.contains("steamworks initialized")
        || lower.contains("steam api initialized")
        || lower.contains("successfully initialized steam")
        || lower.contains("steam_api initialized")
        || lower.contains("[steamworks.net] loaded");
    if has_success {
        return "ok";
    }
    "unknown"
}

/// WEAK signatures — frequently harmless. Many games print SteamAPI_Init
/// failures even when they load fine through the OST hook. Kept for the
/// report only, never raised to a verdict on their own.
const WEAK_FAILURE_SIGNATURES: &[&str] = &[
    "steamapi_init failed",
    "steamapi_init returned false",
    "timed out waiting for game to initialize steam_api64.dll",
];

/// Normalize a game name into comparable tokens: lowercase alnum words of
/// length >= 3. Drops punctuation ("Tom Clancy's" → ["tom","clancys"]).
fn tokenize(name: &str) -> Vec<String> {
    name.to_lowercase()
        .chars()
        .map(|c| if c.is_alphanumeric() { c } else { ' ' })
        .collect::<String>()
        .split_whitespace()
        .filter(|w| w.len() >= 3)
        .map(|s| s.to_string())
        .collect()
}

/// Compare the game's name against a Player.log's enclosing folder (the
/// "<Company>/<Product>" pair just below LocalLow). We score by how many
/// of the game's tokens appear in that folder AND how many of the folder's
/// product-side tokens appear in the game name — a bidirectional check kills
/// sub-string spoofs like "The Forest" catching "SonsOfTheForest".
fn match_score(game_name: &str, log_path: &Path, locallow: &Path) -> i32 {
    let rel = match log_path.strip_prefix(locallow) {
        Ok(r) => r,
        Err(_) => return 0,
    };
    let comps: Vec<String> = rel
        .components()
        .map(|c| c.as_os_str().to_string_lossy().to_string())
        .collect();
    if comps.len() < 3 {
        return 0;
    }
    let product = &comps[comps.len() - 2]; // "<Company>/<Product>/Player.log"

    let game_tokens = tokenize(game_name);
    let product_tokens = tokenize(product);
    if game_tokens.is_empty() || product_tokens.is_empty() {
        return 0;
    }

    let shared: Vec<&String> = game_tokens
        .iter()
        .filter(|g| product_tokens.iter().any(|p| p == *g))
        .collect();
    if shared.is_empty() {
        return 0;
    }

    // Jaccard-ish: reward overlap on BOTH sides. "The Forest" vs
    // "SonsOfTheForest" shares only "forest" against product tokens
    // ["sonsoftheforest"] which does NOT equal "forest" — score 0.
    // "The Forest" vs "The Forest" shares "forest" (3 chars dropped) and
    // each side is small — score is high.
    let coverage_game = shared.len() as f32 / game_tokens.len() as f32;
    let coverage_product = shared.len() as f32 / product_tokens.len() as f32;
    ((coverage_game + coverage_product) * 1000.0) as i32
}

fn find_player_log(
    game_name: &str,
    launch_start: SystemTime,
) -> Option<(PathBuf, String)> {
    let user_profile = std::env::var("USERPROFILE").ok()?;
    let locallow = PathBuf::from(user_profile).join("AppData").join("LocalLow");
    if !locallow.exists() {
        return None;
    }

    // Allow a small clock-skew window before launch_start: Unity may write
    // the first lines a fraction of a second before our Instant::now stamp.
    let min_mtime = launch_start - Duration::from_secs(3);

    let mut best: Option<(PathBuf, i32, SystemTime)> = None;

    for entry in walkdir::WalkDir::new(&locallow)
        .max_depth(3)
        .into_iter()
        .filter_map(|e| e.ok())
    {
        if entry.file_name().to_string_lossy().to_lowercase() != "player.log" {
            continue;
        }
        let path = entry.path();
        let score = match_score(game_name, path, &locallow);
        if score <= 0 {
            continue;
        }
        // Must have been touched during THIS launch — kills carryover from
        // a different game that shares a word in its folder name.
        let mtime = match entry.metadata().ok().and_then(|m| m.modified().ok()) {
            Some(t) => t,
            None => continue,
        };
        if mtime < min_mtime {
            continue;
        }
        let better = match &best {
            None => true,
            Some((_, s, t)) => score > *s || (score == *s && mtime > *t),
        };
        if better {
            best = Some((path.to_path_buf(), score, mtime));
        }
    }

    let (path, _, _) = best?;
    let content = fs::read_to_string(&path).ok()?;
    Some((path, content))
}

fn tail(content: &str, lines: usize) -> String {
    let all: Vec<&str> = content.lines().collect();
    let start = all.len().saturating_sub(lines);
    all[start..].join("\n")
}

struct SigHits {
    strong: Vec<String>,
    weak: Vec<String>,
}

fn match_signatures(text: &str) -> SigHits {
    let lower = text.to_lowercase();
    SigHits {
        strong: STRONG_FAILURE_SIGNATURES
            .iter()
            .filter(|sig| lower.contains(*sig))
            .map(|s| s.to_string())
            .collect(),
        weak: WEAK_FAILURE_SIGNATURES
            .iter()
            .filter(|sig| lower.contains(*sig))
            .map(|s| s.to_string())
            .collect(),
    }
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
    let start_wall = SystemTime::now();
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
            steam_online: None,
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
    let (player_log_path, player_log_content) = find_player_log(&game.name, start_wall)
        .map(|(p, c)| (Some(p), Some(c)))
        .unwrap_or((None, None));

    let mut strong = Vec::new();
    let mut weak = Vec::new();
    if let Some(ref content) = player_log_content {
        let h = match_signatures(content);
        strong.extend(h.strong);
        weak.extend(h.weak);
    }
    if let Some(ref c) = crash_seen {
        if let Some(ref logs) = c.recent_logs {
            let h = match_signatures(logs);
            strong.extend(h.strong);
            weak.extend(h.weak);
        }
    }
    strong.sort();
    strong.dedup();
    weak.sort();
    weak.dedup();
    let mut sig_hits = strong.clone();
    sig_hits.extend(weak.iter().cloned());

    let still_running = is_process_running(&game.path);
    kill_game_by_exe(&game.path);

    // Verdict priority:
    //   1. The loader's crash_handler saw a non-zero exit code for THIS game
    //      → Crashed / HandedOff / EarlyExit based on timing.
    //   2. Process still running at window close → Running. This wins over
    //      stray signatures: a game can print "SteamAPI_Init failed" and
    //      still play just fine through the OST hook.
    //   3. Process gone + a STRONG failure signature observed in the log
    //      that was touched during THIS launch → DiagnosedFail.
    //   4. Otherwise → EarlyExit (closed before we could judge it).
    //
    // unity_crash_handler_seen is intentionally NOT promoted to DiagnosedFail
    // on its own: UnityCrashHandler64 is spawned pre-emptively by many Unity
    // games and lingers across runs — using it as a verdict signal poisons
    // the next game in the batch.
    // STRONG sigs beat still_running: Unity crash handler holds a zombie
    // process alive behind its "A crash has been intercepted" window, so
    // is_process_running returns true while the game is actually dead.
    let verdict = if let Some(ref c) = crash_seen {
        if c.elapsed_secs < 2.0 && c.exit_code == 0 {
            TestVerdict::HandedOff
        } else if c.elapsed_secs < 5.0 {
            TestVerdict::Crashed
        } else {
            TestVerdict::EarlyExit
        }
    } else if !strong.is_empty() {
        TestVerdict::DiagnosedFail
    } else if still_running {
        TestVerdict::Running
    } else {
        TestVerdict::EarlyExit
    };

    let steam_online = player_log_content
        .as_ref()
        .map(|c| classify_steam_online(c).to_string());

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
        steam_online,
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
                    steam_online: None,
                });
            }
        }
        // Breath between games so Steam/overlay/OST can tear down.
        tokio::time::sleep(Duration::from_secs(2)).await;
    }
    Ok(results)
}
