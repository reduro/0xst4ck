use sha2::{Digest, Sha256};
use std::fs;
use std::path::Path;

use crate::pe_scanner::{PeImage, ResolvedFunction, resolve_all, resolve_all_steamui};

const PATTERN_669FA08E: &str = include_str!("../tools/launchertools/patterns/pattern_669fa08e.toml");
const IPC_669FA08E: &str = include_str!("../tools/launchertools/patterns/ipc_669fa08e.toml");

// Embedded pattern cache for the current Steam build (as of Dec 2026). Dropped
// into opensteamtool/pattern/{steamclient,steamui} and opensteamtool/ipc/steamclient
// on launch when no cache exists yet for this machine's Steam DLLs. Without this,
// a fresh install hits the steam-monitor mirror (404 for any sha not yet published),
// falls back to a local cache that doesn't exist, and OST gives up on all hooks —
// which is why friends who install the launcher cold see zero lua'd games in
// their library even though the DLLs deploy correctly.
//
// steamclient64.dll sha: 86733271337f4da121be79dbf1112373ffe1dc96484e4f5d8882f4bdafe0a8b1
// steamui.dll       sha: 8f56c8bc2de00ebc5768a3eedc3220a762f80a492d27a485f58e1379fb3c9145
const PATTERN_86733271: &str = include_str!("../tools/launchertools/patterns/pattern_86733271.toml");
const IPC_86733271:     &str = include_str!("../tools/launchertools/patterns/ipc_86733271.toml");
const STEAMUI_8F56C8BC: &str = include_str!("../tools/launchertools/patterns/steamui_8f56c8bc.toml");

const STEAMCLIENT_SEED_SHA: &str = "86733271337f4da121be79dbf1112373ffe1dc96484e4f5d8882f4bdafe0a8b1";
const STEAMUI_SEED_SHA:     &str = "8f56c8bc2de00ebc5768a3eedc3220a762f80a492d27a485f58e1379fb3c9145";

// FNV-1a hash matching OST's PatternLoader (Fnv1aHash in FnvHash.h).
fn fnv1a(s: &str) -> u32 {
    let mut h: u32 = 0x811c9dc5;
    for b in s.bytes() {
        h ^= b as u32;
        h = h.wrapping_mul(0x01000193);
    }
    h
}

/// Build a fresh TOML from scratch given a map of resolved functions. OST's PatternLoader
/// parses [0xHASH] sections with name/rva/sig lines — identical format to the cache files
/// steam-monitor publishes.
fn build_toml(component: &str, dll_sha: &str, resolved: &std::collections::HashMap<&'static str, ResolvedFunction>) -> String {
    let mut out = String::new();
    out.push_str("# Generated locally by clemtout-launcher pe_scanner (string-xref anchors).\n");
    out.push_str(&format!("# Component: {}\n", component));
    out.push_str(&format!("# DLL SHA256: {}\n\n", dll_sha));
    let mut names: Vec<&&'static str> = resolved.keys().collect();
    names.sort();
    for name in names {
        let rf = &resolved[*name];
        let key = fnv1a(name);
        out.push_str(&format!("[0x{:08X}]\n", key));
        out.push_str(&format!("name = \"{}\"\n", name));
        out.push_str(&format!("rva = \"0x{:X}\"\n", rf.rva));
        out.push_str(&format!("sig = \"{}\"\n\n", rf.signature));
    }
    out
}

/// Overlay resolver results onto an existing TOML template, keeping entries we couldn't resolve
/// (so hooks we don't have anchors for still use the template's byte sig for scan fallback).
fn patch_toml_entry(toml: &str, fn_name: &str, resolved: &ResolvedFunction) -> String {
    let target_name = format!("name = \"{}\"", fn_name);
    let mut out = String::with_capacity(toml.len() + 64);
    let lines: Vec<&str> = toml.lines().collect();
    let mut i = 0;
    while i < lines.len() {
        let line = lines[i];
        if line.trim() == target_name {
            out.push_str(line);
            out.push('\n');
            i += 1;
            while i < lines.len() && !lines[i].trim().is_empty() && !lines[i].trim().starts_with('[') {
                let l = lines[i].trim_start();
                if l.starts_with("rva") {
                    out.push_str(&format!("rva = \"0x{:X}\"\n", resolved.rva));
                } else if l.starts_with("sig") {
                    out.push_str(&format!("sig = \"{}\"\n", resolved.signature));
                } else {
                    out.push_str(lines[i]);
                    out.push('\n');
                }
                i += 1;
            }
        } else {
            out.push_str(line);
            out.push('\n');
            i += 1;
        }
    }
    out
}

fn apply_runtime_resolution(dll_bytes: &[u8], toml_in: &str) -> String {
    let Some(pe) = PeImage::parse(dll_bytes) else { return toml_in.to_string(); };
    let resolved = resolve_all(&pe);
    let mut out = toml_in.to_string();
    for (name, rf) in &resolved {
        out = patch_toml_entry(&out, name, rf);
    }
    out
}

fn apply_runtime_resolution_steamui(dll_bytes: &[u8], toml_in: &str) -> String {
    let Some(pe) = PeImage::parse(dll_bytes) else { return toml_in.to_string(); };
    let resolved = resolve_all_steamui(&pe);
    let mut out = toml_in.to_string();
    for (name, rf) in &resolved {
        out = patch_toml_entry(&out, name, rf);
    }
    out
}

/// True when the user opts in to on-startup signature dumping. Off by default so a bad anchor
/// cannot brick Steam — use `steam_dumper.exe` to run the full resolver explicitly.
fn dump_opt_in() -> bool {
    std::env::var("CLEMTOUT_DUMP_SIG").map(|v| v == "1").unwrap_or(false)
}

fn compute_sha256(bytes: &[u8]) -> String {
    let mut hasher = Sha256::new();
    hasher.update(bytes);
    format!("{:x}", hasher.finalize())
}

fn sanitize_toml_hooks(content: &str) -> String {
    let mut result = String::new();
    let mut skipping_recv_pkt = false;
    for line in content.lines() {
        if line.starts_with('[') { skipping_recv_pkt = false; }
        if line.contains("0xABD2B0") { skipping_recv_pkt = true; continue; }
        if !skipping_recv_pkt {
            result.push_str(line);
            result.push('\n');
        }
    }
    result
}

/// Seed OST's pattern cache with the embedded TOMLs for the known-current Steam build.
/// Writes only when the on-disk cache for that sha is missing, so a machine that already
/// has a working pattern file (user's own, from steam-monitor, or from a previous run) is
/// never overwritten. Must run BEFORE ensure_signatures_resolved so the dynamic steamclient
/// overlay patches RVAs on top of the seed.
fn seed_pattern_cache(steam_path: &Path) {
    let drop = |dir: &Path, sha: &str, content: &str| {
        let _ = fs::create_dir_all(dir);
        let path = dir.join(format!("{}.toml", sha));
        if !path.exists() {
            let _ = fs::write(&path, content);
        }
    };

    // steamclient64.dll — drop seed only if the current Steam build matches ours.
    let steamclient_dll = steam_path.join("steamclient64.dll");
    if let Ok(bytes) = fs::read(&steamclient_dll) {
        if compute_sha256(&bytes) == STEAMCLIENT_SEED_SHA {
            drop(&steam_path.join("opensteamtool").join("pattern").join("steamclient"),
                 STEAMCLIENT_SEED_SHA, PATTERN_86733271);
            drop(&steam_path.join("opensteamtool").join("ipc").join("steamclient"),
                 STEAMCLIENT_SEED_SHA, IPC_86733271);
        }
    }

    // steamui.dll — same rule. Without this, OST can't install any steamui hook on a
    // fresh machine, which is the usual reason newly-installed launchers show no
    // lua'd games in the library.
    for candidate in ["steamui.dll", "SteamUI.dll"].iter() {
        let steamui_dll = steam_path.join(candidate);
        if let Ok(bytes) = fs::read(&steamui_dll) {
            if compute_sha256(&bytes) == STEAMUI_SEED_SHA {
                drop(&steam_path.join("opensteamtool").join("pattern").join("steamui"),
                     STEAMUI_SEED_SHA, STEAMUI_8F56C8BC);
            }
            break;
        }
    }
}

/// Resolve every target DLL (steamclient64.dll + steamui.dll) and write OST's pattern cache
/// for the current Steam build. Works offline even if steam-monitor has no entry for this hash.
pub fn ensure_signatures_resolved(steam_path: &Path) {
    // Seed cache first so a cold install has usable patterns before the dynamic resolver runs.
    seed_pattern_cache(steam_path);

    // ---- steamclient64.dll ----
    let steamclient_dll = steam_path.join("steamclient64.dll");
    if steamclient_dll.exists() {
        if let Ok(data) = fs::read(&steamclient_dll) {
            let sha256 = compute_sha256(&data);
            let pattern_dir = steam_path.join("opensteamtool").join("pattern").join("steamclient");
            let _ = fs::create_dir_all(&pattern_dir);
            let toml_path = pattern_dir.join(format!("{}.toml", sha256));

            // Priority 1: verified baseline hash we know still works, with string refresh.
            if sha256 == "669fa08e259277fbf5a1dfe15ce88afe734e89151194304b44d92f418dcc985b" {
                let patched = apply_runtime_resolution(&data, PATTERN_669FA08E);
                let _ = fs::write(&toml_path, patched);
            } else {
                // Priority 2: start from the newest cached TOML (any prior hash), overlay with
                // string-xref RVAs we scan out of the CURRENT binary. This survives Steam updates
                // where only internal offsets change but Steam's debug strings stay constant.
                let base_template = if toml_path.exists() {
                    fs::read_to_string(&toml_path).ok()
                } else {
                    let mut newest_content = None;
                    let mut newest_time = std::time::UNIX_EPOCH;
                    if let Ok(entries) = fs::read_dir(&pattern_dir) {
                        for entry in entries.flatten() {
                            let p = entry.path();
                            if p.extension().map_or(false, |ext| ext == "toml") {
                                if let Ok(meta) = entry.metadata() {
                                    if let Ok(mod_time) = meta.modified() {
                                        if mod_time > newest_time {
                                            newest_time = mod_time;
                                            newest_content = fs::read_to_string(&p).ok();
                                        }
                                    }
                                }
                            }
                        }
                    }
                    newest_content.or_else(|| Some(PATTERN_669FA08E.to_string()))
                };
                if let Some(content) = base_template {
                    let sanitized = sanitize_toml_hooks(&content);
                    let patched = apply_runtime_resolution(&data, &sanitized);
                    let _ = fs::write(&toml_path, patched);
                }
            }

            // IPC TOML for steamclient.
            let ipc_dir = steam_path.join("opensteamtool").join("ipc").join("steamclient");
            let _ = fs::create_dir_all(&ipc_dir);
            let ipc_toml = ipc_dir.join(format!("{}.toml", sha256));
            if sha256 == "669fa08e259277fbf5a1dfe15ce88afe734e89151194304b44d92f418dcc985b" {
                let _ = fs::write(&ipc_toml, IPC_669FA08E);
            } else if !ipc_toml.exists() {
                if let Ok(entries) = fs::read_dir(&ipc_dir) {
                    let mut latest_data = None;
                    let mut latest_time = std::time::UNIX_EPOCH;
                    for e in entries.flatten() {
                        let ep = e.path();
                        if ep.extension().map_or(false, |ext| ext == "toml") {
                            if let Ok(meta) = e.metadata() {
                                if let Ok(t) = meta.modified() {
                                    if t > latest_time {
                                        latest_time = t;
                                        latest_data = fs::read(&ep).ok();
                                    }
                                }
                            }
                        }
                    }
                    if let Some(content) = latest_data {
                        let _ = fs::write(&ipc_toml, content);
                    }
                }
            }
        }
    }

    // ---- steamui.dll ----
    // Only run the full UI resolver on explicit opt-in. A wrong anchor crashes Steam.
    if !dump_opt_in() { return; }
    for candidate in ["steamui.dll", "SteamUI.dll"].iter() {
        let steamui_dll = steam_path.join(candidate);
        if !steamui_dll.exists() { continue; }
        if let Ok(ui_bytes) = fs::read(&steamui_dll) {
            let ui_sha256 = compute_sha256(&ui_bytes);
            let ui_pattern_dir = steam_path.join("opensteamtool").join("pattern").join("steamui");
            let _ = fs::create_dir_all(&ui_pattern_dir);
            let ui_toml = ui_pattern_dir.join(format!("{}.toml", ui_sha256));

            // Start from the newest cached TOML for steamui, overlay string-xref RVAs from
            // the current binary. If none cached (first ever run), generate from scratch.
            let base_template = if ui_toml.exists() {
                fs::read_to_string(&ui_toml).ok()
            } else {
                let mut newest_content = None;
                let mut newest_time = std::time::UNIX_EPOCH;
                if let Ok(entries) = fs::read_dir(&ui_pattern_dir) {
                    for entry in entries.flatten() {
                        let p = entry.path();
                        if p.extension().map_or(false, |ext| ext == "toml") {
                            if let Ok(meta) = entry.metadata() {
                                if let Ok(mod_time) = meta.modified() {
                                    if mod_time > newest_time {
                                        newest_time = mod_time;
                                        newest_content = fs::read_to_string(&p).ok();
                                    }
                                }
                            }
                        }
                    }
                }
                newest_content
            };

            if let Some(content) = base_template {
                let patched = apply_runtime_resolution_steamui(&ui_bytes, &content);
                let _ = fs::write(&ui_toml, patched);
            } else if let Some(pe) = PeImage::parse(&ui_bytes) {
                let resolved = resolve_all_steamui(&pe);
                let toml = build_toml("steamui", &ui_sha256, &resolved);
                let _ = fs::write(&ui_toml, toml);
            }
            break;
        }
    }
}
