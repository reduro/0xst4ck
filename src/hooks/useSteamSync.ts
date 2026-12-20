import { useCallback, useEffect, useRef } from "react";
import { invoke } from "@tauri-apps/api/core";
import { Game } from "../types";

const COOLDOWN_MS = 60_000;

export interface SteamSyncOptions {
  onFullReload: () => Promise<void> | void;
  onGamesUpdated: (games: Game[]) => void;
  onNotice: (msg: string) => void;
  onBusyRef?: React.MutableRefObject<boolean>;
  onLastSyncRef?: React.MutableRefObject<number>;
}

/**
 * Silently picks up newly installed Steam games at startup
 * and whenever the window regains focus. At most once per minute,
 * so a flurry of focus events doesn't hammer disk.
 *
 * The caller may pass its own refs so the boot sequence can share
 * the same busy/cooldown state.
 */
export function useSteamSync({
  onFullReload,
  onGamesUpdated,
  onNotice,
  onBusyRef,
  onLastSyncRef,
}: SteamSyncOptions) {
  const internalBusy = useRef(false);
  const internalLast = useRef(0);
  const busyRef = onBusyRef ?? internalBusy;
  const lastRef = onLastSyncRef ?? internalLast;

  const triggerNow = useCallback(() => {
    lastRef.current = 0;
  }, [lastRef]);

  const run = useCallback(async () => {
    if (busyRef.current) return;
    if (Date.now() - lastRef.current < COOLDOWN_MS) return;
    busyRef.current = true;
    lastRef.current = Date.now();
    try {
      const removed = await invoke<number>("prune_uninstalled_steam_games");
      const count = await invoke<number>("import_steam_games");
      const notices: string[] = [];
      if (count > 0) notices.push(`${count} nouveau(x) jeu(x) Steam ajouté(s)`);
      if (removed > 0) notices.push(`${removed} jeu(x) désinstallé(s) retiré(s)`);
      if (notices.length > 0) onNotice(notices.join(" · "));
      if (count > 0) {
        await onFullReload();
      } else {
        const list = await invoke<Game[]>("get_games");
        onGamesUpdated(list);
      }
    } catch (err) {
      console.warn("Auto Steam sync failed:", err);
    } finally {
      busyRef.current = false;
    }
  }, [busyRef, lastRef, onFullReload, onGamesUpdated, onNotice]);

  useEffect(() => {
    window.addEventListener("focus", run);
    const timer = setInterval(run, COOLDOWN_MS);
    return () => {
      window.removeEventListener("focus", run);
      clearInterval(timer);
    };
  }, [run]);

  return { triggerNow, run };
}
