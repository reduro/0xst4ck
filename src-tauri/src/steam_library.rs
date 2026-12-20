//! Reads the local Steam client cache (no network) to:
//!   - find the official artwork Steam already downloaded for each app
//!     (`appcache/librarycache`), so banners show up instantly;
//!   - list the games of the Steam library that are not installed,
//!     with their names from `appcache/appinfo.vdf`.

use crate::steam_importer::{detect_steam_install_path, get_steam_libraries};
use crate::storage::{get_banners_dir, load_games, save_games};
use serde::Serialize;
use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Serialize)]
pub struct SteamLibraryApp {
    pub appid: String,
    pub name: String,
    /// "game" or "demo"
    pub kind: String,
    /// Filename inside the launcher banners dir, if artwork was found.
    pub banner: Option<String>,
    /// Portrait cover (600x900) filename, if Steam cached one.
    pub capsule: Option<String>,
}

// ---------------------------------------------------------------------------
// Local artwork
// ---------------------------------------------------------------------------

/// Landscape art first (cards are 16:9), portrait last.
const IMAGE_PRIORITY: &[&str] = &[
    "library_header",
    "header",
    "library_hero",
    "library_capsule",
    "library_600x900",
];

fn librarycache_dir(steam: &Path) -> PathBuf {
    steam.join("appcache").join("librarycache")
}

/// Finds the best artwork Steam has cached locally for `appid`.
/// Handles both the current layout (`librarycache/<appid>/[<hash>/]file.jpg`)
/// and the older flat one (`librarycache/<appid>_file.jpg`).
pub fn find_local_steam_image(steam: &Path, appid: &str) -> Option<PathBuf> {
    find_local_steam_asset(steam, appid, IMAGE_PRIORITY, "jpg")
}

/// Same lookup, for any asset kind (e.g. `library_hero` / `logo`).
fn find_local_steam_asset(steam: &Path, appid: &str, priority: &[&str], ext: &str) -> Option<PathBuf> {
    let cache = librarycache_dir(steam);
    let mut candidates: Vec<PathBuf> = Vec::new();

    let app_dir = cache.join(appid);
    if app_dir.is_dir() {
        if let Ok(entries) = fs::read_dir(&app_dir) {
            for e in entries.filter_map(|e| e.ok()) {
                let p = e.path();
                if p.is_dir() {
                    if let Ok(sub) = fs::read_dir(&p) {
                        candidates.extend(sub.filter_map(|s| s.ok()).map(|s| s.path()));
                    }
                } else {
                    candidates.push(p);
                }
            }
        }
    }

    for base in priority {
        // New layout: exact name or localized variant (library_header_french.jpg)
        if let Some(found) = candidates.iter().find(|p| {
            let stem = p.file_stem().map(|s| s.to_string_lossy().to_lowercase()).unwrap_or_default();
            let ext_ok = p.extension().map(|x| x.eq_ignore_ascii_case(ext)).unwrap_or(false);
            ext_ok && (stem == *base || stem.starts_with(&format!("{}_", base)))
                && !stem.contains("blur")
        }) {
            return Some(found.clone());
        }
        // Old flat layout
        let flat = cache.join(format!("{}_{}.{}", appid, base, ext));
        if flat.is_file() {
            return Some(flat);
        }
    }
    None
}

/// Makes sure `<banners>/<appid>_banner.jpg` exists, copying it from the
/// local Steam cache when needed. Returns the banner filename.
pub fn ensure_local_banner(steam: &Path, appid: &str) -> Option<String> {
    let filename = format!("{}_banner.jpg", appid);
    let dest = get_banners_dir().join(&filename);
    if dest.is_file() {
        return Some(filename);
    }
    let src = find_local_steam_image(steam, appid)?;
    fs::copy(&src, &dest).ok()?;
    Some(filename)
}

#[derive(Debug, Clone, Serialize, Default)]
pub struct GameArtwork {
    /// Wide background art (`<appid>_hero.jpg` in the banners dir).
    pub hero: Option<String>,
    /// Transparent title logo (`<appid>_logo.png` in the banners dir).
    pub logo: Option<String>,
}

fn copy_asset(steam: &Path, appid: &str, priority: &[&str], ext: &str, suffix: &str) -> Option<String> {
    let filename = format!("{}_{}.{}", appid, suffix, ext);
    let dest = get_banners_dir().join(&filename);
    if dest.is_file() {
        return Some(filename);
    }
    let src = find_local_steam_asset(steam, appid, priority, ext)?;
    fs::copy(&src, &dest).ok()?;
    Some(filename)
}

/// Portrait library cover (`<appid>_capsule.jpg`).
pub fn ensure_local_capsule(steam: &Path, appid: &str) -> Option<String> {
    copy_asset(steam, appid, &["library_600x900", "library_capsule"], "jpg", "capsule")
}

/// Portrait covers available in the banners dir.
pub fn list_capsules() -> Vec<String> {
    let Ok(entries) = fs::read_dir(get_banners_dir()) else { return Vec::new() };
    entries
        .filter_map(|e| e.ok())
        .map(|e| e.file_name().to_string_lossy().to_string())
        .filter(|n| n.ends_with("_capsule.jpg"))
        .collect()
}

/// Hero background + logo for the game details page, from the local Steam cache.
pub fn get_game_artwork(appid: &str) -> GameArtwork {
    if appid.is_empty() || !appid.chars().all(|c| c.is_ascii_digit()) {
        return GameArtwork::default();
    }
    let steam = detect_steam_install_path();
    GameArtwork {
        hero: copy_asset(&steam, appid, &["library_hero"], "jpg", "hero"),
        logo: copy_asset(&steam, appid, &["logo"], "png", "logo"),
    }
}

/// Fills in missing banners of library games from the local Steam cache.
/// Returns how many games got a new banner.
pub fn backfill_missing_banners() -> Result<usize, String> {
    let steam = detect_steam_install_path();
    let banners = get_banners_dir();
    let mut games = load_games();
    let mut fixed = 0;
    for g in games.iter_mut() {
        let Some(appid) = g.steam_appid.clone() else { continue };
        ensure_local_capsule(&steam, &appid);
        let has_file = g
            .banner
            .as_ref()
            .map(|b| banners.join(b).is_file())
            .unwrap_or(false);
        if has_file {
            continue;
        }
        if let Some(f) = ensure_local_banner(&steam, &appid) {
            g.banner = Some(f);
            fixed += 1;
        }
    }
    if fixed > 0 {
        save_games(&games)?;
    }
    Ok(fixed)
}

// ---------------------------------------------------------------------------
// Uninstalled library games
// ---------------------------------------------------------------------------

/// App ids Steam shows in the library (it caches artwork for each of them).
fn library_appids(steam: &Path) -> HashSet<String> {
    let mut ids = HashSet::new();
    if let Ok(entries) = fs::read_dir(librarycache_dir(steam)) {
        for e in entries.filter_map(|e| e.ok()) {
            let name = e.file_name().to_string_lossy().to_string();
            let id: String = name.chars().take_while(|c| c.is_ascii_digit()).collect();
            if !id.is_empty() {
                ids.insert(id);
            }
        }
    }
    ids
}

/// App ids that have an appmanifest in any library (installed or installing).
fn installed_appids(steam: &Path) -> HashSet<String> {
    let mut ids = HashSet::new();
    for lib in get_steam_libraries(steam) {
        if let Ok(entries) = fs::read_dir(lib.join("steamapps")) {
            for e in entries.filter_map(|e| e.ok()) {
                let name = e.file_name().to_string_lossy().to_string();
                if let Some(rest) = name.strip_prefix("appmanifest_") {
                    if let Some(id) = rest.strip_suffix(".acf") {
                        ids.insert(id.to_string());
                    }
                }
            }
        }
    }
    ids
}

const SKIP_APPIDS: &[&str] = &["228980", "1070560", "1391110", "1628350", "250820"];

pub fn get_uninstalled_library_games() -> Vec<SteamLibraryApp> {
    let steam = detect_steam_install_path();
    let library = library_appids(&steam);
    if library.is_empty() {
        return Vec::new();
    }

    let installed = installed_appids(&steam);
    let in_launcher: HashSet<String> = load_games()
        .into_iter()
        .filter_map(|g| g.steam_appid)
        .collect();

    let wanted: HashSet<u32> = library
        .iter()
        .filter(|id| !installed.contains(*id) && !in_launcher.contains(*id))
        .filter(|id| !SKIP_APPIDS.contains(&id.as_str()))
        .filter_map(|id| id.parse().ok())
        .collect();

    let infos = parse_appinfo(&steam.join("appcache").join("appinfo.vdf"), &wanted);

    let mut apps: Vec<SteamLibraryApp> = infos
        .into_iter()
        .filter_map(|(appid, (name, kind))| {
            let kind = kind.to_lowercase();
            if (kind != "game" && kind != "demo") || name.trim().is_empty() {
                return None;
            }
            let appid = appid.to_string();
            let banner = ensure_local_banner(&steam, &appid);
            let capsule = ensure_local_capsule(&steam, &appid);
            Some(SteamLibraryApp { appid, name, kind, banner, capsule })
        })
        .collect();

    apps.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()));
    apps
}

// ---------------------------------------------------------------------------
// appinfo.vdf (binary) parser — only reads appinfo.common.{name,type}
// ---------------------------------------------------------------------------

const APPINFO_V28: u32 = 0x0756_4428;
const APPINFO_V29: u32 = 0x0756_4429;
/// appid, size, infoState, lastUpdated, picsToken(u64), sha1[20], changeNumber, binarySha1[20]
const APP_HEADER_LEN: usize = 4 + 4 + 4 + 4 + 8 + 20 + 4 + 20;

struct Reader<'a> {
    data: &'a [u8],
    strings: Option<Vec<String>>,
}

enum Kv {
    Map(Vec<(String, Kv)>),
    Str(String),
    Other,
}

impl<'a> Reader<'a> {
    fn u32_at(&self, o: usize) -> Option<u32> {
        Some(u32::from_le_bytes(self.data.get(o..o + 4)?.try_into().ok()?))
    }

    fn cstr_at(&self, o: usize) -> Option<(String, usize)> {
        let rest = self.data.get(o..)?;
        let end = rest.iter().position(|&b| b == 0)?;
        Some((String::from_utf8_lossy(&rest[..end]).to_string(), o + end + 1))
    }

    fn key_at(&self, o: usize) -> Option<(String, usize)> {
        match &self.strings {
            Some(table) => {
                let idx = self.u32_at(o)? as usize;
                Some((table.get(idx)?.clone(), o + 4))
            }
            None => self.cstr_at(o),
        }
    }

    fn map_at(&self, mut o: usize, depth: u32) -> Option<(Kv, usize)> {
        if depth > 64 {
            return None;
        }
        let mut items = Vec::new();
        loop {
            let t = *self.data.get(o)?;
            o += 1;
            if t == 0x08 {
                return Some((Kv::Map(items), o));
            }
            let (key, next) = self.key_at(o)?;
            o = next;
            let value = match t {
                0x00 => {
                    let (m, next) = self.map_at(o, depth + 1)?;
                    o = next;
                    m
                }
                0x01 => {
                    let (s, next) = self.cstr_at(o)?;
                    o = next;
                    Kv::Str(s)
                }
                0x02 | 0x03 | 0x04 | 0x06 => {
                    o += 4;
                    Kv::Other
                }
                0x07 | 0x0A => {
                    o += 8;
                    Kv::Other
                }
                _ => return None,
            };
            items.push((key, value));
        }
    }
}

fn kv_get<'k>(kv: &'k Kv, key: &str) -> Option<&'k Kv> {
    match kv {
        Kv::Map(items) => items
            .iter()
            .find(|(k, _)| k.eq_ignore_ascii_case(key))
            .map(|(_, v)| v),
        _ => None,
    }
}

fn kv_str(kv: &Kv, key: &str) -> Option<String> {
    match kv_get(kv, key)? {
        Kv::Str(s) => Some(s.clone()),
        _ => None,
    }
}

/// Returns appid -> (name, type) for the requested app ids.
fn parse_appinfo(path: &Path, wanted: &HashSet<u32>) -> HashMap<u32, (String, String)> {
    let mut out = HashMap::new();
    if wanted.is_empty() {
        return out;
    }
    let Ok(data) = fs::read(path) else { return out };
    let mut r = Reader { data: &data, strings: None };

    let Some(magic) = r.u32_at(0) else { return out };
    let mut off = 8;
    match magic {
        APPINFO_V29 => {
            let Some(st_off) = data
                .get(8..16)
                .and_then(|b| b.try_into().ok())
                .map(i64::from_le_bytes)
            else {
                return out;
            };
            let st_off = st_off as usize;
            let Some(count) = r.u32_at(st_off) else { return out };
            let mut table = Vec::with_capacity(count as usize);
            let mut o = st_off + 4;
            for _ in 0..count {
                let Some((s, next)) = r.cstr_at(o) else { return out };
                table.push(s);
                o = next;
            }
            r.strings = Some(table);
            off = 16;
        }
        APPINFO_V28 => {}
        _ => return out, // unknown format: show nothing rather than garbage
    }

    while let (Some(appid), Some(size)) = (r.u32_at(off), r.u32_at(off + 4)) {
        if appid == 0 {
            break;
        }
        let next = off + 8 + size as usize;
        if wanted.contains(&appid) {
            if let Some((root, _)) = r.map_at(off + APP_HEADER_LEN, 0) {
                if let Some(common) = kv_get(&root, "appinfo").and_then(|a| kv_get(a, "common")) {
                    let name = kv_str(common, "name").unwrap_or_default();
                    let kind = kv_str(common, "type").unwrap_or_default();
                    out.insert(appid, (name, kind));
                }
            }
            if out.len() == wanted.len() {
                break;
            }
        }
        if next <= off || next > data.len() {
            break;
        }
        off = next;
    }
    out
}
