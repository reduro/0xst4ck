import { useCallback, useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { LuaConfigFile } from "../types";

const MANIFEST_RE = /setManifestid\(\s*(\d+)\s*,\s*["'](\d+)["']/;
const DEPOT_RE = /addappid\(\s*(\d+)\s*,\s*1/;

export interface LuaConfigController {
  config: LuaConfigFile | null;
  rawContent: string;
  setRawContent: (s: string) => void;
  depotId: string;
  setDepotId: (s: string) => void;
  manifestId: string;
  setManifestId: (s: string) => void;
  editMode: boolean;
  setEditMode: (v: boolean) => void;
  latestManifest: string | null;
  checkingManifest: boolean;
  saving: boolean;
  reload: () => Promise<void>;
  checkLatestManifest: (targetDepot?: string) => Promise<string | null>;
  saveManifest: () => Promise<{ ok: boolean; message: string }>;
  saveRaw: () => Promise<{ ok: boolean; message: string }>;
}

export function useLuaConfig(appid: string | null | undefined): LuaConfigController {
  const [config, setConfig] = useState<LuaConfigFile | null>(null);
  const [rawContent, setRawContent] = useState("");
  const [depotId, setDepotId] = useState("");
  const [manifestId, setManifestId] = useState("");
  const [editMode, setEditMode] = useState(false);
  const [latestManifest, setLatestManifest] = useState<string | null>(null);
  const [checkingManifest, setCheckingManifest] = useState(false);
  const [saving, setSaving] = useState(false);

  const loadInto = useCallback((cfg: LuaConfigFile) => {
    setConfig(cfg);
    setRawContent(cfg.content);
    const m = cfg.content.match(MANIFEST_RE);
    if (m) {
      setDepotId(m[1]);
      setManifestId(m[2]);
    } else {
      const d = cfg.content.match(DEPOT_RE);
      if (d) setDepotId(d[1]);
    }
  }, []);

  const reload = useCallback(async () => {
    if (!appid) return;
    try {
      const cfg = await invoke<LuaConfigFile>("get_game_lua", { appid });
      loadInto(cfg);
    } catch (err) {
      console.warn("Could not load lua config:", err);
    }
  }, [appid, loadInto]);

  useEffect(() => {
    setConfig(null);
    setRawContent("");
    setDepotId("");
    setManifestId("");
    setEditMode(false);
    setLatestManifest(null);
    if (appid) reload();
  }, [appid, reload]);

  const checkLatestManifest = useCallback(
    async (targetDepot?: string) => {
      const depot = (targetDepot || depotId || appid || "").trim();
      if (!depot) return null;
      try {
        setCheckingManifest(true);
        const res = await fetch(`https://manifest.steam.run/api/manifest/${depot}`);
        if (res.ok) {
          const data = await res.json();
          if (data && data.content) {
            setLatestManifest(data.content);
            setManifestId(data.content);
            return data.content as string;
          }
        }
      } catch (err) {
        console.warn("Error fetching latest manifest:", err);
      } finally {
        setCheckingManifest(false);
      }
      return null;
    },
    [appid, depotId]
  );

  const saveManifest = useCallback(async () => {
    if (!appid || !depotId.trim() || !manifestId.trim()) {
      return { ok: false, message: "Veuillez renseigner le DepotID et le ManifestID." };
    }
    try {
      setSaving(true);
      const res = await invoke<string>("set_game_manifest", {
        appid,
        depotId: depotId.trim(),
        manifestId: manifestId.trim(),
      });
      await reload();
      return { ok: true, message: res };
    } catch (err) {
      console.error("Save manifest error:", err);
      return { ok: false, message: `Erreur : ${err}` };
    } finally {
      setSaving(false);
    }
  }, [appid, depotId, manifestId, reload]);

  const saveRaw = useCallback(async () => {
    if (!config) return { ok: false, message: "Aucun fichier Lua chargé." };
    try {
      setSaving(true);
      await invoke("save_game_lua", {
        filePath: config.file_path,
        content: rawContent,
      });
      setEditMode(false);
      setLatestManifest(null);
      await reload();
      return { ok: true, message: "Fichier Lua enregistré avec succès." };
    } catch (err) {
      console.error("Save lua error:", err);
      return { ok: false, message: `Erreur : ${err}` };
    } finally {
      setSaving(false);
    }
  }, [config, rawContent, reload]);

  return {
    config,
    rawContent,
    setRawContent,
    depotId,
    setDepotId,
    manifestId,
    setManifestId,
    editMode,
    setEditMode,
    latestManifest,
    checkingManifest,
    saving,
    reload,
    checkLatestManifest,
    saveManifest,
    saveRaw,
  };
}
