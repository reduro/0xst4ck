import { useCallback, useEffect, useRef, useState } from "react";
import { invoke, convertFileSrc } from "@tauri-apps/api/core";
import { Game } from "../types";

export interface BannerState {
  bannersDir: string;
  bannerImages: Record<string, string>;
  capsules: Set<string>;
  bannerSrc: (filename?: string | null) => string;
  coverFor: (appid?: string | null) => string | undefined;
  refreshBanners: (games: Game[]) => void;
  ensureDir: () => Promise<string>;
}

/**
 * Centralises Steam artwork lookup — resolves the banners
 * directory lazily, exposes a src builder for the asset
 * protocol, and tracks which capsule files are on disk.
 */
export function useBanners(): BannerState {
  const dirRef = useRef<string>("");
  const [dir, setDir] = useState<string>("");
  const [bannerImages, setBannerImages] = useState<Record<string, string>>({});
  const [capsules, setCapsules] = useState<Set<string>>(new Set());

  const bannerSrc = useCallback(
    (filename?: string | null) =>
      filename && dirRef.current
        ? convertFileSrc(dirRef.current + "\\" + filename)
        : "",
    []
  );

  const coverFor = useCallback(
    (appid?: string | null) =>
      appid && capsules.has(`${appid}_capsule.jpg`)
        ? bannerSrc(`${appid}_capsule.jpg`)
        : undefined,
    [capsules, bannerSrc]
  );

  const ensureDir = useCallback(async () => {
    if (dirRef.current) return dirRef.current;
    const path = await invoke<string>("get_banners_dir_path").catch(() => "");
    dirRef.current = path;
    setDir(path);
    return path;
  }, []);

  const refreshBanners = useCallback(
    (games: Game[]) => {
      invoke<string[]>("list_capsules")
        .then((list) => setCapsules(new Set(list)))
        .catch(() => {});
      const map: Record<string, string> = {};
      for (const g of games) {
        if (g.banner) map[g.banner] = bannerSrc(g.banner);
      }
      setBannerImages(map);
    },
    [bannerSrc]
  );

  useEffect(() => {
    ensureDir();
  }, [ensureDir]);

  return {
    bannersDir: dir,
    bannerImages,
    capsules,
    bannerSrc,
    coverFor,
    refreshBanners,
    ensureDir,
  };
}
