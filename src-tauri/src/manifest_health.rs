// Active health monitoring for the 5 manifest sources OpenSteamTool can fetch
// from. OST reads a single URL out of opensteamtool.toml and has no fallback of
// its own, so a dead source leaves the user with no downloads until they open
// Settings and switch manually.
//
// This module ranks the sources by latency + reachability and rewrites the toml
// to point OST at whichever one is currently the healthiest. A background task
// (spawned from lib.rs setup) re-probes every 5 minutes.

use serde::{Deserialize, Serialize};
use std::time::{Duration, Instant};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct SourceHealth {
    pub key: String,
    pub label: String,
    pub url_template: String,
    pub reachable: bool,
    pub latency_ms: Option<u64>,
    pub http_status: Option<u16>,
    pub probed_at: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct HealthReport {
    pub sources: Vec<SourceHealth>,
    pub current_server: String,
    pub recommended: Option<String>,
}

/// (key, label, url_template, probe_url)
/// probe_url is a well-known endpoint used ONLY to check reachability. We never
/// write it to the toml; the launcher keeps writing url_template there, which
/// OST expects.
pub const SOURCES: &[(&str, &str, &str, &str)] = &[
    (
        "20770407",
        "20770407",
        "https://20770407.xyz/manifest/{depotId}/{gid}",
        "https://20770407.xyz/",
    ),
    (
        "sdm",
        "SDM",
        "https://steamapi.993499094.xyz/manifest/{depotId}/{gid}",
        "https://steamapi.993499094.xyz/",
    ),
    (
        "manifestdex",
        "manifestdex",
        "https://manifest.manifestdex.com/{gid}",
        "https://manifest.manifestdex.com/",
    ),
    (
        "wudrm",
        "wudrm",
        "http://gmrc.wudrm.com/manifest/{gid}",
        "http://gmrc.wudrm.com/",
    ),
    (
        "steamrun",
        "steamrun",
        "https://manifest.steam.run/api/manifest/{gid}",
        "https://manifest.steam.run/",
    ),
];

fn now_unix_secs() -> u64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

async fn probe_one(client: &reqwest::Client, probe_url: &str) -> (bool, Option<u64>, Option<u16>) {
    let start = Instant::now();
    match client.get(probe_url).send().await {
        Ok(resp) => {
            let latency = start.elapsed().as_millis() as u64;
            let status = resp.status().as_u16();
            // Accept anything < 500: a 403/404 still proves the host is up.
            (resp.status().as_u16() < 500, Some(latency), Some(status))
        }
        Err(_) => (false, None, None),
    }
}

pub async fn probe_all_sources() -> Vec<SourceHealth> {
    let client = match reqwest::Client::builder()
        .timeout(Duration::from_secs(4))
        .danger_accept_invalid_certs(false)
        .build()
    {
        Ok(c) => c,
        Err(_) => return Vec::new(),
    };

    let now = now_unix_secs();
    let mut handles = Vec::new();
    for (key, label, url, probe) in SOURCES {
        let client = client.clone();
        let probe = probe.to_string();
        let key = key.to_string();
        let label = label.to_string();
        let url = url.to_string();
        handles.push(tokio::spawn(async move {
            let (reachable, latency_ms, http_status) = probe_one(&client, &probe).await;
            SourceHealth {
                key,
                label,
                url_template: url,
                reachable,
                latency_ms,
                http_status,
                probed_at: now,
            }
        }));
    }

    let mut results = Vec::new();
    for h in handles {
        if let Ok(r) = h.await {
            results.push(r);
        }
    }
    results
}

/// Pick the reachable source with the lowest latency. None if all are dead.
pub fn pick_best(sources: &[SourceHealth]) -> Option<&SourceHealth> {
    sources
        .iter()
        .filter(|s| s.reachable)
        .min_by_key(|s| s.latency_ms.unwrap_or(u64::MAX))
}

pub async fn build_report() -> HealthReport {
    let sources = probe_all_sources().await;
    let recommended = pick_best(&sources).map(|s| s.key.clone());
    let current_server = crate::steam_importer::get_opensteamtool_config_server();
    HealthReport {
        sources,
        current_server,
        recommended,
    }
}

/// If the current source is unreachable and a healthy alternative exists,
/// rewrite opensteamtool.toml to point at the new source. Returns the key of
/// the source now in use (either unchanged or the new one).
pub async fn auto_switch_if_down() -> Result<AutoSwitchOutcome, String> {
    let report = build_report().await;
    let current = report.current_server.clone();

    let current_health = report.sources.iter().find(|s| s.key == current);
    let current_dead = current_health.map(|s| !s.reachable).unwrap_or(true);

    if !current_dead {
        return Ok(AutoSwitchOutcome {
            changed: false,
            from: current.clone(),
            to: current,
            reason: "current source still reachable".to_string(),
        });
    }

    let Some(best) = pick_best(&report.sources) else {
        return Ok(AutoSwitchOutcome {
            changed: false,
            from: current.clone(),
            to: current,
            reason: "all sources unreachable; keeping current".to_string(),
        });
    };

    if best.key == current {
        return Ok(AutoSwitchOutcome {
            changed: false,
            from: current.clone(),
            to: current,
            reason: "no healthier alternative".to_string(),
        });
    }

    let new_key = best.key.clone();
    crate::steam_importer::set_opensteamtool_config_server(&new_key)
        .map_err(|e| format!("Failed to rewrite opensteamtool.toml: {}", e))?;

    Ok(AutoSwitchOutcome {
        changed: true,
        from: current,
        to: new_key,
        reason: format!(
            "source auto-switched; new latency ~{}ms",
            best.latency_ms.unwrap_or(0)
        ),
    })
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AutoSwitchOutcome {
    pub changed: bool,
    pub from: String,
    pub to: String,
    pub reason: String,
}

/// Background-monitor future. Re-probes every `interval_secs` and auto-switches
/// when the current source dies. Returned as a future so callers that run from
/// outside a tokio runtime (e.g. Tauri's `setup()` closure, which runs before
/// the main runtime is entered) can hand it to `tauri::async_runtime::spawn`
/// instead of `tokio::spawn` — the latter panics with
/// "there is no reactor running" when called from a sync setup context.
pub async fn background_monitor_loop(interval_secs: u64) {
    // Initial wait so we don't collide with the boot sequence.
    tokio::time::sleep(Duration::from_secs(30)).await;
    loop {
        match auto_switch_if_down().await {
            Ok(o) if o.changed => {
                eprintln!(
                    "[manifest_health] auto-switched from {} to {} ({})",
                    o.from, o.to, o.reason
                );
            }
            Ok(_) => {}
            Err(e) => {
                eprintln!("[manifest_health] probe error: {}", e);
            }
        }
        tokio::time::sleep(Duration::from_secs(interval_secs)).await;
    }
}
