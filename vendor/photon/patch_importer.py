with open(r'C:\Serveur\clemtout-launcher-v2\src-tauri\src\steam_importer.rs', 'r', encoding='utf-8') as f:
    content = f.read()

# 1. Clean APPID_BLACKLIST
old_blacklist = """const APPID_BLACKLIST: &[&str] = &[
    "228980",  // Steamworks Common Redistributables
    "1070560", // Steam Linux Runtime
    "1391110", // Steam Linux Runtime - Soldier
    "1628350", // Steam Linux Runtime - Sniper
    "250820",  // SteamVR
    "2250500", // Steam Controller Configs
    "4704690", // Steam Controller Configs
    "5053820", // Steam Configs
];"""

new_blacklist = """const APPID_BLACKLIST: &[&str] = &[
    "228980",  // Steamworks Common Redistributables
    "1070560", // Steam Linux Runtime
    "1391110", // Steam Linux Runtime - Soldier
    "1628350", // Steam Linux Runtime - Sniper
    "250820",  // SteamVR
];"""

assert old_blacklist in content, "old_blacklist not found"
content = content.replace(old_blacklist, new_blacklist)

# 2. Re-scan existing games during import_steam_library_games
old_refresh = """    // Refresh playtime and last_played for already installed games from localconfig.vdf
    for g in games.iter_mut() {
        if let Some(ref aid) = g.steam_appid {
            if let Some(&(pt, lp)) = steam_playtimes.get(aid) {
                if pt > g.playtime {
                    g.playtime = pt;
                    updated_existing = true;
                }
                if lp > g.last_played {
                    g.last_played = lp;
                    updated_existing = true;
                }
            }
        }
    }"""

new_refresh = """    // Refresh playtime, last_played, and network runtime for already installed games
    for g in games.iter_mut() {
        if !g.path.is_empty() && Path::new(&g.path).exists() {
            let new_rt = scan_game_network_runtime(&g.path);
            if new_rt.photon != g.requires_photon || g.network_runtime.as_ref().map(|r| &r.runtime) != Some(&new_rt.runtime) {
                g.requires_photon = new_rt.photon;
                g.network_runtime = Some(new_rt);
                updated_existing = true;
            }
        }
        if let Some(ref aid) = g.steam_appid {
            if let Some(&(pt, lp)) = steam_playtimes.get(aid) {
                if pt > g.playtime {
                    g.playtime = pt;
                    updated_existing = true;
                }
                if lp > g.last_played {
                    g.last_played = lp;
                    updated_existing = true;
                }
            }
        }
    }"""

assert old_refresh in content, "old_refresh not found"
content = content.replace(old_refresh, new_refresh)

# 3. URL & Name resolution in generate_steam_game_lua
old_gen = """pub async fn generate_steam_game_lua(appid: &str, custom_lua: Option<String>) -> Result<String, String> {
    let steam_path = detect_steam_install_path();

    if let Some(lua) = custom_lua {
        return save_lua_payload(lua.as_bytes(), appid, &steam_path);
    }"""

new_gen = """fn extract_steam_appid_from_input(raw: &str) -> Option<String> {
    let s = raw.trim();
    if s.chars().all(|c| c.is_ascii_digit()) && !s.is_empty() {
        return Some(s.to_string());
    }
    let lower = s.to_lowercase();
    for marker in &["/app/", "/apps/", "store/"] {
        if let Some(idx) = lower.find(marker) {
            let rest = &s[idx + marker.len()..];
            let digits: String = rest.chars().take_while(|c| c.is_ascii_digit()).collect();
            if !digits.is_empty() {
                return Some(digits);
            }
        }
    }
    None
}

pub async fn generate_steam_game_lua(appid_or_name: &str, custom_lua: Option<String>) -> Result<String, String> {
    let steam_path = detect_steam_install_path();

    let resolved_appid = if let Some(id) = extract_steam_appid_from_input(appid_or_name) {
        id
    } else {
        let results = crate::steam::search_steam_store(appid_or_name.trim()).await?;
        if let Some(first) = results.first() {
            first.appid.to_string()
        } else {
            return Err(format!("Aucun jeu Steam trouvé pour '{}'", appid_or_name));
        }
    };
    let appid = resolved_appid.as_str();

    if let Some(lua) = custom_lua {
        return save_lua_payload(lua.as_bytes(), appid, &steam_path);
    }"""

assert old_gen in content, "old_gen not found"
content = content.replace(old_gen, new_gen)

with open(r'C:\Serveur\clemtout-launcher-v2\src-tauri\src\steam_importer.rs', 'w', encoding='utf-8') as f:
    f.write(content)

print("steam_importer.rs updated successfully!")
