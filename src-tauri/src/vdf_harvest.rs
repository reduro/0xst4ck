// Crowdsource bridge: reads the user's local Steam install, extracts depot
// decryption keys from `config.vdf`, cross-references the parent appid via
// `appmanifest_*.acf` files, and POSTs the diff to the clemtout-db backend.

use crate::steam_importer::detect_steam_install_path;
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

// Steamworks runtimes / VR / Linux runtime — nothing useful here.
const APPID_BLACKLIST: &[&str] =
    &["228980", "1070560", "1391110", "1628350", "250820"];

// ---------- Minimal VDF text parser ----------

#[derive(Debug, Clone)]
pub enum VdfNode {
    Str(String),
    Block(HashMap<String, VdfNode>),
}

impl VdfNode {
    pub fn get_block(&self, key: &str) -> Option<&HashMap<String, VdfNode>> {
        if let VdfNode::Block(m) = self {
            for (k, v) in m {
                if k.eq_ignore_ascii_case(key) {
                    if let VdfNode::Block(inner) = v {
                        return Some(inner);
                    }
                }
            }
        }
        None
    }
    pub fn get_str(&self, key: &str) -> Option<&str> {
        if let VdfNode::Block(m) = self {
            for (k, v) in m {
                if k.eq_ignore_ascii_case(key) {
                    if let VdfNode::Str(s) = v {
                        return Some(s);
                    }
                }
            }
        }
        None
    }
}

struct VdfParser<'a> {
    src: &'a [u8],
    pos: usize,
}

impl<'a> VdfParser<'a> {
    fn new(src: &'a str) -> Self {
        Self { src: src.as_bytes(), pos: 0 }
    }
    fn skip_ws(&mut self) {
        while self.pos < self.src.len() {
            let c = self.src[self.pos];
            if c == b' ' || c == b'\t' || c == b'\r' || c == b'\n' {
                self.pos += 1;
            } else if c == b'/'
                && self.pos + 1 < self.src.len()
                && self.src[self.pos + 1] == b'/'
            {
                // Line comment
                while self.pos < self.src.len() && self.src[self.pos] != b'\n' {
                    self.pos += 1;
                }
            } else {
                break;
            }
        }
    }
    fn read_quoted(&mut self) -> Option<String> {
        if self.pos >= self.src.len() || self.src[self.pos] != b'"' {
            return None;
        }
        self.pos += 1;
        let mut buf = Vec::new();
        while self.pos < self.src.len() && self.src[self.pos] != b'"' {
            if self.src[self.pos] == b'\\' && self.pos + 1 < self.src.len() {
                buf.push(self.src[self.pos + 1]);
                self.pos += 2;
            } else {
                buf.push(self.src[self.pos]);
                self.pos += 1;
            }
        }
        if self.pos < self.src.len() {
            self.pos += 1;
        }
        Some(String::from_utf8_lossy(&buf).into_owned())
    }
    fn read_block(&mut self) -> Option<HashMap<String, VdfNode>> {
        self.skip_ws();
        if self.pos >= self.src.len() || self.src[self.pos] != b'{' {
            return None;
        }
        self.pos += 1;
        let mut map = HashMap::new();
        loop {
            self.skip_ws();
            if self.pos >= self.src.len() {
                return Some(map);
            }
            if self.src[self.pos] == b'}' {
                self.pos += 1;
                return Some(map);
            }
            let key = self.read_quoted()?;
            self.skip_ws();
            if self.pos >= self.src.len() {
                return Some(map);
            }
            let val = if self.src[self.pos] == b'{' {
                VdfNode::Block(self.read_block()?)
            } else {
                VdfNode::Str(self.read_quoted()?)
            };
            map.insert(key, val);
        }
    }
    fn read_top(&mut self) -> HashMap<String, VdfNode> {
        let mut map = HashMap::new();
        loop {
            self.skip_ws();
            if self.pos >= self.src.len() {
                return map;
            }
            let Some(key) = self.read_quoted() else { return map };
            self.skip_ws();
            if self.pos >= self.src.len() {
                return map;
            }
            let val = if self.src[self.pos] == b'{' {
                let Some(block) = self.read_block() else { return map };
                VdfNode::Block(block)
            } else {
                let Some(s) = self.read_quoted() else { return map };
                VdfNode::Str(s)
            };
            map.insert(key, val);
        }
    }
}

pub fn parse_vdf(src: &str) -> VdfNode {
    VdfNode::Block(VdfParser::new(src).read_top())
}

// ---------- Harvesting ----------

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Contribution {
    pub appid: String,
    pub depot_id: String,
    pub depot_key: String,
    #[serde(default)]
    pub manifest_gid: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct HarvestPreview {
    pub steam_root: String,
    pub depot_keys_in_vdf: usize,
    pub installed_apps: usize,
    pub resolvable: usize,
    pub orphans: usize,
    pub sample_appids: Vec<String>,
}

/// Returns (depot_id → key) from config.vdf.
fn harvest_config_vdf(path: &Path) -> HashMap<String, String> {
    let Ok(text) = fs::read_to_string(path) else {
        return HashMap::new();
    };
    let root = parse_vdf(&text);
    let top = match &root {
        VdfNode::Block(m) => m,
        _ => return HashMap::new(),
    };
    let mut cur: &HashMap<String, VdfNode> = top;
    for label in ["InstallConfigStore", "Software", "Valve", "Steam", "depots"] {
        let mut next = None;
        for (k, v) in cur.iter() {
            if k.eq_ignore_ascii_case(label) {
                if let VdfNode::Block(b) = v {
                    next = Some(b);
                    break;
                }
            }
        }
        match next {
            Some(b) => cur = b,
            None => return HashMap::new(),
        }
    }
    let mut out = HashMap::new();
    for (depot_id, v) in cur.iter() {
        if let VdfNode::Block(block) = v {
            for (k, vv) in block.iter() {
                if k.eq_ignore_ascii_case("DecryptionKey") {
                    if let VdfNode::Str(s) = vv {
                        out.insert(depot_id.clone(), s.to_lowercase());
                    }
                }
            }
        }
    }
    out
}

/// Returns (appid → [(depot_id, manifest_gid)]) from every appmanifest_*.acf.
fn harvest_appmanifests(steamapps: &Path) -> HashMap<String, Vec<(String, String)>> {
    let mut out = HashMap::new();
    let Ok(entries) = fs::read_dir(steamapps) else {
        return out;
    };
    for entry in entries.flatten() {
        let name = entry.file_name();
        let name = name.to_string_lossy();
        if !(name.starts_with("appmanifest_") && name.ends_with(".acf")) {
            continue;
        }
        let Ok(text) = fs::read_to_string(entry.path()) else { continue };
        let root = parse_vdf(&text);
        let state = match &root {
            VdfNode::Block(m) => m.iter()
                .find(|(k, _)| k.eq_ignore_ascii_case("AppState"))
                .and_then(|(_, v)| if let VdfNode::Block(b) = v { Some(b) } else { None }),
            _ => None,
        };
        let Some(state) = state else { continue };
        let appid = state.iter()
            .find(|(k, _)| k.eq_ignore_ascii_case("appid"))
            .and_then(|(_, v)| if let VdfNode::Str(s) = v { Some(s.clone()) } else { None });
        let Some(appid) = appid else { continue };
        let depots = state.iter()
            .find(|(k, _)| k.eq_ignore_ascii_case("InstalledDepots"))
            .and_then(|(_, v)| if let VdfNode::Block(b) = v { Some(b) } else { None });
        let Some(depots) = depots else {
            out.insert(appid, Vec::new());
            continue;
        };
        let mut rows = Vec::new();
        for (did, info) in depots.iter() {
            let mid = if let VdfNode::Block(b) = info {
                b.iter()
                    .find(|(k, _)| k.eq_ignore_ascii_case("manifest"))
                    .and_then(|(_, v)| if let VdfNode::Str(s) = v { Some(s.clone()) } else { None })
                    .unwrap_or_default()
            } else {
                String::new()
            };
            rows.push((did.clone(), mid));
        }
        out.insert(appid, rows);
    }
    out
}

/// Build the contribution payload from the user's local Steam install.
/// Returns (contributions, orphan_count).
pub fn build_contributions(steam_root: Option<&Path>) -> (Vec<Contribution>, usize) {
    let steam_root: PathBuf = steam_root
        .map(|p| p.to_path_buf())
        .unwrap_or_else(detect_steam_install_path);
    let config_vdf = steam_root.join("config").join("config.vdf");
    let steamapps = steam_root.join("steamapps");

    let keys = harvest_config_vdf(&config_vdf);
    let app_depots = harvest_appmanifests(&steamapps);

    let mut depot_to_app: HashMap<String, (String, String)> = HashMap::new();
    for (appid, entries) in &app_depots {
        for (did, mid) in entries {
            depot_to_app
                .entry(did.clone())
                .or_insert_with(|| (appid.clone(), mid.clone()));
        }
    }

    let mut out = Vec::new();
    let mut orphans = 0;
    for (depot_id, key) in &keys {
        let Some((appid, manifest_gid)) = depot_to_app.get(depot_id) else {
            orphans += 1;
            continue;
        };
        if APPID_BLACKLIST.contains(&appid.as_str()) {
            continue;
        }
        if key.len() != 64 || key.chars().any(|c| !c.is_ascii_hexdigit()) {
            continue;
        }
        out.push(Contribution {
            appid: appid.clone(),
            depot_id: depot_id.clone(),
            depot_key: key.clone(),
            manifest_gid: manifest_gid.clone(),
        });
    }
    (out, orphans)
}

pub fn harvest_preview(steam_root: Option<&Path>) -> HarvestPreview {
    let steam_root_pb: PathBuf = steam_root
        .map(|p| p.to_path_buf())
        .unwrap_or_else(detect_steam_install_path);
    let config_vdf = steam_root_pb.join("config").join("config.vdf");
    let steamapps = steam_root_pb.join("steamapps");

    let keys = harvest_config_vdf(&config_vdf);
    let app_depots = harvest_appmanifests(&steamapps);
    let (contributions, orphans) = build_contributions(Some(&steam_root_pb));

    let mut sample: Vec<String> = contributions.iter().take(6).map(|c| c.appid.clone()).collect();
    sample.sort();
    sample.dedup();

    HarvestPreview {
        steam_root: steam_root_pb.to_string_lossy().to_string(),
        depot_keys_in_vdf: keys.len(),
        installed_apps: app_depots.len(),
        resolvable: contributions.len(),
        orphans,
        sample_appids: sample,
    }
}

// ---------- POST to backend ----------

#[derive(Debug, Serialize)]
struct ContributePayload<'a> {
    client_version: &'a str,
    entries: &'a [Contribution],
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct ContributeReport {
    pub accepted: u32,
    pub updated: u32,
    pub rejected: u32,
    #[serde(default)]
    pub client_version: String,
}

pub async fn send_contributions(
    backend_url: &str,
    entries: &[Contribution],
    client_version: &str,
) -> Result<ContributeReport, String> {
    if entries.is_empty() {
        return Ok(ContributeReport {
            accepted: 0, updated: 0, rejected: 0,
            client_version: client_version.to_string(),
        });
    }
    let url = format!("{}/contribute", backend_url.trim_end_matches('/'));
    let client = reqwest::Client::builder()
        .user_agent(format!("clemtout-launcher/{}", client_version))
        .timeout(std::time::Duration::from_secs(30))
        .build()
        .map_err(|e| e.to_string())?;
    let payload = ContributePayload { client_version, entries };

    // Chunk into batches of 1000 (server limit is 2000).
    let mut total = ContributeReport {
        accepted: 0, updated: 0, rejected: 0,
        client_version: client_version.to_string(),
    };
    for chunk in entries.chunks(1000) {
        let p = ContributePayload { client_version, entries: chunk };
        let resp = client
            .post(&url)
            .json(&p)
            .send()
            .await
            .map_err(|e| format!("POST {}: {}", url, e))?;
        if !resp.status().is_success() {
            return Err(format!("HTTP {}", resp.status()));
        }
        let report: ContributeReport = resp
            .json()
            .await
            .map_err(|e| format!("bad response JSON: {}", e))?;
        total.accepted += report.accepted;
        total.updated += report.updated;
        total.rejected += report.rejected;
    }
    let _ = payload; // Silence unused warning when chunk loop fires.
    Ok(total)
}

// ---------- Background fire-and-forget at startup ----------

pub fn spawn_background_contribution(backend_url: String, client_version: String) {
    std::thread::spawn(move || {
        let (contributions, orphans) = build_contributions(None);
        if contributions.is_empty() {
            return;
        }
        let rt = match tokio::runtime::Runtime::new() {
            Ok(r) => r,
            Err(_) => return,
        };
        let _ = rt.block_on(async {
            match send_contributions(&backend_url, &contributions, &client_version).await {
                Ok(r) => {
                    eprintln!(
                        "[clemtout-db] contributed: accepted={} updated={} rejected={} orphans_skipped={}",
                        r.accepted, r.updated, r.rejected, orphans
                    );
                }
                Err(e) => eprintln!("[clemtout-db] contribution failed: {}", e),
            }
            Ok::<_, String>(())
        });
    });
}
