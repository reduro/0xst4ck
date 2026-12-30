use sha2::{Digest, Sha256};
use std::env;
use std::fs;
use std::path::{Path, PathBuf};

include!(concat!(env!("CARGO_MANIFEST_DIR"), "/src/embedded_paths.rs"));

// Fused natives built from vendor/. Only one artifact is injected into games
// now: ClemtoutHook.dll carries OnlineFix + Photon payload + SteamBridge +
// appid-file redirector in a single library. Everything else used to be
// separate helpers.
macro_rules! embed_fused {
    ($name:ident, $file:literal) => {
        pub static $name: &[u8] = include_bytes!(concat!(
            env!("OUT_DIR"),
            "/natives/",
            $file
        ));
    };
}

embed_fused!(CLEMTOUT_HOOK_DLL, "ClemtoutHook.dll");
pub static CLEMTOUT_HOOK32_DLL: &[u8] = include_bytes!("../tools/ClemtoutHook32.dll");

// Kept at runtime for Steamworks: the API refuses to init in some builds
// without a real steam_api64.dll next to it.
pub static ORIG_STEAM_API64_DLL: &[u8] = include_bytes!("../../tools/photon/steam_api64.dll");

// OnlineFix is still APC-injected separately for EOS-only games (the fused
// path handles Photon). Same for the appid hook on Steam games.
pub static ORIG_APPID_HOOK_DLL:  &[u8] = include_bytes!("../../tools/appid_hook.dll");

// Achievement sync helper — spawned by the injected appid_hook on each
// SetAchievement call. Embedded so it travels with the installed launcher.
pub static ORIG_STEAM_ACH_SYNC:  &[u8] = include_bytes!("../../tools/steam_ach_sync.exe");

pub fn runtime_dir() -> PathBuf {
    let base = env::var("LOCALAPPDATA")
        .ok()
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("."));
    base.join("Clemtout").join("runtime")
}

fn build_tag() -> String {
    let mut h = Sha256::new();
    h.update(CLEMTOUT_HOOK_DLL);
    h.update(ORIG_STEAM_API64_DLL);
    h.update(CLEMTOUT_HOOK32_DLL);
    h.update(ORIG_APPID_HOOK_DLL);
    h.update(ORIG_STEAM_ACH_SYNC);
    let digest = h.finalize();
    format!("{:x}", digest).chars().take(12).collect()
}

fn versioned_dir() -> PathBuf {
    runtime_dir().join(build_tag())
}

fn write_atomic(target: &Path, bytes: &[u8]) -> std::io::Result<()> {
    if let Some(parent) = target.parent() {
        fs::create_dir_all(parent)?;
    }
    let tmp = target.with_extension("tmp");
    fs::write(&tmp, bytes)?;
    if target.exists() {
        let _ = fs::remove_file(target);
    }
    fs::rename(&tmp, target)
}

fn extract_one(name: &str, bytes: &[u8]) -> PathBuf {
    let dir = versioned_dir();
    let path = dir.join(name);
    if !path.exists() || fs::metadata(&path).map(|m| m.len() as usize).unwrap_or(0) != bytes.len() {
        let _ = write_atomic(&path, bytes);
    }
    path
}

pub struct ExtractedNatives {
    pub hook_dll:    PathBuf,  // the one DLL that gets APC-injected
    pub root:        PathBuf,
}

pub fn extract_all() -> ExtractedNatives {
    let root = versioned_dir();
    let _ = extract_one("steam_api64.dll", ORIG_STEAM_API64_DLL);
    // steam_ach_sync needs to sit in the runtime dir so the injected
    // appid_hook can find it via CLEMTOUT_RUNTIME_ROOT on any PC.
    let _ = extract_one("steam_ach_sync.exe", ORIG_STEAM_ACH_SYNC);
    ExtractedNatives {
        hook_dll: extract_one("ClemtoutHook.dll", CLEMTOUT_HOOK_DLL),
        root,
    }
}

pub fn hook_dll_path() -> PathBuf {
    extract_one("ClemtoutHook.dll", CLEMTOUT_HOOK_DLL)
}

pub fn appid_hook_dll_path() -> PathBuf {
    extract_one("appid_hook.dll", ORIG_APPID_HOOK_DLL)
}

pub fn hook32_dll_path() -> PathBuf {
    extract_one("ClemtoutHook32.dll", CLEMTOUT_HOOK32_DLL)
}
