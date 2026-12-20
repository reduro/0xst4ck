use crate::models::{NetworkEvidence, NetworkRuntime};
use std::fs::File;
use std::io::Read;
use std::path::{Path, PathBuf};
use walkdir::WalkDir;

const CHUNK_SIZE: usize = 256 * 1024; // 512 KB chunk
const MAX_SCAN_BYTES: usize = 4 * 1024 * 1024; // 32 MB max scan per binary/metadata

const PHOTON_FILE_MARKERS: &[&str] = &[
    "photon3unity3d.dll",
    "photonrealtime.dll",
    "photonnetwork.dll",
    "exitgames.client.photon.dll",
    "photonunitynetworking.dll",
    "photonunitynetworking.utilities.dll",
    "photonvoice.dll",
    "photonvoice.api.dll",
    "photonvoice.pun.dll",
    "photonvoice.fusion.dll",
    "photonchat.dll",
    "photonbolt.dll",
    "photoncryptoplugin.dll",
    "opus_egpv.dll",
    "fusion.runtime.dll",
    "fusion.realtime.dll",
    "fusion.sockets.dll",
    "fusion.addressables.dll",
    "fusionsdk.dll",
    "nanosockets.dll",
    "quantum.core.dll",
    "quantum.deterministic.dll",
];

const EOS_FILE_MARKERS: &[&str] = &[
    "eossdk-win64-shipping.dll",
    "eossdk-win32-shipping.dll",
    "eossdk.dll",
    "epiconlineservices.dll",
    "eos-sdk-plugin.dll",
];

const STEAMWORKS_FILE_MARKERS: &[&str] = &[
    "stubdrm64.dll",
    "stubdrm.dll",
    "onlinefix64.dll",
    "onlinefix.dll",
    "spacewar.dll",
    "steam_api64.dll",
    "steam_api.dll",
];

const PHOTON_TEXT_MARKERS: &[&[u8]] = &[
    b"exitgames.client.photon",
    b"photon3unity3d",
    b"photonrealtime",
    b"photonengine",
    b"ns.exitgames.com",
    b"ns.photonengine.io",
    b"photon.realtime",
    b"photon.pun",
    b"photon.voice",
    b"photon.fusion",
    b"fusion.sockets",
    b"fusion.protocol",
    b"networkrunner",
    b"startgameargs",
    b"photonnetwork",
    b"loadbalancingclient",
    b"punvoiceclient",
    b"photonclient",
    b"fusion.runtime",
    b"fusion.realtime",
    b"mimick.fusion",
    b"nanosockets",
];

// Stricter markers for both IL2CPP and Mono binaries — these are actual Photon
// API method names that only end up in the compiled binary if the game CALLS
// them. Package .dll name strings (loadbalancingclient.dll, photonrealtime.dll,
// ...) routinely linger in both IL2CPP string tables and Mono assembly metadata
// even after the Photon package is stripped at build time, so the loose markers
// above false-flag games that merely imported a Photon sample (like Safari-TV)
// or that ship Photon3Unity3D.dll next to the exe but never actually load it
// (like PEAK bundling Photon as a dead dependency).
const PHOTON_STRICT_MARKERS: &[&[u8]] = &[
    b"OpAuthenticate",
    b"OpJoinLobby",
    b"OpJoinRoom",
    b"OpCreateRoom",
    b"OpJoinRandomRoom",
    b"ConnectToRegionMaster",
    b"ConnectUsingSettings",
    b"PhotonServerSettings",
    b"PunRPC",
    b"FusionBootstrap",
    b"NetworkRunner.StartGame",
];

const EOS_TEXT_MARKERS: &[&[u8]] = &[
    b"epiconlineservices",
    b"onlinesubsystemeos",
];

const STEAM_TEXT_MARKERS: &[&[u8]] = &[
    b"onlinesubsystemsteam",
    b"isteammatchmaking",
    b"isteamnetworking",
    b"createlobby",
    b"joinlobby",
    b"sendp2ppacket",
    b"readp2ppacket",
    b"acceptp2psession",
    b"steamp2p",
];

pub fn find_game_root(exe_path: &Path) -> PathBuf {
    let parent = match exe_path.parent() {
        Some(p) => p.to_path_buf(),
        None => return exe_path.to_path_buf(),
    };

    // If game is in a Steam library (steamapps/common/<GameFolder>/...), return <GameFolder>
    let mut check = parent.clone();
    while let Some(up) = check.parent() {
        if up.file_name().map(|n| n.to_string_lossy().to_lowercase()) == Some("common".to_string()) {
            return check;
        }
        check = up.to_path_buf();
    }

    // Fallback: strip standard engine subfolders (win64, binaries, shipping, etc.)
    let mut curr = parent;
    for _ in 0..6 {
        let name = curr.file_name().unwrap_or_default().to_string_lossy().to_lowercase();
        if name == "win64" || name == "x64" || name == "bin" || name == "binaries" || name == "shipping" || name == "release" {
            if let Some(up) = curr.parent() {
                curr = up.to_path_buf();
                continue;
            }
        }
        break;
    }
    curr
}

pub fn scan_game_network_runtime(game_path: &str) -> NetworkRuntime {
    let path = Path::new(game_path);
    if !path.exists() {
        return NetworkRuntime {
            runtime: "none".to_string(),
            photon: false,
            eos: false,
            steamworks: false,
            requirements_summary: "Fichier exécutable introuvable".to_string(),
            evidence: Vec::new(),
            scanned: false,
        };
    }

    let root = find_game_root(path);

    // Separate "shipping artifact present" from "code actually calls the API".
    // A .dll on disk, or a class name in a string table, is only a HINT; we
    // confirm by looking for strict API method names in the real code binary.
    // This prevents false positives like PEAK (bundles Photon3Unity3D.dll next
    // to the exe but never loads it) and Safari-TV (IL2CPP global-metadata.dat
    // keeps Photon class names even after the package is stripped).
    let mut photon_dll_hint = false;
    let mut photon_api_confirmed = false;
    let mut is_eos = false;
    let mut is_steamworks = false;
    let mut evidence = Vec::new();

    // Unity IL2CPP games ship a global-metadata.dat string table that lists
    // EVERY symbol of EVERY imported package, even ones whose code got stripped
    // at compilation. So Safari-TV has 600+ "Photon" strings in metadata
    // despite never calling any Photon API — the only truth lives in
    // GameAssembly.dll. We detect IL2CPP up front and skip global-metadata.dat
    // + Assembly-CSharp*.dll for text scans in that case.
    let has_game_assembly = WalkDir::new(&root)
        .max_depth(4)
        .into_iter()
        .filter_map(|e| e.ok())
        .any(|e| e.file_name().to_string_lossy().to_lowercase() == "gameassembly.dll");

    // Priority buckets for deep inspection.
    //   Mono:   global-metadata.dat + Assembly-CSharp.dll first (Mono IL metadata reflects actual code)
    //   IL2CPP: GameAssembly.dll first (compiled truth; metadata would false-flag on dead package imports)
    let mut high_priority_bins: Vec<PathBuf> = Vec::new();
    let mut low_priority_bins: Vec<PathBuf> = Vec::new();

    for entry in WalkDir::new(&root).max_depth(4).into_iter().filter_map(|e| e.ok()) {
        if !entry.file_type().is_file() {
            continue;
        }

        let file_name = entry.file_name().to_string_lossy().to_lowercase();
        let relative_path = entry
            .path()
            .strip_prefix(&root)
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|_| file_name.clone());

        // File markers: HINT only. We now require API-level confirmation
        // in GameAssembly.dll (IL2CPP) or Assembly-CSharp.dll (Mono) before
        // actually flagging the game as Photon-dependent.
        if PHOTON_FILE_MARKERS.contains(&file_name.as_str())
            || (file_name.starts_with("photon") && file_name.ends_with(".dll"))
            || (file_name.starts_with("fusion.") && file_name.ends_with(".dll"))
        {
            photon_dll_hint = true;
            evidence.push(NetworkEvidence {
                evidence_type: "file_hint".to_string(),
                runtime: "photon".to_string(),
                path: relative_path.clone(),
            });
        }

        if EOS_FILE_MARKERS.contains(&file_name.as_str()) {
            is_eos = true;
            evidence.push(NetworkEvidence {
                evidence_type: "file".to_string(),
                runtime: "eos".to_string(),
                path: relative_path.clone(),
            });
        }

        if STEAMWORKS_FILE_MARKERS.contains(&file_name.as_str()) {
            is_steamworks = true;
            evidence.push(NetworkEvidence {
                evidence_type: "file".to_string(),
                runtime: "steamworks".to_string(),
                path: relative_path.clone(),
            });
        }

        let is_unity_mono_meta = file_name == "global-metadata.dat"
            || file_name == "scriptingassemblies.json"
            || file_name == "assembly-csharp.dll"
            || file_name == "assembly-csharp-firstpass.dll";

        if is_unity_mono_meta {
            // IL2CPP: skip metadata entirely, GameAssembly.dll is authoritative
            // and the metadata string table would false-flag Photon. Mono:
            // Assembly-CSharp.dll is real IL so keep it as high priority.
            if !has_game_assembly {
                high_priority_bins.push(entry.path().to_path_buf());
            }
        } else {
            let is_target_or_shipping_exe = file_name.ends_with(".exe")
                && !file_name.contains("crash")
                && !file_name.contains("redist")
                && !file_name.contains("prereq")
                && !file_name.contains("unity")
                && (file_name.contains("shipping") || relative_path.to_lowercase().contains("binaries"));

            if file_name == "gameassembly.dll" {
                // IL2CPP: promote to high priority so we scan it first.
                high_priority_bins.push(entry.path().to_path_buf());
            } else if is_target_or_shipping_exe {
                low_priority_bins.push(entry.path().to_path_buf());
            }
        }
    }

    if path.is_file() && !low_priority_bins.contains(&path.to_path_buf()) {
        low_priority_bins.push(path.to_path_buf());
    }

    let mut binary_candidates = high_priority_bins;
    binary_candidates.extend(low_priority_bins);

    // Deep text inspection on key binaries/metadata.
    // We ALWAYS run this, even if we already have a Photon DLL hint, because
    // the API-level confirmation is what decides whether we actually inject.
    for bin_path in binary_candidates.into_iter().take(4) {
        if photon_api_confirmed && is_eos {
            break;
        }

        if let Ok(mut f) = File::open(&bin_path) {
            let file_label = bin_path.file_name().unwrap_or_default().to_string_lossy().to_string();
            let mut total_scanned = 0usize;
            let mut buffer = vec![0u8; CHUNK_SIZE];
            let mut overlap = Vec::new();

            // Decide which marker set to use for this file:
            //   - GameAssembly.dll (IL2CPP) → strict API method names
            //   - Assembly-CSharp.dll / Assembly-CSharp-firstpass.dll (Mono) → strict too
            //   - Anything else → loose markers (class names, DLL refs)
            let is_strict_target = file_label.eq_ignore_ascii_case("gameassembly.dll")
                || file_label.eq_ignore_ascii_case("assembly-csharp.dll")
                || file_label.eq_ignore_ascii_case("assembly-csharp-firstpass.dll");

            while total_scanned < MAX_SCAN_BYTES {
                let bytes_read = match f.read(&mut buffer) {
                    Ok(0) => break,
                    Ok(n) => n,
                    Err(_) => break,
                };

                let mut current_window = overlap.clone();
                current_window.extend_from_slice(&buffer[..bytes_read]);
                let slice_lower = current_window.to_ascii_lowercase();

                if !photon_api_confirmed {
                    let found = if is_strict_target {
                        PHOTON_STRICT_MARKERS
                            .iter()
                            .any(|m| current_window.windows(m.len()).any(|w| w == *m))
                    } else {
                        PHOTON_TEXT_MARKERS
                            .iter()
                            .any(|m| slice_lower.windows(m.len()).any(|w| w == *m))
                    };
                    if found {
                        photon_api_confirmed = true;
                        evidence.push(NetworkEvidence {
                            evidence_type: if is_strict_target { "strict_api".to_string() } else { "marker".to_string() },
                            runtime: "photon".to_string(),
                            path: file_label.clone(),
                        });
                    }
                }

                if !is_eos {
                    for marker in EOS_TEXT_MARKERS {
                        if slice_lower.windows(marker.len()).any(|w| w == *marker) {
                            is_eos = true;
                            evidence.push(NetworkEvidence {
                                evidence_type: "marker".to_string(),
                                runtime: "eos".to_string(),
                                path: file_label.clone(),
                            });
                            break;
                        }
                    }
                }

                if !is_steamworks {
                    for marker in STEAM_TEXT_MARKERS {
                        if slice_lower.windows(marker.len()).any(|w| w == *marker) {
                            is_steamworks = true;
                            evidence.push(NetworkEvidence {
                                evidence_type: "marker".to_string(),
                                runtime: "steamworks".to_string(),
                                path: file_label.clone(),
                            });
                            break;
                        }
                    }
                }

                if photon_api_confirmed && is_eos {
                    break;
                }

                total_scanned += bytes_read;
                let overlap_len = 64.min(bytes_read);
                overlap = buffer[bytes_read - overlap_len..bytes_read].to_vec();
            }
        }
    }

    // Decision: a Photon DLL on disk is only treated as "Photon game" if the
    // game's code binary also carries Photon API calls. Dead-weight dll packaging
    // (PEAK, Safari-TV) now falls through to Steamworks instead of being injected.
    let is_photon = photon_api_confirmed;
    if !is_photon && photon_dll_hint {
        evidence.retain(|e| e.runtime != "photon");
    }

    // Photon takes strict precedence over EOS:
    // If a game uses Photon for multiplayer rooms/sync, any EOS components are auxiliary (e.g. account/crossplay)
    // and must NOT trigger EOS OnlineFix injection or photon_eos hybrid modes, which cause crashes.
    if is_photon {
        is_eos = false;
        evidence.retain(|e| e.runtime != "eos");
    }

    let (runtime, requirements_summary) = if is_photon {
        ("photon".to_string(), "Multijoueur Photon (Relais Loader)".to_string())
    } else if is_eos {
        ("eos".to_string(), "Multijoueur Epic (OnlineFix EOS)".to_string())
    } else {
        ("spacewar".to_string(), "Steam Spacewar (AppID 480)".to_string())
    };

    NetworkRuntime {
        runtime,
        photon: is_photon,
        eos: is_eos,
        steamworks: is_steamworks,
        requirements_summary,
        evidence,
        scanned: true,
    }
}
