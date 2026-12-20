import { useCallback, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { Game, Settings, SteamLibraryApp } from "../types";

export interface GamesController {
  games: Game[];
  setGames: React.Dispatch<React.SetStateAction<Game[]>>;
  uninstalled: SteamLibraryApp[];
  settings: Settings;
  setSettings: React.Dispatch<React.SetStateAction<Settings>>;
  loading: boolean;
  loadAll: () => Promise<Game[]>;
  loadUninstalled: () => Promise<void>;
  saveSettings: (s: Settings) => Promise<void>;
  updateGame: (game: Game) => Promise<void>;
  deleteGame: (id: string) => Promise<void>;
  deleteGames: (ids: string[]) => Promise<void>;
}

const DEFAULT_SETTINGS: Settings = {
  language: "fr",
  theme: "dark",
  steam_path: "",
  default_launch_mode: "spacewar",
  auto_unpack: true,
  auto_copy_hooks: true,
  db_contribute_enabled: true,
};

export function useGames(): GamesController {
  const [games, setGames] = useState<Game[]>([]);
  const [uninstalled, setUninstalled] = useState<SteamLibraryApp[]>([]);
  const [settings, setSettings] = useState<Settings>(DEFAULT_SETTINGS);
  const [loading, setLoading] = useState(true);

  const loadAll = useCallback(async () => {
    try {
      setLoading(true);
      const [gamesList, loadedSettings] = await Promise.all([
        invoke<Game[]>("get_games"),
        invoke<Settings>("get_settings"),
      ]);
      setGames(gamesList);
      setSettings(loadedSettings);
      return gamesList;
    } catch (err) {
      console.error("Failed to load launcher state:", err);
      return [];
    } finally {
      setLoading(false);
    }
  }, []);

  const loadUninstalled = useCallback(async () => {
    try {
      const list = await invoke<SteamLibraryApp[]>("get_uninstalled_steam_games");
      setUninstalled(list);
    } catch (err) {
      console.warn("Could not read Steam library:", err);
    }
  }, []);

  const saveSettings = useCallback(async (next: Settings) => {
    setSettings(next);
    try {
      await invoke("save_settings", { settings: next });
    } catch (err) {
      console.error("Failed to save settings:", err);
    }
  }, []);

  const updateGame = useCallback(async (game: Game) => {
    await invoke("update_game", { game });
    setGames((prev) => prev.map((g) => (g.id === game.id ? game : g)));
  }, []);

  const deleteGame = useCallback(async (id: string) => {
    await invoke("delete_game", { id });
    setGames((prev) => prev.filter((g) => g.id !== id));
  }, []);

  const deleteGames = useCallback(async (ids: string[]) => {
    await invoke("delete_games", { ids });
    const set = new Set(ids);
    setGames((prev) => prev.filter((g) => !set.has(g.id)));
  }, []);

  return {
    games,
    setGames,
    uninstalled,
    settings,
    setSettings,
    loading,
    loadAll,
    loadUninstalled,
    saveSettings,
    updateGame,
    deleteGame,
    deleteGames,
  };
}
