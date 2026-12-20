with open(r'C:\Serveur\clemtout-launcher-v2\src\App.tsx', 'r', encoding='utf-8') as f:
    content = f.read()

# 1. State additions
old_state = """  // Steam Generator Page State
  const [genAppId, setGenAppId] = useState("");
  const [genCustomLua, setGenCustomLua] = useState<string | null>(null);
  const [genFileName, setGenFileName] = useState<string | null>(null);
  const [genGenerating, setGenGenerating] = useState(false);
  const [genOutput, setGenOutput] = useState<string | null>(null);
  const [genError, setGenError] = useState<string | null>(null);
  const fileInputRef = useRef<HTMLInputElement>(null);"""

new_state = """  // Steam Generator Page State
  const [genAppId, setGenAppId] = useState("");
  const [genSearchResults, setGenSearchResults] = useState<SteamSearchResult[]>([]);
  const [genSearching, setGenSearching] = useState(false);
  const [genCustomLua, setGenCustomLua] = useState<string | null>(null);
  const [genFileName, setGenFileName] = useState<string | null>(null);
  const [genGenerating, setGenGenerating] = useState(false);
  const [genOutput, setGenOutput] = useState<string | null>(null);
  const [genError, setGenError] = useState<string | null>(null);
  const fileInputRef = useRef<HTMLInputElement>(null);"""

assert old_state in content, "old_state not found"
content = content.replace(old_state, new_state)

# 2. Generator handlers
old_handlers = """  // STEAM GENERATOR
  const handleGenerateLua = async () => {
    if (!genAppId.trim()) return;
    setGenGenerating(true);
    setGenOutput(null);
    setGenError(null);

    try {
      const res = await invoke<string>("generate_steam_game", {
        appidOrName: genAppId.trim(),
        customLua: genCustomLua
      });
      setGenOutput(res);
    } catch (err: any) {
      setGenError(err.toString());
    } finally {
      setGenGenerating(false);
    }
  };"""

new_handlers = """  // STEAM GENERATOR
  const extractSteamAppId = (val: string): string | null => {
    const trimmed = val.trim();
    const urlMatch = trimmed.match(/(?:\\/app\\/|\\/apps\\/|store\\/)(\\d+)/i);
    if (urlMatch && urlMatch[1]) return urlMatch[1];
    const parenMatch = trimmed.match(/\\((\\d+)\\)$/);
    if (parenMatch && parenMatch[1]) return parenMatch[1];
    if (/^\\d+$/.test(trimmed)) return trimmed;
    return null;
  };

  const runGenerateLua = async (overrideInput?: string) => {
    const raw = (overrideInput !== undefined ? overrideInput : genAppId).trim();
    if (!raw) return;
    const target = extractSteamAppId(raw) || raw;
    setGenGenerating(true);
    setGenOutput(null);
    setGenError(null);
    setGenSearchResults([]);

    try {
      const res = await invoke<string>("generate_steam_game", {
        appidOrName: target,
        customLua: genCustomLua
      });
      setGenOutput(res);
    } catch (err: any) {
      setGenError(err.toString());
    } finally {
      setGenGenerating(false);
    }
  };

  const handleGenerateLua = () => {
    runGenerateLua();
  };

  const handleGenInputChange = async (val: string) => {
    setGenAppId(val);
    const trimmed = val.trim();
    if (trimmed.length < 2) {
      setGenSearchResults([]);
      return;
    }

    // If user pasted a direct Steam link, extract AppID and trigger generation + lookup
    const linkMatch = trimmed.match(/(?:\\/app\\/|\\/apps\\/|store\\/)(\\d+)/i);
    if (linkMatch && linkMatch[1]) {
      const extractedId = linkMatch[1];
      runGenerateLua(extractedId);
      return;
    }

    try {
      setGenSearching(true);
      const res = await invoke<SteamSearchResult[]>("search_steam_games", { query: trimmed });
      setGenSearchResults(res.slice(0, 6));
    } catch {
      // ignore
    } finally {
      setGenSearching(false);
    }
  };

  const handleSelectGenResult = (sr: SteamSearchResult) => {
    setGenAppId(`${sr.name} (${sr.appid})`);
    setGenSearchResults([]);
    runGenerateLua(sr.appid.toString());
  };"""

assert old_handlers in content, "old_handlers not found"
content = content.replace(old_handlers, new_handlers)

# 3. Generator UI in TAB 3
old_ui = """                      <div className="form-group">
                        <label>ID Steam (AppID) ou Nom du jeu</label>
                        <input
                          type="text"
                          placeholder="Nom du jeu ou AppID (ex: 730, 252490)..."
                          value={genAppId}
                          onChange={(e) => setGenAppId(e.target.value)}
                        />
                      </div>"""

new_ui = """                      <div className="form-group" style={{ position: "relative" }}>
                        <label>Nom du jeu, Lien Steam Store ou AppID</label>
                        <input
                          type="text"
                          placeholder="Ex: Content Warning, https://store.steampowered.com/app/2881650/... ou 2881650"
                          value={genAppId}
                          onChange={(e) => handleGenInputChange(e.target.value)}
                          onKeyDown={(e) => {
                            if (e.key === "Enter") {
                              e.preventDefault();
                              handleGenerateLua();
                            }
                          }}
                        />
                        {genSearching && (
                          <div style={{ fontSize: "12px", color: "var(--text-muted)", marginTop: "6px" }}>
                            Recherche sur Steam...
                          </div>
                        )}
                        {genSearchResults.length > 0 && (
                          <div className="autocomplete-dropdown" style={{ zIndex: 50, maxHeight: "280px", overflowY: "auto" }}>
                            {genSearchResults.map((sr) => (
                              <div
                                key={sr.appid}
                                className="autocomplete-item"
                                style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: "12px", padding: "8px 12px", cursor: "pointer" }}
                                onClick={() => handleSelectGenResult(sr)}
                              >
                                <div style={{ display: "flex", alignItems: "center", gap: "10px", minWidth: 0 }}>
                                  <img
                                    src={sr.header_image}
                                    alt=""
                                    style={{ width: "48px", height: "24px", objectFit: "cover", borderRadius: "4px", flexShrink: 0 }}
                                  />
                                  <span style={{ fontWeight: 500, whiteSpace: "nowrap", overflow: "hidden", textOverflow: "ellipsis" }}>
                                    {sr.name}
                                  </span>
                                </div>
                                <span style={{ fontSize: "11px", color: "#58a6ff", background: "rgba(56, 139, 253, 0.15)", padding: "3px 8px", borderRadius: "4px", flexShrink: 0 }}>
                                  AppID {sr.appid} • Générer
                                </span>
                              </div>
                            ))}
                          </div>
                        )}
                      </div>"""

assert old_ui in content, "old_ui not found"
content = content.replace(old_ui, new_ui)

with open(r'C:\Serveur\clemtout-launcher-v2\src\App.tsx', 'w', encoding='utf-8') as f:
    f.write(content)

print("App.tsx updated successfully!")
