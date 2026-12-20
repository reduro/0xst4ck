import { useCallback, useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { GameAchievementsSummary } from "../types";

export type AchievementFilter = "all" | "unlocked" | "locked";

export interface AchievementsController {
  summary: GameAchievementsSummary | null;
  loading: boolean;
  filter: AchievementFilter;
  setFilter: (f: AchievementFilter) => void;
  toggle: (apiname: string, currentUnlocked: boolean) => Promise<string | null>;
  unlockAllOnSteam: () => Promise<string | null>;
  resetAll: () => Promise<string | null>;
  refresh: () => Promise<void>;
}

export function useAchievements(gameId: string | null): AchievementsController {
  const [summary, setSummary] = useState<GameAchievementsSummary | null>(null);
  const [loading, setLoading] = useState(false);
  const [filter, setFilter] = useState<AchievementFilter>("all");

  useEffect(() => {
    if (!gameId) {
      setSummary(null);
      return;
    }
    let cancelled = false;
    setLoading(true);
    invoke<GameAchievementsSummary>("get_game_achievements", { gameId })
      .then((res) => {
        if (!cancelled) setSummary(res);
      })
      .catch((err) => {
        console.error("Failed to load achievements:", err);
        if (!cancelled) setSummary(null);
      })
      .finally(() => {
        if (!cancelled) setLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [gameId]);

  const toggle = useCallback(
    async (apiname: string, currentUnlocked: boolean) => {
      if (!gameId) return null;
      try {
        const updated = await invoke<GameAchievementsSummary>("toggle_achievement", {
          gameId,
          apiname,
          unlock: !currentUnlocked,
        });
        setSummary(updated);
        return !currentUnlocked
          ? "Succès activé sur Steam"
          : "Succès reverrouillé.";
      } catch (err) {
        console.error("Failed to toggle achievement:", err);
        return null;
      }
    },
    [gameId]
  );

  const unlockAllOnSteam = useCallback(async () => {
    if (!gameId) return null;
    setLoading(true);
    try {
      const updated = await invoke<GameAchievementsSummary>(
        "unlock_all_achievements_on_steam",
        { gameId }
      );
      setSummary(updated);
      return "Tous les succès ont été débloqués sur Steam et localement.";
    } catch (err) {
      console.error("Failed to unlock all on Steam:", err);
      try {
        const fallback = await invoke<GameAchievementsSummary>(
          "get_game_achievements",
          { gameId }
        );
        setSummary(fallback);
      } catch {}
      return null;
    } finally {
      setLoading(false);
    }
  }, [gameId]);

  const resetAll = useCallback(async () => {
    if (!gameId) return null;
    setLoading(true);
    try {
      const updated = await invoke<GameAchievementsSummary>("reset_all_achievements", {
        gameId,
      });
      setSummary(updated);
      return "Tous les succès ont été reverrouillés sur Steam et localement.";
    } catch (err) {
      console.error("Failed to reset achievements:", err);
      return null;
    } finally {
      setLoading(false);
    }
  }, [gameId]);

  const refresh = useCallback(async () => {
    if (!gameId) return;
    setLoading(true);
    try {
      const updated = await invoke<GameAchievementsSummary>("get_game_achievements", {
        gameId,
      });
      setSummary(updated);
    } catch (err) {
      console.error("Failed to refresh achievements:", err);
    } finally {
      setLoading(false);
    }
  }, [gameId]);

  return {
    summary,
    loading,
    filter,
    setFilter,
    toggle,
    unlockAllOnSteam,
    resetAll,
    refresh,
  };
}
