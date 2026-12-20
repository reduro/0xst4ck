// Port of vendor/natives/src/mode_detect.cpp. Decides LIGHT / MEDIUM / FULL
// lobby mode by scanning the game dir for Photon + SteamNetworkingSockets
// markers.

use std::fs;
use std::path::Path;
use walkdir::WalkDir;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum LobbyMode {
    Light = 0,
    Medium = 1,
    Full = 2,
}

impl LobbyMode {
    pub fn name(self) -> &'static str {
        match self {
            LobbyMode::Light => "LIGHT",
            LobbyMode::Medium => "MEDIUM",
            LobbyMode::Full => "FULL",
        }
    }
}

#[derive(Debug, Clone)]
pub struct DetectResult {
    pub mode: LobbyMode,
    pub photon_redirect: bool,
    pub has_pun: bool,
    pub has_fusion: bool,
    /// True when the game ships classic Photon3 Loadbalancing SDK
    /// (Photon3Unity3D.dll) — no PUN v2 / Fusion wrapper, which means
    /// OnlineFix's PhotonNetwork hook can't catch it. We need Luxon
    /// socket-level redirect for these.
    pub has_photon_classic: bool,
}

fn read_small(path: &Path, max_bytes: usize) -> Vec<u8> {
    match fs::metadata(path) {
        Ok(m) if m.is_file() => {
            let len = (m.len() as usize).min(max_bytes);
            match fs::File::open(path) {
                Ok(f) => {
                    use std::io::Read;
                    let mut buf = Vec::with_capacity(len);
                    let _ = f.take(len as u64).read_to_end(&mut buf);
                    buf
                }
                Err(_) => Vec::new(),
            }
        }
        _ => Vec::new(),
    }
}

fn contains_any(hay: &[u8], needles: &[&[u8]]) -> bool {
    needles.iter().any(|n| {
        hay.windows(n.len()).any(|w| w == *n)
    })
}

pub fn detect(game_exe: &Path) -> DetectResult {
    let mut r = DetectResult {
        mode: LobbyMode::Light,
        photon_redirect: true,
        has_pun: false,
        has_fusion: false,
        has_photon_classic: false,
    };

    let game_dir = match game_exe.parent() {
        Some(p) => p.to_path_buf(),
        None => return r,
    };

    for entry in WalkDir::new(&game_dir).into_iter().filter_map(|e| e.ok()) {
        if !entry.file_type().is_file() {
            continue;
        }
        let name = entry.file_name().to_string_lossy().to_string();
        let lower = name.to_lowercase();

        if lower == "nanosockets.dll" || lower == "opus_egpv.dll" || lower == "photonbridge.dll" {
            r.has_fusion = lower != "photonbridge.dll";
            r.has_pun = true;
            if r.mode == LobbyMode::Light {
                r.mode = LobbyMode::Medium;
            }
            continue;
        }

        // Any shipped Photon*.dll (Photon3Unity3D, PhotonUnityNetworking,
        // PhotonLoadbalancingApi, etc.) is a strong Photon marker on its own —
        // mode at least MEDIUM. We still scan the content below in case the
        // same game also ships Steam P2P markers that justify FULL.
        if lower.starts_with("photon") && lower.ends_with(".dll") {
            r.has_pun = true;
            if r.mode == LobbyMode::Light {
                r.mode = LobbyMode::Medium;
            }
            // Photon3Unity3D.dll = classic Photon3 Loadbalancing SDK.
            // OnlineFix only hooks the PUN v2 / Fusion wrappers, not the
            // raw ExitGames.Client.Photon.SocketUdp path these games use,
            // so we must fall back to socket-level DNS redirect (Luxon).
            if lower == "photon3unity3d.dll" {
                r.has_photon_classic = true;
            }
        }

        let interesting = matches!(
            name.as_str(),
            "Assembly-CSharp.dll"
                | "Facepunch.Steamworks.Win64.dll"
                | "Steamworks.NET.dll"
                | "PhotonUnityNetworking.dll"
                | "Fusion.Runtime.dll"
                | "ScriptingAssemblies.json"
                | "global-metadata.dat"
        ) || lower.starts_with("photon")
            || lower.starts_with("fusion.");

        if !interesting {
            continue;
        }

        // Assembly-CSharp + global-metadata routinely exceed 4 MB on commercial
        // Unity games — the Photon markers live past the old cap. Give them
        // room; other files stay capped.
        let read_cap = if name == "Assembly-CSharp.dll" || name == "global-metadata.dat" {
            64 * 1024 * 1024
        } else {
            4 * 1024 * 1024
        };
        let blob = read_small(entry.path(), read_cap);
        if contains_any(
            &blob,
            &[
                b"SteamNetworkingSockets",
                b"CreateListenSocketP2P",
                b"ConnectP2P",
            ],
        ) {
            r.mode = LobbyMode::Full;
        } else if contains_any(
            &blob,
            &[b"PhotonNetwork", b"FusionBootstrap", b"PUN", b"LoadBalancingClient"],
        ) {
            if r.mode == LobbyMode::Light {
                r.mode = LobbyMode::Medium;
            }
            r.has_pun = true;
        }
    }

    r
}

pub fn write_mode_file(game_dir: &Path, det: &DetectResult, joining: bool, join_lobby_hex: &str) {
    let text = format!(
        "mode={}\nrole={}\nphoton_redirect={}\nhas_pun={}\nhas_fusion={}\njoin_lobby={}\n",
        det.mode as i32,
        if joining { "JOIN" } else { "HOST" },
        if det.photon_redirect { "yes" } else { "no" },
        if det.has_pun { 1 } else { 0 },
        if det.has_fusion { 1 } else { 0 },
        join_lobby_hex,
    );
    let _ = fs::write(game_dir.join("photon_mode.txt"), text);
}
