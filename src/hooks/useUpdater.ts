import { useCallback, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { UpdateInfo } from "../types";

export interface UpdaterController {
  info: UpdateInfo | null;
  checking: boolean;
  updating: boolean;
  bannerDismissed: boolean;
  dismissBanner: () => void;
  check: (repo?: string | null) => Promise<UpdateInfo | null>;
  install: () => Promise<{ ok: boolean; message?: string }>;
}

const DEFAULT_REPO = "reduro/0xst4ck";

export function useUpdater(): UpdaterController {
  const [info, setInfo] = useState<UpdateInfo | null>(null);
  const [checking, setChecking] = useState(false);
  const [updating, setUpdating] = useState(false);
  const [bannerDismissed, setBannerDismissed] = useState(false);

  const check = useCallback(
    async (repo?: string | null): Promise<UpdateInfo | null> => {
      try {
        setChecking(true);
        const res = await invoke<UpdateInfo>("check_launcher_update", {
          repo: repo || DEFAULT_REPO,
        });
        setInfo(res);
        if (res.update_available) setBannerDismissed(false);
        return res;
      } catch (err) {
        console.warn("Update check failed:", err);
        return null;
      } finally {
        setChecking(false);
      }
    },
    []
  );

  const install = useCallback(async () => {
    if (!info?.download_url) return { ok: false, message: "Aucune URL de téléchargement." };
    try {
      setUpdating(true);
      await invoke("download_launcher_update", { downloadUrl: info.download_url });
      setTimeout(() => {
        invoke("exit_launcher").catch(() => {});
      }, 1200);
      return { ok: true };
    } catch (err) {
      setUpdating(false);
      return { ok: false, message: `Erreur installation MAJ : ${err}` };
    }
  }, [info]);

  const dismissBanner = useCallback(() => setBannerDismissed(true), []);

  return {
    info,
    checking,
    updating,
    bannerDismissed,
    dismissBanner,
    check,
    install,
  };
}
