import { useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";

export interface GameArtwork {
  hero?: string | null;
  logo?: string | null;
}

/**
 * Fetches the hero + logo artwork for a Steam AppID,
 * cancelling if the AppID changes before the request resolves.
 */
export function useGameArtwork(appid?: string | null): GameArtwork | null {
  const [art, setArt] = useState<GameArtwork | null>(null);

  useEffect(() => {
    setArt(null);
    if (!appid) return;
    let cancelled = false;
    invoke<GameArtwork>("get_game_artwork", { appid })
      .then((res) => {
        if (!cancelled) setArt(res);
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, [appid]);

  return art;
}
