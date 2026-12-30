import React, { useState, useEffect, useMemo, useRef } from "react";

import { invoke, convertFileSrc } from "@tauri-apps/api/core";
import { emitTo, listen } from "@tauri-apps/api/event";
import { BootProgress, BootStepId, BootStepState, TIMEOUT, withTimeout } from "./boot";

import {

  Home,

  Layers,

  Play,

  Plus,

  Settings as SettingsIcon,

  Search,

  BookOpen,

  Trash2,

  Clock,

  FolderOpen,

  X,

  FileCode,

  Download,

  UploadCloud,

  Check,

  RefreshCw,



  ArrowLeft,

  Gamepad2,

  AlertTriangle,

  Copy,

  Trophy,
  Zap,
  RotateCcw,
  Calendar,
  Languages,
  Server,
  MessageCircle,
  Database,
  Activity,
  CheckCircle2,
  XCircle,
  AlertCircle
} from "lucide-react";

import { SteamLibraryApp } from "./types";
import { Game, Settings, SteamSearchResult, DllSyncResult, NetworkRuntime, LuaConfigFile, UpdateInfo, CrashReport, OpenSteamToolStatus, GameAchievementsSummary } from "./types";

import { translations, Language } from "./i18n";

import "./App.css";
import "./theme-glass.css";
import { WindowControls, AppVersion } from "./WindowControls";
import { GameCard } from "./GameCard";
import { GuidePage } from "./GuidePage";



export default function App() {

  // Startup Crash Diagnostics

  const [crashReport, setCrashReport] = useState<CrashReport | null>(null);

  const [crashCopied, setCrashCopied] = useState(false);

  const [games, setGames] = useState<Game[]>([]);

  const [settings, setSettings] = useState<Settings>({

    language: "fr",

    theme: "dark",

    steam_path: "",

    default_launch_mode: "spacewar",

    auto_unpack: true,

    auto_copy_hooks: true,

    db_contribute_enabled: true

  });



  const lang = (settings.language as Language) || "fr";

  const t = translations[lang] || translations.fr;

  const [activeTab, setActiveTab] = useState<"home" | "library" | "generate" | "guide" | "settings" | "diagnostic">("home");

  // --- Diagnostic tab state ---
  type TestVerdict = "running" | "handedoff" | "crashed" | "earlyexit" | "diagnosedfail" | "launchfailed";
  interface TestReport {
    game_id: string;
    game_name: string;
    verdict: TestVerdict;
    elapsed_secs: number;
    exit_code: number | null;
    exit_code_hex: string | null;
    crash_category: string | null;
    diagnostic: string | null;
    matched_signatures: string[];
    unity_crash_handler_seen: boolean;
    log_tail: string | null;
    log_source: string | null;
  }
  interface SourceHealth {
    key: string;
    label: string;
    url_template: string;
    reachable: boolean;
    latency_ms: number | null;
    http_status: number | null;
    probed_at: number;
  }
  interface HealthReport {
    sources: SourceHealth[];
    current_server: string;
    recommended: string | null;
  }
  const [diagnosticRunning, setDiagnosticRunning] = useState(false);
  const [diagnosticResults, setDiagnosticResults] = useState<TestReport[]>([]);
  const [diagnosticCurrentGame, setDiagnosticCurrentGame] = useState<string | null>(null);
  const [diagnosticTimeout, setDiagnosticTimeout] = useState<number>(20);
  const [manifestHealth, setManifestHealth] = useState<HealthReport | null>(null);
  const [manifestHealthLoading, setManifestHealthLoading] = useState(false);

  const [searchQuery, setSearchQuery] = useState("");

  const [filterMode, setFilterMode] = useState<"all" | "recent" | "photon" | "eos" | "uninstalled">("all");

  // Steam library games that are not installed (local Steam cache, no network)
  const [uninstalledGames, setUninstalledGames] = useState<SteamLibraryApp[]>([]);

  const bannersDirRef = useRef<string>("");

  // Hero background + logo for the game details page (local Steam cache)
  // Portrait covers available locally (<appid>_capsule.jpg)
  const [capsules, setCapsules] = useState<Set<string>>(new Set());

  const coverFor = (appid?: string | null) =>
    appid && capsules.has(`${appid}_capsule.jpg`) ? bannerSrc(`${appid}_capsule.jpg`) : undefined;

  const [gameArt, setGameArt] = useState<{ hero?: string | null; logo?: string | null } | null>(null);

  // Banners are served straight from disk via the asset protocol (no base64 over IPC).
  const bannerSrc = (filename?: string | null) =>
    filename && bannersDirRef.current
      ? convertFileSrc(bannersDirRef.current + "\\" + filename)
      : "";

  const [bannerImages, setBannerImages] = useState<Record<string, string>>({});

  const [, setLoading] = useState(true);







  // DLL Verification & Sync State

  const [, setDllStatus] = useState<DllSyncResult | null>(null);

  const [isSyncingDlls, setIsSyncingDlls] = useState(false);



  // Multi-Selection State

  const [selectedIds, setSelectedIds] = useState<Set<string>>(new Set());



  // Auto-Updater State

  const [updateInfo, setUpdateInfo] = useState<UpdateInfo | null>(null);

  const [isCheckingUpdate, setIsCheckingUpdate] = useState(false);

  const [isUpdating, setIsUpdating] = useState(false);

  const [updateBannerDismissed, setUpdateBannerDismissed] = useState(false);



  // Steam Auto-Import & Path State

  const [isImportingSteam, setIsImportingSteam] = useState(false);

  const [toastNotice, setToastNotice] = useState<string | null>(null);

  const [detectedSteamPath, setDetectedSteamPath] = useState("");

  const [ostStatus, setOstStatus] = useState<OpenSteamToolStatus | null>(null);

  const [manifestServer, setManifestServer] = useState("20770407");



  // Inspect Game Details View

  const [inspectGame, setInspectGame] = useState<Game | null>(null);

  const [achievementsSummary, setAchievementsSummary] = useState<GameAchievementsSummary | null>(null);

  const [loadingAchievements, setLoadingAchievements] = useState(false);

  const [achFilter, setAchFilter] = useState<"all" | "unlocked" | "locked">("all");



  useEffect(() => {

    if (inspectGame) {

      setLoadingAchievements(true);

      invoke<GameAchievementsSummary>("get_game_achievements", { gameId: inspectGame.id })

        .then((res) => setAchievementsSummary(res))

        .catch((err) => {

          console.error("Failed to load achievements:", err);

          setAchievementsSummary(null);

        })

        .finally(() => setLoadingAchievements(false));

    } else {

      setAchievementsSummary(null);

    }

  }, [inspectGame?.id]);



  const handleToggleAchievement = async (apiname: string, currentUnlocked: boolean) => {

    if (!inspectGame) return;

    try {

      const updated = await invoke<GameAchievementsSummary>("toggle_achievement", {

        gameId: inspectGame.id,

        apiname,

        unlock: !currentUnlocked,

      });

      setAchievementsSummary(updated);
      setToastNotice(!currentUnlocked ? `Succès activé sur Steam` : `Succès reverrouillé.`);
      setTimeout(() => setToastNotice(null), 2500);

    } catch (err) {

      console.error("Failed to toggle achievement:", err);

    }

  };






  const handleUnlockAllOnSteam = async () => {
    if (!inspectGame) return;
    try {
      setLoadingAchievements(true);
      const updated = await invoke<GameAchievementsSummary>("unlock_all_achievements_on_steam", {
        gameId: inspectGame.id,
      });
      setAchievementsSummary(updated);
      setToastNotice("Tous les succès ont été débloqués sur Steam et localement.");
      setTimeout(() => setToastNotice(null), 3000);
    } catch (err) {
      console.error("Failed to unlock all on Steam:", err);
      try {
        const fallback = await invoke<GameAchievementsSummary>("get_game_achievements", {
          gameId: inspectGame.id,
        });
        setAchievementsSummary(fallback);
      } catch (_) {}
    } finally {
      setLoadingAchievements(false);
    }
  };

  const handleResetAllAchievements = async () => {
    if (!inspectGame) return;
    try {
      setLoadingAchievements(true);
      const updated = await invoke<GameAchievementsSummary>("reset_all_achievements", {
        gameId: inspectGame.id,
      });
      setAchievementsSummary(updated);
      setToastNotice("Tous les succès ont été reverrouillés sur Steam et localement.");
      setTimeout(() => setToastNotice(null), 3000);
    } catch (err) {
      console.error("Failed to reset achievements:", err);
    } finally {
      setLoadingAchievements(false);

    }

  };



  const handleRefreshAchievements = async () => {

    if (!inspectGame) return;

    try {

      setLoadingAchievements(true);

      const updated = await invoke<GameAchievementsSummary>("get_game_achievements", {

        gameId: inspectGame.id,

      });

      setAchievementsSummary(updated);

    } catch (err) {

      console.error("Failed to refresh achievements:", err);

    } finally {

      setLoadingAchievements(false);

    }

  };

  const [editingPathValue, setEditingPathValue] = useState("");

  const [pathSaveSuccess, setPathSaveSuccess] = useState(false);

  const [editNetworkMode, setEditNetworkMode] = useState(false);

  const [latestManifest, setLatestManifest] = useState<string | null>(null);

  const [checkingManifest, setCheckingManifest] = useState(false);



  // Lua / Manifest Config State

  const [luaConfig, setLuaConfig] = useState<LuaConfigFile | null>(null);

  const [luaDepotId, setLuaDepotId] = useState("");

  const [luaManifestId, setLuaManifestId] = useState("");

  const [luaSaving, setLuaSaving] = useState(false);

  const [luaEditMode, setLuaEditMode] = useState(false);

  const [luaRawContent, setLuaRawContent] = useState("");



  // Dynamic Launch State

  const [launchStep, setLaunchStep] = useState<string | null>(null);

  const [launchingGameId, setLaunchingGameId] = useState<string | null>(null);



  // Modal Add Game

  const [showModal, setShowModal] = useState(false);

  const [formName, setFormName] = useState("");

  const [formPath, setFormPath] = useState("");

  const [formArgs, setFormArgs] = useState("");

  const [formAppId, setFormAppId] = useState("");

  const [formBannerUrl, setFormBannerUrl] = useState("");

  const [steamResults, setSteamResults] = useState<SteamSearchResult[]>([]);

  const [, setSearchingSteam] = useState(false);



  // Steam Generator Page State

  const [genAppId, setGenAppId] = useState("");

  const [genSearchResults, setGenSearchResults] = useState<SteamSearchResult[]>([]);

  const [genSearching, setGenSearching] = useState(false);

  const [genCustomLua, setGenCustomLua] = useState<string | null>(null);

  const [genFileName, setGenFileName] = useState<string | null>(null);

  const [genGenerating, setGenGenerating] = useState(false);

  const [genOutput, setGenOutput] = useState<string | null>(null);

  const [genError, setGenError] = useState<string | null>(null);

  const fileInputRef = useRef<HTMLInputElement>(null);



  const loadUninstalled = async () => {
    try {
      setUninstalledGames(await invoke<SteamLibraryApp[]>("get_uninstalled_steam_games"));
    } catch (err) {
      console.warn("Could not read Steam library:", err);
    }
  };

  // AUTO STEAM SYNC state (shared with the boot sequence below)
  const steamSyncRunning = useRef(false);
  const lastSteamSync = useRef(0);

  // BOOT SEQUENCE: runs behind the splash screen, reporting each step to it,
  // installs a launcher update if one exists, then reveals the main window.
  const bootStarted = useRef(false);

  useEffect(() => {
    if (bootStarted.current) return;
    bootStarted.current = true;

    const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));
    // Each step stays on screen at least this long, so it can be read.
    const STEP_MIN_MS = 650;
    const paced = async <T,>(work: Promise<T>): Promise<T> => {
      const [result] = await Promise.all([work, sleep(STEP_MIN_MS)]);
      return result;
    };

    const progress: BootProgress = { steps: {}, details: {}, status: "Démarrage…" };
    const push = () => emitTo("splashscreen", "splash:progress", progress).catch(() => {});
    const step = (id: BootStepId, state: BootStepState, detail?: string, status?: string) => {
      progress.steps[id] = state;
      if (detail !== undefined) progress.details[id] = detail;
      if (status !== undefined) progress.status = status;
      push();
    };

    // Wait until the splash is listening, so no step is missed.
    let markReady = () => {};
    const splashReady = new Promise<void>((r) => (markReady = r));
    const unlistenReady = listen("splash:ready", () => {
      push();
      markReady();
    });

    (async () => {
      await withTimeout(splashReady, 2000);

      // 1. Updates: download + install automatically when a new version exists
      step("update", "active", "", "Recherche de mises à jour…");
      const savedSettings = await invoke<Settings>("get_settings").catch(() => null);
      const info = await paced(withTimeout(checkForUpdates(false, savedSettings?.github_repo), 6000));
      if (info === TIMEOUT || info === null) {
        step("update", "warn", "Hors ligne", "Impossible de vérifier les mises à jour");
        await sleep(500);
      } else if (info.update_available && (info.exe_download_url || info.download_url)) {
        step("update", "active", "", `Téléchargement de la mise à jour v${info.latest_version}…`);
        try {
          const mode = await invoke<string>("apply_launcher_update", {
            exeUrl: info.exe_download_url ?? null,
            setupUrl: info.download_url ?? null,
          });
          step(
            "update",
            "done",
            "",
            mode === "restart"
              ? `Redémarrage sur la v${info.latest_version}…`
              : "Ouverture de l'installeur…"
          );
          return; // The launcher restarts on the new version.
        } catch (err) {
          step("update", "warn", "", `Mise à jour impossible : ${err}`);
          await sleep(2200);
        }
      } else {
        step("update", "done", "À jour", "Le launcher est à jour");
        await sleep(350);
      }

      // 2. Components (DLLs / hooks)
      step("components", "active", "", "Vérification des composants…");
      const dll = await paced(withTimeout(checkDllIntegrity(), 8000));
      step("components", dll === TIMEOUT ? "warn" : "done", dll === TIMEOUT ? "Lent, continue" : "OK");
      loadSteamConfig();

      // 3. Steam sync: artwork, removed games, newly installed games
      step("steam", "active", "", "Synchronisation de Steam…");
      steamSyncRunning.current = true;
      lastSteamSync.current = Date.now();
      const sync = (async () => {
        await invoke("backfill_steam_banners").catch(() => {});
        const removed = await invoke<number>("prune_uninstalled_steam_games").catch(() => 0);
        const added = await invoke<number>("import_steam_games").catch(() => 0);
        return { removed, added };
      })().finally(() => {
        steamSyncRunning.current = false;
      });
      const synced = await paced(withTimeout(sync, 10000));
      if (synced === TIMEOUT) {
        // Keep going: the import finishes in the background.
        step("steam", "warn", "Continue en arrière-plan");
        sync.then(({ added }) => {
          if (added > 0) loadAll();
        });
      } else {
        const parts = [];
        if (synced.added) parts.push(`${synced.added} ajouté(s)`);
        if (synced.removed) parts.push(`${synced.removed} retiré(s)`);
        step("steam", "done", parts.join(", "), parts.length ? `Steam : ${parts.join(", ")}` : undefined);
      }

      // 4. Library (installed + not installed)
      step("library", "active", "", "Chargement de la bibliothèque…");
      bannersDirRef.current = await invoke<string>("get_banners_dir_path").catch(() => "");
      await paced(Promise.all([loadAll(), loadUninstalled()]));
      step("library", "done", "", "Prêt !");
      await sleep(450);

      unlistenReady.then((fn) => fn());
      invoke("close_splashscreen").catch(() => {});
    })();
  }, []);



  // AUTO STEAM SYNC: silently picks up newly installed Steam games
  // at startup and whenever the window regains focus (max once per minute).
  useEffect(() => {
    const autoSyncSteam = async () => {
      if (steamSyncRunning.current) return;
      if (Date.now() - lastSteamSync.current < 60_000) return;
      steamSyncRunning.current = true;
      lastSteamSync.current = Date.now();
      try {
        const removed = await invoke<number>("prune_uninstalled_steam_games");
        const count = await invoke<number>("import_steam_games");
        const notices: string[] = [];
        if (count > 0) notices.push(`${count} nouveau(x) jeu(x) Steam ajouté(s)`);
        if (removed > 0) notices.push(`${removed} jeu(x) désinstallé(s) retiré(s)`);
        if (notices.length > 0) {
          setToastNotice(notices.join(" · "));
          setTimeout(() => setToastNotice(null), 3500);
        }
        loadUninstalled();
        if (count > 0) {
          loadAll();
        } else {
          // Only refresh the game list (playtime / last played) so unsaved
          // edits elsewhere, e.g. in Settings, are not overwritten.
          const list = await invoke<Game[]>("get_games");
          setGames(list);
          // Leave the details page if the game shown there was just removed.
          setInspectGame((prev) => (prev && !list.some((g) => g.id === prev.id) ? null : prev));
        }
      } catch (err) {
        console.warn("Auto Steam sync failed:", err);
      } finally {
        steamSyncRunning.current = false;
      }
    };

    window.addEventListener("focus", autoSyncSteam);
    // Also re-check periodically, e.g. while a Steam download finishes.
    const timer = setInterval(autoSyncSteam, 60_000);
    return () => {
      window.removeEventListener("focus", autoSyncSteam);
      clearInterval(timer);
    };
  }, []);

  // Load hero/logo artwork when opening a game's page.
  useEffect(() => {
    setGameArt(null);
    const appid = inspectGame?.steam_appid;
    if (!appid) return;
    let cancelled = false;
    invoke<{ hero?: string | null; logo?: string | null }>("get_game_artwork", { appid })
      .then((art) => !cancelled && setGameArt(art))
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, [inspectGame?.steam_appid]);



  const checkDllIntegrity = async () => {

    try {

      setIsSyncingDlls(true);

      const res = await invoke<DllSyncResult>("verify_and_sync_dlls");

      setDllStatus(res);

      if (res.items.some((i) => i.status === "updated")) {

        setToastNotice("DLLs réinstallées et synchronisées avec succès.");

        setTimeout(() => setToastNotice(null), 3500);

      }

    } catch (err) {

      console.error("DLL verification error:", err);

    } finally {

      setIsSyncingDlls(false);

    }

  };



  // Keyboard Shortcuts: Ctrl+A to select all in Library, Esc to cancel/close

  useEffect(() => {

    const handleKeyDown = (e: KeyboardEvent) => {

      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "a") {

        if (activeTab === "library" && !showModal && !inspectGame) {

          e.preventDefault();

          const allIds = new Set(filteredGames.map((g) => g.id));

          setSelectedIds(allIds);

        }

      } else if (e.key === "Escape") {

        if (inspectGame) {

          setInspectGame(null);

        } else if (selectedIds.size > 0) {

          setSelectedIds(new Set());

        }

      }

    };



    window.addEventListener("keydown", handleKeyDown);

    return () => window.removeEventListener("keydown", handleKeyDown);

  }, [activeTab, showModal, inspectGame, games, searchQuery]);



  const loadSteamConfig = async () => {

    try {

      const [path, server, ost] = await Promise.all([

        invoke<string>("get_detected_steam_path"),

        invoke<string>("get_opensteamtool_server"),

        invoke<OpenSteamToolStatus>("get_opensteamtool_hook_status")

      ]);

      setDetectedSteamPath(path);

      setManifestServer(server);

      setOstStatus(ost);

    } catch {

      // ignore

    }

  };



  const loadAll = async () => {

    try {

      setLoading(true);

      const [gamesList, loadedSettings] = await Promise.all([

        invoke<Game[]>("get_games"),

        invoke<Settings>("get_settings")

      ]);

      setGames(gamesList);

      setSettings(loadedSettings);



      if (!bannersDirRef.current) {
        bannersDirRef.current = await invoke<string>("get_banners_dir_path");
      }

      invoke<string[]>("list_capsules")
        .then((list) => setCapsules(new Set(list)))
        .catch(() => {});

      const banners: Record<string, string> = {};

      for (const g of gamesList) {
        if (g.banner) banners[g.banner] = bannerSrc(g.banner);
      }

      setBannerImages(banners);

    } catch (err) {

      console.error("Failed to load launcher state:", err);

    } finally {

      setLoading(false);

    }

  };



  // AUTOMATIC STEAM IMPORT

  const handleImportSteam = async () => {

    try {

      setIsImportingSteam(true);

      setToastNotice("Analyse des bibliothèques Steam en cours...");

      await invoke<number>("prune_uninstalled_steam_games");

      const count = await invoke<number>("import_steam_games");

      if (count > 0) {

        setToastNotice(`${count} nouveau(x) jeu(x) importé(s) avec succès.`);

      } else {

        setToastNotice("Tous vos jeux Steam sont déjà synchronisés.");

      }

      await pollCrashCheck();

      loadAll();

    } catch (err: any) {

      setToastNotice(`Erreur d'import : ${err}`);

    } finally {

      setIsImportingSteam(false);

      setTimeout(() => setToastNotice(null), 3500);

    }

  };



  // DYNAMIC LAUNCH

    const pollCrashCheck = () => {

    let attempts = 0;

    const interval = setInterval(async () => {

      attempts++;

      try {

        const crash = await invoke<CrashReport | null>("get_last_crash");

        if (crash) {

          setCrashReport(crash);

          clearInterval(interval);

          return;

        }

      } catch {}

      if (attempts >= 7) {

        clearInterval(interval);

      }

    }, 1000);

  };



  const handleCopyDiscordTicket = async () => {

    if (!crashReport) return;

    try {

      await navigator.clipboard.writeText(crashReport.discord_markdown);

      setCrashCopied(true);

      setTimeout(() => setCrashCopied(false), 2500);

    } catch (e) {

      console.error("Clipboard copy failed:", e);

    }

  };



  const handleOpenGameFolder = async () => {

    if (!crashReport) return;

    try {

      await invoke("open_game_folder", { path: crashReport.exe_path });

    } catch (e) {

      console.error("Failed to open folder:", e);

    }

  };



  const handleCloseCrashModal = async () => {

    setCrashReport(null);

    try {

      await invoke("clear_last_crash");

    } catch {}

  };



  const handleLaunchGame = async (game: Game, forcedMode?: string) => {

    const finalMode = forcedMode || settings.default_launch_mode;

    setLaunchingGameId(game.id);



    try {

      setLaunchStep("Analyse des dépendances réseau et runtime...");

      await new Promise((r) => setTimeout(r, 120));



      const appidNotice = (game.steam_appid && game.steam_appid !== "480") ? `AppID ${game.steam_appid}` : "Spacewar 480";
      setLaunchStep(`Initialisation Steam (${appidNotice}) & Overlay...`);



      const res = await invoke<string>("launch_game", { id: game.id, mode: finalMode });

      setLaunchStep(res);

      setTimeout(() => setLaunchStep(null), 4000);



      pollCrashCheck();

      loadAll();

    } catch (err: any) {

      setLaunchStep(`Erreur lancement : ${err}`);

      setTimeout(() => setLaunchStep(null), 5000);

    } finally {

      setLaunchingGameId(null);

    }

  };



  const handleOpenFolder = async (path: string, e?: React.MouseEvent) => {

    if (e) e.stopPropagation();

    try {

      await invoke("open_game_folder", { path });

    } catch (err) {

      console.error("Failed to open game folder:", err);

    }

  };



  // CHANGE GAME PATH

  

  const handleSetNetworkMode = async (mode: "photon" | "eos" | "spacewar") => {

    if (!inspectGame) return;

    const isPhoton = mode === "photon";

    const isEos = mode === "eos";

    const updated: Game = {

      ...inspectGame,

      requires_photon: isPhoton,

      network_runtime: {

        runtime: isPhoton ? "photon" : isEos ? "eos" : "steamworks",

        photon: isPhoton,

        eos: isEos,

        steamworks: true,

        requirements_summary: isPhoton ? "Photon P2P" : isEos ? "Epic Online Services" : "Steam 480",

        evidence: [],

        scanned: true,

      }

    };

    try {

      await invoke("update_game", { game: updated });

      setInspectGame(updated);

      setGames((prev) => prev.map((g) => (g.id === updated.id ? updated : g)));

      setToastNotice("Mode réseau mis à jour.");

      setTimeout(() => setToastNotice(null), 3000);

      setEditNetworkMode(false);

    } catch (err) {

      console.error("Failed to update network mode:", err);

    }

  };



  const handleSaveChangedPath = async () => {

    if (!inspectGame || !editingPathValue.trim()) return;

    try {

      const updated = await invoke<Game>("change_game_path", {

        id: inspectGame.id,

        newPath: editingPathValue.trim()

      });

      setInspectGame(updated);

      setPathSaveSuccess(true);

      setTimeout(() => setPathSaveSuccess(false), 2500);

      await loadAll();

    } catch (err) {

      console.error("Failed to update game path:", err);

    }

  };



  // SELECTION HANDLERS

  const handleToggleSelect = (id: string, e: React.MouseEvent) => {

    e.stopPropagation();

    const next = new Set(selectedIds);

    if (next.has(id)) {

      next.delete(id);

    } else {

      next.add(id);

    }

    setSelectedIds(next);

  };



  const handleSelectAll = () => {

    const all = new Set(filteredGames.map((g) => g.id));

    setSelectedIds(all);

  };



  const handleClearSelection = () => {

    setSelectedIds(new Set());

  };



  const handleDeleteSelected = async () => {

    if (selectedIds.size === 0) return;

    const confirm = window.confirm(`Voulez-vous supprimer ${selectedIds.size} jeu(x) de votre bibliothèque ?`);

    if (!confirm) return;



    try {

      await invoke("delete_games", { ids: Array.from(selectedIds) });

      setSelectedIds(new Set());

      await loadAll();

      setToastNotice("Jeux supprimés de la bibliothèque.");

      setTimeout(() => setToastNotice(null), 3000);

    } catch (err) {

      console.error("Delete error:", err);

    }

  };



  const handleDeleteSingle = async (id: string) => {

    if (!window.confirm("Supprimer ce jeu de la bibliothèque ?")) return;

    try {

      await invoke("delete_game", { id });

      setInspectGame(null);

      await loadAll();

    } catch (err) {

      console.error("Delete error:", err);

    }

  };



  // MODAL ADD

  const handleOpenAddModal = () => {

    setFormName("");

    setFormPath("");

    setFormArgs("");

    setFormAppId("");

    setFormBannerUrl("");

    setSteamResults([]);

    setShowModal(true);

  };



  const handleSearchSteam = async (val: string) => {

    setFormName(val);

    if (val.trim().length < 2) {

      setSteamResults([]);

      return;

    }

    try {

      setSearchingSteam(true);

      const res = await invoke<SteamSearchResult[]>("search_steam_games", { query: val });

      setSteamResults(res.slice(0, 5));

    } catch {

      // ignore

    } finally {

      setSearchingSteam(false);

    }

  };



  const handleSelectSteamResult = (sr: SteamSearchResult) => {

    setFormName(sr.name);

    setFormAppId(sr.appid.toString());

    setFormBannerUrl(sr.header_image);

    setSteamResults([]);

  };



  const handleSaveModal = async (e: React.FormEvent) => {

    e.preventDefault();

    if (!formName.trim() || !formPath.trim()) return;



    try {

      await invoke("add_game", {

        name: formName.trim(),

        path: formPath.trim(),

        arguments: formArgs.trim() || null,

        steamAppid: formAppId.trim() || null,

        bannerUrl: formBannerUrl.trim() || null

      });

      setShowModal(false);

      await pollCrashCheck();

      loadAll();

    } catch (err: any) {

      alert(`Erreur : ${err}`);

    }

  };



  const fetchOstStatus = async () => {

    try {

      const res = await invoke<OpenSteamToolStatus>("get_opensteamtool_hook_status");

      setOstStatus(res);

    } catch (e) {

      console.error("Failed to query OST status:", e);

    }

  };



  const handleInstallOst = async () => {

    await checkDllIntegrity();

    await fetchOstStatus();

  };



  const handleUninstallOst = async () => {

    try {

      const msg = await invoke<string>("uninstall_opensteamtool_hook");

      setToastNotice(msg);

      setTimeout(() => setToastNotice(null), 3500);

      await fetchOstStatus();

    } catch (err: any) {

      setToastNotice(`Erreur: ${err}`);

      setTimeout(() => setToastNotice(null), 3500);

    }

  };



  // SETTINGS HANDLERS

  const handleSaveSettings = async (newSettings: Settings) => {

    setSettings(newSettings);

    try {

      await invoke("save_settings", { settings: newSettings });

    } catch (err) {

      console.error("Failed to save settings:", err);

    }

  };



  const handleChangeManifestServer = async (server: string) => {

    try {

      setManifestServer(server);

      await invoke("set_opensteamtool_server", { url: server });

      setToastNotice(`Serveur de manifest basculé sur ${server}`);

      setTimeout(() => setToastNotice(null), 3000);

    } catch (err) {

      console.error("Failed to update manifest server:", err);

    }

  };



  // STEAM GENERATOR

  const extractSteamAppId = (val: string): string | null => {

    const trimmed = val.trim();

    const urlMatch = trimmed.match(/(?:\/app\/|\/apps\/|store\/)(\d+)/i);

    if (urlMatch && urlMatch[1]) return urlMatch[1];

    const parenMatch = trimmed.match(/\((\d+)\)$/);

    if (parenMatch && parenMatch[1]) return parenMatch[1];

    if (/^\d+$/.test(trimmed)) return trimmed;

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

        appid: target,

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

    const linkMatch = trimmed.match(/(?:\/app\/|\/apps\/|store\/)(\d+)/i);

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

  };



  const handleFileDrop = (e: React.DragEvent<HTMLDivElement>) => {

    e.preventDefault();

    if (e.dataTransfer.files && e.dataTransfer.files[0]) {

      processLuaFile(e.dataTransfer.files[0]);

    }

  };



  const handleFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {

    if (e.target.files && e.target.files[0]) {

      processLuaFile(e.target.files[0]);

    }

  };



  const processLuaFile = (file: File) => {

    if (!file.name.endsWith(".lua")) {

      alert("Seuls les fichiers .lua sont acceptés");

      return;

    }

    setGenFileName(file.name);

    const id = file.name.replace(".lua", "");

    if (!genAppId) {

      setGenAppId(id);

    }

    const reader = new FileReader();

    reader.onload = (event) => {

      const content = event.target?.result as string;

      setGenCustomLua(content);

    };

    reader.readAsText(file);

  };



  

  const handleCheckLatestManifest = async (targetDepot?: string) => {

    const depot = targetDepot || luaDepotId || inspectGame?.steam_appid;

    if (!depot) return;

    try {

      setCheckingManifest(true);

      const res = await fetch(`https://manifest.steam.run/api/manifest/${depot.trim()}`);

      if (res.ok) {

        const data = await res.json();

        if (data && data.content) {

          setLatestManifest(data.content);

          setLuaManifestId(data.content);

        } else {

          setToastNotice("Aucune mise à jour trouvée sur SteamRun pour ce dépôt.");

          setTimeout(() => setToastNotice(null), 3000);

        }

      }

    } catch (err) {

      console.warn("Error fetching latest manifest:", err);

    } finally {

      setCheckingManifest(false);

    }

  };



  const handleOpenDrawer = async (game: Game) => {

    setInspectGame(game);

    setEditingPathValue(game.path);

    setPathSaveSuccess(false);

    setLuaConfig(null);

    setLuaDepotId("");

    setLuaManifestId("");

        setLuaEditMode(false);

    setLatestManifest(null);



    if (game.steam_appid) {

      try {

        const cfg = await invoke<LuaConfigFile>("get_game_lua", { appid: game.steam_appid });

        setLuaConfig(cfg);

        setLuaRawContent(cfg.content);

        // Pre-fill depot and manifest if present in content

        const m = cfg.content.match(/setManifestid\(\s*(\d+)\s*,\s*["'](\d+)["']/);

        if (m) {

          setLuaDepotId(m[1]);

          setLuaManifestId(m[2]);

        } else {

          // Check addappid depot

          const d = cfg.content.match(/addappid\(\s*(\d+)\s*,\s*1/);

          if (d) setLuaDepotId(d[1]);

        }

      } catch (err) {

        console.warn("Could not load lua config:", err);

      }

    }

  };



  const handleUpdateManifest = async () => {

    if (!inspectGame?.steam_appid || !luaDepotId.trim() || !luaManifestId.trim()) {

      setToastNotice("Veuillez renseigner le DepotID et le ManifestID.");

      setTimeout(() => setToastNotice(null), 3000);

      return;

    }

    try {

      setLuaSaving(true);

      const res = await invoke<string>("set_game_manifest", {

        appid: inspectGame.steam_appid,

        depotId: luaDepotId.trim(),

        manifestId: luaManifestId.trim()

      });

      setToastNotice(res);

      setTimeout(() => setToastNotice(null), 4000);

      // Reload lua config

      const cfg = await invoke<LuaConfigFile>("get_game_lua", { appid: inspectGame.steam_appid });

      setLuaConfig(cfg);

      setLuaRawContent(cfg.content);

    } catch (err) {

      console.error("Save manifest error:", err);

      setToastNotice(`Erreur : ${err}`);

      setTimeout(() => setToastNotice(null), 4000);

    } finally {

      setLuaSaving(false);

    }

  };



  const handleSaveRawLua = async () => {

    if (!luaConfig) return;

    try {

      setLuaSaving(true);

      await invoke("save_game_lua", {

        filePath: luaConfig.file_path,

        content: luaRawContent

      });

      setToastNotice("Fichier Lua enregistré avec succès.");

      setTimeout(() => setToastNotice(null), 3000);

          setLuaEditMode(false);

    setLatestManifest(null);

      const cfg = await invoke<LuaConfigFile>("get_game_lua", { appid: inspectGame!.steam_appid! });

      setLuaConfig(cfg);

    } catch (err) {

      console.error("Save lua error:", err);

      setToastNotice(`Erreur : ${err}`);

      setTimeout(() => setToastNotice(null), 4000);

    } finally {

      setLuaSaving(false);

    }

  };



  // Updater: checked during the boot sequence (splash screen).



  const checkForUpdates = async (showNotice = true, repoOverride?: string | null): Promise<UpdateInfo | null> => {

    try {

      setIsCheckingUpdate(true);

      const info = await invoke<UpdateInfo>("check_launcher_update", {

        repo: repoOverride || settings.github_repo || "reduro/0xst4ck"

      });

      setUpdateInfo(info);

      if (info.update_available) {

        setUpdateBannerDismissed(false);

      } else if (showNotice) {

        setToastNotice(t.settings.upToDateMsg);

        setTimeout(() => setToastNotice(null), 3000);

      }

      return info;

    } catch (err) {

      if (showNotice) {

        setToastNotice(`Erreur vérification MAJ : ${err}`);

        setTimeout(() => setToastNotice(null), 4000);

      }

      return null;

    } finally {

      setIsCheckingUpdate(false);

    }

  };



  const handleInstallUpdate = async () => {

    if (!updateInfo?.download_url) return;

    try {

      setIsUpdating(true);

      setToastNotice(t.updater.downloadingUpdate);

      await invoke("download_launcher_update", {

        downloadUrl: updateInfo.download_url

      });

      setToastNotice(t.updater.updateLaunched);

      setTimeout(async () => {

        await invoke("exit_launcher");

      }, 1200);

    } catch (err) {

      setIsUpdating(false);

      setToastNotice(`Erreur installation MAJ : ${err}`);

      setTimeout(() => setToastNotice(null), 4000);

    }

  };



  const handleRescanRuntime = async (game: Game) => {

    try {

      setToastNotice("Analyse approfondie des dépendances en cours...");

      const runtime = await invoke<NetworkRuntime>("scan_game_runtime", { path: game.path });

      const updatedGame: Game = {

        ...game,

        requires_photon: runtime.photon,

        network_runtime: runtime

      };

      await invoke("update_game", { game: updatedGame });

      setInspectGame(updatedGame);

      await loadAll();

      setToastNotice(`Diagnostic mis à jour : ${runtime.requirements_summary}`);

      setTimeout(() => setToastNotice(null), 3500);

    } catch (err) {

      console.error("Rescan failed:", err);

    }

  };



  // Metrics

  const totalPlaytimeSeconds = games.reduce((acc, g) => acc + (g.playtime || 0), 0);

  const totalPlaytimeHours = (totalPlaytimeSeconds / 3600).toFixed(1);



  const recentGames = useMemo(() => {

    return [...games]

      .filter((g) => (g.last_played || 0) > 0)

      .sort((a, b) => b.last_played - a.last_played)

      .slice(0, 8);

  }, [games]);



  const heroGame = recentGames[0] ?? null;

  const playedThisWeek = useMemo(() => {
    const weekAgo = Date.now() / 1000 - 7 * 24 * 3600;
    return games.filter((g) => (g.last_played || 0) > weekAgo).length;
  }, [games]);

  // Hero background + logo of the last played game (home page)
  const [homeArt, setHomeArt] = useState<{ hero?: string | null; logo?: string | null } | null>(null);

  useEffect(() => {
    setHomeArt(null);
    const appid = heroGame?.steam_appid;
    if (!appid) return;
    let cancelled = false;
    invoke<{ hero?: string | null; logo?: string | null }>("get_game_artwork", { appid })
      .then((art) => !cancelled && setHomeArt(art))
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, [heroGame?.steam_appid]);

  const photonGames = useMemo(() => {

    return games.filter((g) => g.requires_photon || g.network_runtime?.photon);

  }, [games]);



  const eosGames = useMemo(() => {

    return games.filter((g) => g.network_runtime?.eos);

  }, [games]);



  const filteredGames = useMemo(() => {

    return games

      .filter((g) => {

        const matchesSearch = g.name.toLowerCase().includes(searchQuery.toLowerCase());

        if (!matchesSearch) return false;

        if (filterMode === "recent") return (g.last_played || 0) > 0;

        if (filterMode === "photon") return g.requires_photon || g.network_runtime?.photon;

        if (filterMode === "eos") return g.network_runtime?.eos;

        if (filterMode === "uninstalled") return false;

        return true;

      })

      .sort((a, b) => {

        if (filterMode === "recent") return (b.last_played || 0) - (a.last_played || 0);

        return a.name.localeCompare(b.name);

      });

  }, [games, searchQuery, filterMode]);

  const filteredUninstalled = useMemo(() => {
    if (filterMode !== "all" && filterMode !== "uninstalled") return [];
    const q = searchQuery.toLowerCase();
    return uninstalledGames.filter((g) => g.name.toLowerCase().includes(q));
  }, [uninstalledGames, searchQuery, filterMode]);

  const handleInstallSteam = async (app: SteamLibraryApp) => {
    try {
      await invoke("install_steam_game", { appid: app.appid });
      setToastNotice(`Choisis le disque d'installation de « ${app.name} » dans la fenêtre Steam.`);
      // Next focus / tick re-checks right away so the game shows up once installed.
      lastSteamSync.current = 0;
    } catch (err) {
      setToastNotice(`Erreur : ${err}`);
    }
    setTimeout(() => setToastNotice(null), 4500);
  };



  const formatPlaytime = (seconds: number) => {

    if (!seconds) return "0 min";

    if (seconds < 3600) return `${Math.round(seconds / 60)} min`;

    const h = (seconds / 3600).toFixed(1);

    return `${h} h`;

  };



  return (

    <div className="launcher-root" style={{ flexDirection: "column" }}>

      {/* GITHUB AUTO-UPDATE BANNER */}

      {updateInfo?.update_available && !updateBannerDismissed && (

        <div className="update-banner">

          <div className="update-banner-text">

            <span>🚀</span>

            <strong>{t.updater.bannerNotice}</strong>

            <span className="update-version-tag">v{updateInfo.latest_version}</span>

            {updateInfo.release_name && <span className="update-rel-name">({updateInfo.release_name})</span>}

          </div>

          <div style={{ display: "flex", gap: "8px", alignItems: "center" }}>

            <button

              type="button"

              className="btn-update-action"

              onClick={handleInstallUpdate}

              disabled={isUpdating}

            >

              <Download size={14} />

              <span>{isUpdating ? t.updater.downloadingUpdate : t.updater.bannerBtn}</span>

            </button>

            <button

              type="button"

              className="btn-update-close"

              onClick={() => setUpdateBannerDismissed(true)}

            >

              <X size={15} />

            </button>

          </div>

        </div>

      )}



      <div style={{ display: "flex", flex: 1, overflow: "hidden" }}>

      {/* SIDEBAR */}

      <aside className="sidebar">

        <div className="brand" data-tauri-drag-region>

          <img src="/favicon.ico" alt="Logo" className="brand-logo" />

          <div>

            <div className="brand-name">Clemtout</div>

            <div className="brand-sub">Launcher <AppVersion /></div>

          </div>

        </div>



        <nav className="nav">

          <button

            className={`nav-item ${activeTab === "home" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("home");

            }}

          >

            <Home size={18} />

            <span>{t.nav.home}</span>

          </button>



          <button

            className={`nav-item ${activeTab === "library" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("library");

            }}

          >

            <Layers size={18} />

            <span>{t.nav.library}</span>

            <span className="nav-badge">{games.length}</span>

          </button>







          <button

            className={`nav-item ${activeTab === "generate" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("generate");

            }}

          >

            <FileCode size={18} />

            <span>{t.nav.generate}</span>

          </button>



          <button

            className={`nav-item ${activeTab === "guide" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("guide");

            }}

          >

            <BookOpen size={18} />

            <span>{t.nav.guide}</span>

          </button>



          <button

            className={`nav-item ${activeTab === "diagnostic" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("diagnostic");

            }}

          >

            <Activity size={18} />

            <span>Diagnostic</span>

          </button>



          <button

            className={`nav-item ${activeTab === "settings" && !inspectGame ? "active" : ""}`}

            onClick={() => {

              setInspectGame(null);

              setActiveTab("settings");

            }}

          >

            <SettingsIcon size={18} />

            <span>{t.nav.settings}</span>

          </button>

        </nav>



        

      </aside>



      {/* MAIN VIEW */}

      <main className="main">

        {/* TOPBAR */}

        <header className="topbar" data-tauri-drag-region>

          <div className="topbar-title" data-tauri-drag-region>

            {inspectGame ? (

              <span className="details-nav-title">{t.topbar.gameDetails}</span>

            ) : (

              <>

                {activeTab === "home" && t.topbar.welcome}

                {activeTab === "library" && t.topbar.library}

                {activeTab === "generate" && t.topbar.generate}

                {activeTab === "guide" && t.topbar.guide}

                {activeTab === "diagnostic" && "Diagnostic"}
                {activeTab === "settings" && t.topbar.settings}

              </>

            )}

          </div>



          <WindowControls />
          </header>



        {/* TOAST NOTIFICATION */}

        {(launchStep || toastNotice) && (

          <div className="status-toast">

            {launchStep && <div className="toast-spinner"></div>}

            <span>{launchStep || toastNotice}</span>

          </div>

        )}



        {/* CONTENT PAGES */}

        <div className="content">

          {/* VIEW: GAME DETAILS (FULL CLEAN PAGE LIKE OLD LAUNCHER) */}

          {inspectGame ? (

            <div className="page active details-view">

              {/* HERO: Steam artwork + logo, play button and quick stats */}
              <section className="game-hero">
                <div
                  className="game-hero-bg"
                  style={{
                    backgroundImage: (() => {
                      const src = gameArt?.hero
                        ? bannerSrc(gameArt.hero)
                        : inspectGame.banner
                        ? bannerImages[inspectGame.banner]
                        : "";
                      return src ? `url("${src}")` : undefined;
                    })(),
                  }}
                />
                <div className="game-hero-shade" />

                <button className="btn-back hero-back" onClick={() => setInspectGame(null)}>
                  <ArrowLeft size={16} />
                  <span>{t.actions.back}</span>
                </button>

                <div className="game-hero-content">
                  {gameArt?.logo ? (
                    <img className="game-hero-logo" src={bannerSrc(gameArt.logo)} alt={inspectGame.name} />
                  ) : (
                    <h1 className="details-heading game-hero-title">{inspectGame.name}</h1>
                  )}

                  <div className="game-hero-bar">
                    <button
                      className="btn-launch-primary hero-play"
                      onClick={() => handleLaunchGame(inspectGame, "spacewar")}
                      disabled={launchingGameId === inspectGame.id}
                    >
                      <Play fill="white" size={20} />
                      <span>{t.actions.play}</span>
                    </button>

                    <div className="hero-stat">
                      <Clock size={16} />
                      <div>
                        <span className="hero-stat-label">{t.gameDetails.totalPlaytime}</span>
                        <span className="hero-stat-value">{formatPlaytime(inspectGame.playtime)}</span>
                      </div>
                    </div>

                    {(inspectGame.last_played || 0) > 0 && (
                      <div className="hero-stat">
                        <Calendar size={16} />
                        <div>
                          <span className="hero-stat-label">Dernière session</span>
                          <span className="hero-stat-value">
                            {new Date(inspectGame.last_played * 1000).toLocaleDateString(lang, {
                              day: "numeric",
                              month: "short",
                              year: "numeric",
                            })}
                          </span>
                        </div>
                      </div>
                    )}

                    <span
                      className={`runtime-tag hero-runtime ${
                        inspectGame.requires_photon || inspectGame.network_runtime?.photon
                          ? "photon-tag"
                          : inspectGame.network_runtime?.eos
                          ? "eos-tag"
                          : "spacewar-tag"
                      }`}
                    >
                      {inspectGame.requires_photon || inspectGame.network_runtime?.photon
                        ? "Photon P2P"
                        : inspectGame.network_runtime?.eos
                        ? "Epic Games (EOS)"
                        : "Steam 480"}
                    </span>
                  </div>
                </div>
              </section>

              <div className="details-columns">

                {/* RIGHT COLUMN: PATH & DIAGNOSTICS */}

                <div className="details-col-right">

                  <div className="details-card">

                    <h3>{t.gameDetails.location}</h3>

                    <div className="path-editor-box">

                      <input

                        type="text"

                        value={editingPathValue}

                        onChange={(e) => setEditingPathValue(e.target.value)}

                        placeholder="C:\Jeux\Game.exe"

                      />

                      <button

                        className="btn-save-path"

                        onClick={handleSaveChangedPath}

                      >

                        {pathSaveSuccess ? <Check size={16} /> : t.actions.save}

                      </button>

                    </div>



                    <div className="path-buttons-row">

                      <button

                        className="btn-toolbar"

                        onClick={(e) => handleOpenFolder(inspectGame.path, e)}

                      >

                        <FolderOpen size={15} />

                        <span>{t.actions.openFolder}</span>

                      </button>

                    </div>

                  </div>



                  <div className="details-card">

                    <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center" }}>

                      <h3>{t.gameDetails.networkConfig}</h3>

                      <div style={{ display: "flex", gap: "8px" }}>

                        <button

                          className="btn-toolbar"

                          style={{ padding: "5px 10px", fontSize: "12px" }}

                          onClick={() => handleRescanRuntime(inspectGame)}

                          title={t.actions.rescan}

                        >

                          <RefreshCw size={12} />

                          <span>{t.actions.rescan}</span>

                        </button>

                        <button

                          className="btn-toolbar"

                          style={{ padding: "5px 12px", fontSize: "12px" }}

                          onClick={() => setEditNetworkMode(!editNetworkMode)}

                        >

                          <span>{editNetworkMode ? t.actions.close : t.actions.modify}</span>

                        </button>

                      </div>

                    </div>



                    <div style={{ marginTop: "12px", display: "flex", alignItems: "center", gap: "10px" }}>

                      <span style={{ fontSize: "13px", color: "var(--text-muted)" }}>{t.gameDetails.appliedNetwork}</span>

                      <span className={`runtime-tag ${inspectGame.requires_photon || inspectGame.network_runtime?.photon ? "photon-tag" : inspectGame.network_runtime?.eos ? "eos-tag" : "spacewar-tag"}`}>

                        {inspectGame.requires_photon || inspectGame.network_runtime?.photon

                          ? "Photon P2P"

                          : inspectGame.network_runtime?.eos

                          ? "Epic Games (EOS)"

                          : "Standard Steam 480"}

                      </span>

                    </div>



                    {editNetworkMode && (

                      <div style={{ marginTop: "14px", display: "grid", gridTemplateColumns: "1fr 1fr 1fr", gap: "10px" }}>

                        <button

                          className={`btn-network-choice ${inspectGame.requires_photon || inspectGame.network_runtime?.photon ? "active" : ""}`}

                          onClick={() => handleSetNetworkMode("photon")}

                        >

                          <strong>Photon P2P</strong>

                          <span>{t.gameDetails.photonDesc}</span>

                        </button>

                        <button

                          className={`btn-network-choice ${inspectGame.network_runtime?.eos ? "active" : ""}`}

                          onClick={() => handleSetNetworkMode("eos")}

                        >

                          <strong>Epic Games</strong>

                          <span>{t.gameDetails.eosDesc}</span>

                        </button>

                        <button

                          className={`btn-network-choice ${!inspectGame.requires_photon && !inspectGame.network_runtime?.photon && !inspectGame.network_runtime?.eos ? "active" : ""}`}

                          onClick={() => handleSetNetworkMode("spacewar")}

                        >

                          <strong>Standard 480</strong>

                          <span>{t.gameDetails.spacewarDesc}</span>

                        </button>

                      </div>

                    )}

                  </div>



                  {/* LUA & MANIFEST CONFIGURATION */}

                  <div className="details-card lua-card">

                    <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center" }}>

                      <h3>{t.gameDetails.updatesTitle}</h3>

                      <button

                        className="btn-toolbar"

                        style={{ padding: "4px 10px", fontSize: "12px" }}

                        onClick={() => setLuaEditMode(!luaEditMode)}

                      >

                        <FileCode size={13} />

                        <span>{luaEditMode ? t.gameDetails.simpleMode : t.gameDetails.editRawLua}</span>

                      </button>

                    </div>



                    {luaConfig ? (

                      <div style={{ marginTop: "12px" }}>

                        <div style={{ fontSize: "12px", color: "var(--text-muted)", marginBottom: "12px", wordBreak: "break-all" }}>

                          Fichier : <code>{luaConfig.file_path}</code>

                        </div>



                        {!luaEditMode ? (

                          <div style={{ display: "flex", flexDirection: "column", gap: "10px" }}>

                            <div style={{ display: "grid", gridTemplateColumns: "1fr 2fr", gap: "10px" }}>

                              <div>

                                <label style={{ fontSize: "12px", color: "var(--text-muted)", display: "block", marginBottom: "4px" }}>

                                  Depot ID

                                </label>

                                <input

                                  type="text"

                                  className="form-input"

                                  style={{ width: "100%", padding: "8px", background: "rgba(0,0,0,0.3)", border: "1px solid var(--border)", borderRadius: "6px", color: "white" }}

                                  placeholder="ex: 4954911"

                                  value={luaDepotId}

                                  onChange={(e) => setLuaDepotId(e.target.value)}

                                />

                              </div>

                              <div>

                                <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center", marginBottom: "4px" }}>

                                  <label style={{ fontSize: "12px", color: "var(--text-muted)" }}>

                                    Manifest ID (Version / MAJ)

                                  </label>

                                  <button

                                    type="button"

                                    onClick={() => handleCheckLatestManifest()}

                                    disabled={checkingManifest || !luaDepotId.trim()}

                                    style={{

                                      background: "transparent",

                                      border: "none",

                                      color: "var(--accent)",

                                      fontSize: "11px",

                                      cursor: "pointer",

                                      display: "flex",

                                      alignItems: "center",

                                      gap: "4px",

                                      padding: "0 2px"

                                    }}

                                  >

                                    <RefreshCw size={11} className={checkingManifest ? "animate-spin" : ""} />

                                    <span>{t.gameDetails.checkLatest}</span>

                                  </button>

                                </div>

                                <input

                                  type="text"

                                  className="form-input"

                                  style={{ width: "100%", padding: "8px", background: "rgba(0,0,0,0.3)", border: "1px solid var(--border)", borderRadius: "6px", color: "white" }}

                                  placeholder="ex: 7350154011825042241"

                                  value={luaManifestId}

                                  onChange={(e) => setLuaManifestId(e.target.value)}

                                />

                              </div>

                            </div>



                            {latestManifest && (

                              <div style={{ background: "rgba(56, 189, 248, 0.1)", border: "1px solid rgba(56, 189, 248, 0.3)", borderRadius: "6px", padding: "8px 12px", fontSize: "12px", display: "flex", justifyContent: "space-between", alignItems: "center" }}>

                                <span>{t.gameDetails.latestFound} <strong>{latestManifest}</strong></span>

                                {luaManifestId !== latestManifest ? (

                                  <button

                                    type="button"

                                    className="btn-toolbar"

                                    style={{ padding: "4px 10px", fontSize: "11px", background: "#10b981", color: "white" }}

                                    onClick={() => setLuaManifestId(latestManifest)}

                                  >

                                    {t.gameDetails.installVersion}

                                  </button>

                                ) : (

                                  <span style={{ color: "#10b981" }}>À jour</span>

                                )}

                              </div>

                            )}



                            <button

                              className="btn-toolbar"

                              style={{ alignSelf: "flex-start", padding: "8px 16px", background: "var(--accent-strong)", color: "white" }}

                              onClick={handleUpdateManifest}

                              disabled={luaSaving}

                            >

                              <Check size={15} />

                              <span>{luaSaving ? t.gameDetails.saving : t.gameDetails.applyUpdate}</span>

                            </button>

                          </div>

                        ) : (

                          <div style={{ display: "flex", flexDirection: "column", gap: "10px" }}>

                            <textarea

                              rows={10}

                              style={{

                                width: "100%",

                                padding: "10px",

                                background: "#0d1117",

                                color: "var(--accent)",

                                fontFamily: "monospace",

                                fontSize: "12px",

                                border: "1px solid var(--border)",

                                borderRadius: "6px",

                                resize: "vertical"

                              }}

                              value={luaRawContent}

                              onChange={(e) => setLuaRawContent(e.target.value)}

                            />

                            <button

                              className="btn-toolbar"

                              style={{ alignSelf: "flex-start", padding: "8px 16px", background: "#10b981", color: "white" }}

                              onClick={handleSaveRawLua}

                              disabled={luaSaving}

                            >

                              <Check size={15} />

                              <span>{luaSaving ? t.gameDetails.saving : t.actions.save}</span>

                            </button>

                          </div>

                        )}

                      </div>

                    ) : (

                      <div style={{ marginTop: "10px", fontSize: "13px", color: "var(--text-muted)" }}>

                        {inspectGame.steam_appid

                          ? "Chargement de la configuration Lua..."

                          : "Ce jeu n'a pas d'AppID Steam configuré."}

                      </div>

                    )}

                  </div>



                  {/* ACHIEVEMENTS CARD */}

                  <div className="details-card achievements-card">

                    <div className="achievements-header">

                      <div className="achievements-title">

                        <Trophy size={18} color="#f59e0b" />

                        <span>Succès & Trophées</span>

                        {achievementsSummary && (

                          <span style={{ fontSize: "12px", color: "var(--text-muted)", fontWeight: "normal" }}>

                            ({achievementsSummary.unlocked} / {achievementsSummary.total})

                          </span>

                        )}

                      </div>

                      {achievementsSummary && (

                        <div style={{ fontSize: "13px", fontWeight: "bold", color: "var(--accent)" }}>

                          {achievementsSummary.percentage}%

                        </div>

                      )}

                    </div>



                    {loadingAchievements ? (

                      <div style={{ padding: "16px 0", color: "var(--text-muted)", fontSize: "13px" }}>

                        Chargement des succès...

                      </div>

                    ) : achievementsSummary && achievementsSummary.total > 0 ? (

                      <div>

                        {/* Progress bar */}

                        <div className="achievements-progress-bar-bg">

                          <div

                            className="achievements-progress-bar-fill"

                            style={{ width: `${achievementsSummary.percentage}%` }}

                          />

                        </div>



                        {/* Steam Sync Actions & Filters */}
                        <div className="achievements-toolbar">
                          <button
                            className="btn-ach-action unlock-all"
                            onClick={handleUnlockAllOnSteam}
                            title="Débloque tous les succès sur votre compte Steam réel"
                          >
                            <Zap size={13} /> Tout débloquer
                          </button>
                          <button
                            className="btn-ach-action reset-all"
                            onClick={handleResetAllAchievements}
                            title="Reverrouille et réinitialise tous les succès (Steam + local)"
                          >
                            <RotateCcw size={13} /> Tout reverrouiller
                          </button>
                          <button
                            className="btn-ach-action refresh"
                            onClick={handleRefreshAchievements}
                            title="Recharger depuis le cache officiel Steam"
                          >
                            <RefreshCw size={13} /> Rafraîchir
                          </button>
                        </div>

                        {/* Filters */}

                        <div className="achievements-filters">

                          <button

                            className={`btn-ach-filter ${achFilter === "all" ? "active" : ""}`}

                            onClick={() => setAchFilter("all")}

                          >

                            Tous ({achievementsSummary.total})

                          </button>

                          <button

                            className={`btn-ach-filter ${achFilter === "unlocked" ? "active" : ""}`}

                            onClick={() => setAchFilter("unlocked")}

                          >

                            Débloqués ({achievementsSummary.unlocked})

                          </button>

                          <button

                            className={`btn-ach-filter ${achFilter === "locked" ? "active" : ""}`}

                            onClick={() => setAchFilter("locked")}

                          >

                            Verrouillés ({achievementsSummary.total - achievementsSummary.unlocked})

                          </button>

                        </div>



                        {/* Grid */}

                        <div className="achievements-grid">
                          {achievementsSummary.achievements
                            .filter((ach) => {
                              if (achFilter === "unlocked") return ach.unlocked;
                              if (achFilter === "locked") return !ach.unlocked;
                              return true;
                            })
                            .map((ach) => (
                              <div
                                key={ach.apiname}
                                className={`achievement-item ${ach.unlocked ? "unlocked" : "locked"}`}
                                onClick={() => handleToggleAchievement(ach.apiname, ach.unlocked)}
                                title={ach.unlocked ? "Cliquer pour reverrouiller" : "Cliquer pour débloquer sur Steam"}
                              >
                                <div className="achievement-icon-box">
                                  {ach.icon ? (
                                    <img
                                      src={ach.unlocked ? ach.icon : (ach.icon_gray || ach.icon)}
                                      alt={ach.name}
                                      className={`achievement-icon-img ${!ach.unlocked ? "locked" : ""}`}
                                    />
                                  ) : (
                                    <Trophy size={20} color={ach.unlocked ? "#34d399" : "#666"} />
                                  )}
                                </div>
                                <div className="achievement-info">
                                  <div className="achievement-name">{ach.name}</div>
                                  <div className="achievement-desc">{ach.description || ach.apiname}</div>
                                </div>
                                <div style={{ display: "flex", alignItems: "center", paddingLeft: "8px" }}>
                                  <span className={`achievement-pill ${ach.unlocked ? "unlocked" : "locked"}`}>
                                    {ach.unlocked ? "Débloqué" : "Verrouillé"}
                                  </span>
                                </div>
                              </div>
                            ))}
                        </div>
                      </div>
                    ) : (

                      <div style={{ color: "var(--text-muted)", fontSize: "13px", padding: "10px 0" }}>

                        {inspectGame.steam_appid

                          ? "Aucun succès répertorié pour ce titre ou schéma introuvable."

                          : "Configurez l'AppID Steam de ce jeu pour activer les succès."}

                      </div>

                    )}

                  </div>



                  <div className="details-danger-zone">

                    {inspectGame.steam_appid && /[\\/]steamapps[\\/]common[\\/]/i.test(inspectGame.path) && (
                      <button
                        className="btn-delete-game"
                        onClick={async () => {
                          try {
                            await invoke("uninstall_steam_game", { appid: inspectGame.steam_appid });
                            setToastNotice("Confirme la désinstallation dans Steam. Le jeu disparaîtra du launcher ensuite.");
                            // Re-check as soon as the user comes back to the launcher.
                            lastSteamSync.current = 0;
                          } catch (err) {
                            setToastNotice(`Erreur : ${err}`);
                          }
                          setTimeout(() => setToastNotice(null), 4500);
                        }}
                      >
                        <Download size={15} style={{ transform: "rotate(180deg)" }} />
                        <span>{t.actions.uninstallSteam}</span>
                      </button>
                    )}

                    <button

                      className="btn-delete-game"

                      onClick={() => handleDeleteSingle(inspectGame.id)}

                    >

                      <Trash2 size={15} />

                      <span>{t.actions.deleteGame}</span>

                    </button>

                  </div>

                </div>

              </div>

            </div>

          ) : (

            <>

              {/* TAB 1: ACCUEIL (HOME) */}

              {activeTab === "home" && (
                <div className="page active home-page">
                  {/* HERO: continue the last played game */}
                  {heroGame ? (
                    <section className="home-hero" onClick={() => handleOpenDrawer(heroGame)}>
                      <div
                        className="home-hero-bg"
                        style={{
                          backgroundImage: (() => {
                            const src = homeArt?.hero
                              ? bannerSrc(homeArt.hero)
                              : heroGame.banner
                              ? bannerImages[heroGame.banner]
                              : "";
                            return src ? `url("${src}")` : undefined;
                          })(),
                        }}
                      />
                      <div className="home-hero-shade" />
                      <div className="home-hero-content">
                        <span className="home-hero-eyebrow">Reprendre</span>
                        {homeArt?.logo ? (
                          <img className="home-hero-logo" src={bannerSrc(homeArt.logo)} alt={heroGame.name} />
                        ) : (
                          <h1 className="home-hero-title">{heroGame.name}</h1>
                        )}
                        <div className="home-hero-bar">
                          <button
                            className="btn-launch-primary hero-play"
                            onClick={(e) => {
                              e.stopPropagation();
                              handleLaunchGame(heroGame);
                            }}
                            disabled={launchingGameId === heroGame.id}
                          >
                            <Play fill="white" size={18} />
                            <span>{t.actions.play}</span>
                          </button>
                          <div className="hero-stat">
                            <Clock size={16} />
                            <div>
                              <span className="hero-stat-label">{t.gameDetails.totalPlaytime}</span>
                              <span className="hero-stat-value">{formatPlaytime(heroGame.playtime)}</span>
                            </div>
                          </div>
                          <div className="hero-stat">
                            <Calendar size={16} />
                            <div>
                              <span className="hero-stat-label">Dernière session</span>
                              <span className="hero-stat-value">
                                {new Date(heroGame.last_played * 1000).toLocaleDateString(lang, {
                                  day: "numeric",
                                  month: "short",
                                })}
                              </span>
                            </div>
                          </div>
                        </div>
                      </div>
                    </section>
                  ) : (
                    <section className="home-hero home-hero-empty">
                      <div className="home-hero-shade" />
                      <div className="home-hero-content">
                        <span className="home-hero-eyebrow">Clemtout Launcher</span>
                        <h1 className="home-hero-title">{t.home.welcomeTitle}</h1>
                        <p className="home-hero-sub">{t.home.welcomeSubtitle}</p>
                      </div>
                    </section>
                  )}

                  {/* STATS */}
                  <div className="home-stats">
                    <div className="home-stat">
                      <span className="home-stat-icon"><Gamepad2 size={18} /></span>
                      <div>
                        <div className="home-stat-value">{games.length}</div>
                        <div className="home-stat-label">Jeux installés</div>
                      </div>
                    </div>
                    <div className="home-stat">
                      <span className="home-stat-icon"><Clock size={18} /></span>
                      <div>
                        <div className="home-stat-value">{totalPlaytimeHours} h</div>
                        <div className="home-stat-label">{t.home.totalPlaytime}</div>
                      </div>
                    </div>
                    <div className="home-stat">
                      <span className="home-stat-icon"><Download size={18} /></span>
                      <div>
                        <div className="home-stat-value">{uninstalledGames.length}</div>
                        <div className="home-stat-label">Non installés</div>
                      </div>
                    </div>
                    <div className="home-stat">
                      <span className="home-stat-icon"><Calendar size={18} /></span>
                      <div>
                        <div className="home-stat-value">{playedThisWeek}</div>
                        <div className="home-stat-label">Joués cette semaine</div>
                      </div>
                    </div>
                  </div>

                  {/* QUICK ACTIONS */}
                  <div className="home-actions">
                    <button className="home-action" onClick={handleImportSteam} disabled={isImportingSteam}>
                      <span className="home-action-icon"><RefreshCw size={18} className={isImportingSteam ? "spin" : ""} /></span>
                      <span className="home-action-text">
                        <strong>{isImportingSteam ? t.home.importingSteam : "Synchroniser Steam"}</strong>
                        <span>Ajoute tes nouveaux jeux installés</span>
                      </span>
                    </button>
                    <button className="home-action" onClick={handleOpenAddModal}>
                      <span className="home-action-icon"><Plus size={18} /></span>
                      <span className="home-action-text">
                        <strong>{t.home.addGameManual}</strong>
                        <span>Un jeu hors Steam, avec son .exe</span>
                      </span>
                    </button>
                    <button
                      className="home-action"
                      onClick={() => {
                        setInspectGame(null);
                        setActiveTab("library");
                      }}
                    >
                      <span className="home-action-icon"><Layers size={18} /></span>
                      <span className="home-action-text">
                        <strong>{t.nav.library}</strong>
                        <span>{games.length + uninstalledGames.length} jeux au total</span>
                      </span>
                    </button>
                  </div>

                  {/* RECENTLY PLAYED (hero excluded) */}
                  {recentGames.length > 1 && (
                    <div className="home-section">
                      <h2 className="section-title">
                        <Clock size={18} />
                        <span>{t.home.recentGames}</span>
                      </h2>
                      <div className="games-grid home-recent-grid">
                        {recentGames.slice(1).map((game) => (
                          <GameCard
                            key={`recent-${game.id}`}
                            name={game.name}
                            cover={coverFor(game.steam_appid)}
                            banner={game.banner ? bannerImages[game.banner] : undefined}
                            meta={
                              <>
                                <Clock size={12} />
                                <span>{formatPlaytime(game.playtime)}</span>
                              </>
                            }
                            onOpen={() => handleOpenDrawer(game)}
                            onPrimary={() => handleLaunchGame(game)}
                            primaryLabel={`${t.actions.play} ${game.name}`}
                          />
                        ))}
                      </div>
                    </div>
                  )}
                </div>
              )}

              {/* TAB 2: BIBLIOTHÈQUE */}

              {activeTab === "library" && (

                <div className="page active">

                  <div className="toolbar">

                    <div className="search-box">

                      <Search size={18} className="search-icon" />

                      <input

                        type="text"

                        placeholder={t.library.searchPlaceholder}

                        value={searchQuery}

                        onChange={(e) => setSearchQuery(e.target.value)}

                      />

                    </div>



                    {/* Filter Buttons */}

                    <div className="filter-buttons">

                      <button

                        className={`filter-btn ${filterMode === "all" ? "active" : ""}`}

                        onClick={() => setFilterMode("all")}

                      >

                        {t.library.filterAll} ({games.length + uninstalledGames.length})

                      </button>

                      <button

                        className={`filter-btn ${filterMode === "recent" ? "active" : ""}`}

                        onClick={() => setFilterMode("recent")}

                      >

                        {t.library.filterRecent} ({recentGames.length})

                      </button>

                      {photonGames.length > 0 && (

                        <button

                          className={`filter-btn ${filterMode === "photon" ? "active" : ""}`}

                          onClick={() => setFilterMode("photon")}

                        >

                          {t.library.filterPhoton} ({photonGames.length})

                        </button>

                      )}

                      {eosGames.length > 0 && (

                        <button

                          className={`filter-btn ${filterMode === "eos" ? "active" : ""}`}

                          onClick={() => setFilterMode("eos")}

                        >

                          {t.library.filterEos} ({eosGames.length})

                        </button>

                      )}

                      {uninstalledGames.length > 0 && (
                        <button
                          className={`filter-btn ${filterMode === "uninstalled" ? "active" : ""}`}
                          onClick={() => setFilterMode("uninstalled")}
                        >
                          {t.library.filterUninstalled} ({uninstalledGames.length})
                        </button>
                      )}

                    </div>



                    <div className="toolbar-actions">

                      <button

                        className="btn-toolbar"

                        onClick={handleImportSteam}

                        disabled={isImportingSteam}

                      >

                        <Download size={16} />

                        <span>{isImportingSteam ? t.home.importingSteam : t.home.importSteam}</span>

                      </button>



                      <button className="btn-toolbar btn-primary-add" onClick={handleOpenAddModal}>

                        <Plus size={16} />

                        <span>{t.actions.add}</span>

                      </button>

                    </div>

                  </div>



                  {/* SELECTION BAR */}

                  {selectedIds.size > 0 && (

                    <div className="selection-bar">

                      <span>{selectedIds.size} jeu(x) {t.library.selectedCount}</span>

                      <div style={{ display: "flex", gap: "8px" }}>

                        <button className="btn-sel-action" onClick={handleSelectAll}>

                          {t.actions.selectAll}

                        </button>

                        <button className="btn-sel-action" onClick={handleClearSelection}>

                          {t.actions.deselect}

                        </button>

                        <button className="btn-delete-selected" onClick={handleDeleteSelected}>

                          <Trash2 size={15} /> {t.actions.delete}

                        </button>

                      </div>

                    </div>

                  )}



                  {filteredGames.length === 0 && filteredUninstalled.length === 0 ? (

                    <div className="empty-state">

                      <Layers size={56} />

                      <p>{t.library.noGamesFound}</p>

                      <span className="empty-hint">{t.library.noGamesSub}</span>

                    </div>

                  ) : filteredGames.length > 0 && (

                    <div className="games-grid">

                      {filteredGames.map((game) => (
                        <GameCard
                          key={`${game.id}`}
                          name={game.name}
                          cover={coverFor(game.steam_appid)}
                          banner={game.banner ? bannerImages[game.banner] : undefined}
                          meta={
                            <>
                              <Clock size={12} />
                              <span>{formatPlaytime(game.playtime)}</span>
                            </>
                          }
                          onOpen={() => handleOpenDrawer(game)}
                          onPrimary={() => handleLaunchGame(game)}
                          primaryLabel={`${t.actions.play} ${game.name}`}
                          selected={selectedIds.has(game.id)}
                          selecting={selectedIds.size > 0}
                          onToggleSelect={(e) => handleToggleSelect(game.id, e)}
                        />
                      ))}

                    </div>

                  )}

                  {/* STEAM LIBRARY: NOT INSTALLED */}
                  {filteredUninstalled.length > 0 && (
                    <div className="uninstalled-section">
                      {filterMode === "all" && (
                        <h2 className="section-title">
                          <Download size={18} />
                          <span>{t.library.filterUninstalled}</span>
                          <span className="section-count">{filteredUninstalled.length}</span>
                        </h2>
                      )}
                      <div className="games-grid">
                        {filteredUninstalled.map((app) => (
                          <GameCard
                            key={`steam-${app.appid}`}
                            variant="uninstalled"
                            name={app.name}
                            cover={app.capsule ? bannerSrc(app.capsule) : undefined}
                            banner={app.banner ? bannerSrc(app.banner) : undefined}
                            badge={app.kind === "demo" ? "Démo" : undefined}
                            meta={
                              <>
                                <Download size={12} />
                                <span>{t.library.filterUninstalled}</span>
                              </>
                            }
                            onOpen={() => handleInstallSteam(app)}
                            onPrimary={() => handleInstallSteam(app)}
                            primaryLabel={t.actions.install}
                          />
                        ))}
                      </div>
                    </div>
                  )}

                </div>

              )}



              {/* TAB 3: GÉNÉRER STEAM */}

              {activeTab === "generate" && (

                <div className="page active generate-page">

                  <h1 className="page-heading">{t.generator.title}</h1>



                  <div className="generate-wrapper">

                    <div className="generate-card">

                      <div className="form-group" style={{ position: "relative" }}>

                        <label>{t.generator.searchSteamPlaceholder}</label>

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

                                <span style={{ fontSize: "11px", color: "var(--accent)", background: "rgba(56, 139, 253, 0.15)", padding: "3px 8px", borderRadius: "4px", flexShrink: 0 }}>

                                  AppID {sr.appid} • Générer

                                </span>

                              </div>

                            ))}

                          </div>

                        )}

                      </div>



                      <div

                        className="lua-drop-zone"

                        onDragOver={(e) => e.preventDefault()}

                        onDrop={handleFileDrop}

                        onClick={() => fileInputRef.current?.click()}

                      >

                        <input

                          type="file"

                          ref={fileInputRef}

                          style={{ display: "none" }}

                          accept=".lua"

                          onChange={handleFileChange}

                        />

                        <UploadCloud size={30} className="drop-icon" />

                        <div className="drop-title">

                          {genFileName ? genFileName : t.generator.dropLuaHint}

                        </div>

                        <div className="drop-hint">

                          {t.generator.help}

                        </div>

                      </div>



                      <button

                        className="btn-generate-main"

                        onClick={handleGenerateLua}

                        disabled={genGenerating || !genAppId.trim()}

                      >

                        <FileCode size={18} />

                        <span>{genGenerating ? t.generator.generating : t.generator.generateBtn}</span>

                      </button>



                      {genOutput && <div className="gen-alert-success">{genOutput}</div>}

                      {genError && <div className="gen-alert-error">{genError}</div>}

                    </div>

                  </div>

                </div>

              )}

              {/* TAB 4: GUIDE & TUTORIELS */}

              {activeTab === "guide" && (

                <GuidePage

                  language={lang}

                  onNavigate={(tab) => {

                    setInspectGame(null);

                    setActiveTab(tab);

                  }}

                />

              )}

              {/* TAB 5: PARAMÈTRES */}

              {activeTab === "settings" && (

                <div className="page active settings-page">
                  <header className="settings-header">
                    <h1 className="page-heading">{t.settings.title}</h1>
                    <p className="settings-subtitle">Langue, mises à jour, Steam et intégrations du launcher.</p>
                  </header>



                  <div className="settings-wrapper">

                    {/* CHOIX DE LA LANGUE */}

                    <div className="setting-card">

                      <div className="setting-head">
                        <span className="setting-icon"><Languages size={17} /></span>
                        <h3>{t.settings.languageTitle}</h3>
                      </div>

                      <p className="setting-desc">{t.settings.languageDesc}</p>

                      <div style={{ marginTop: "10px", maxWidth: "240px" }}>

                        <select

                          className="form-input"

                          value={settings.language}

                          onChange={(e) => handleSaveSettings({ ...settings, language: e.target.value })}

                        >

                          <option value="fr" style={{ background: "#14171d", color: "white" }}>Français</option>

                          <option value="en" style={{ background: "#14171d", color: "white" }}>English</option>

                          <option value="es" style={{ background: "#14171d", color: "white" }}>Español</option>

                          <option value="de" style={{ background: "#14171d", color: "white" }}>Deutsch</option>

                          <option value="ru" style={{ background: "#14171d", color: "white" }}>Русский</option>

                        </select>

                      </div>

                    </div>

                    {/* MISES À JOUR DU LAUNCHER */}

                    <div className="setting-card">

                      <div className="setting-head">
                        <span className="setting-icon"><Download size={17} /></span>
                        <h3>{t.settings.updatesTitle}</h3>
                      </div>

                      <p className="setting-desc">{t.settings.updatesDesc}</p>

                      

                      <div style={{ display: "flex", alignItems: "center", gap: "16px", marginTop: "12px", flexWrap: "wrap" }}>

                        <div style={{ fontSize: "13px" }}>

                          {t.settings.currentVersion} <strong>v{updateInfo?.current_version || "2.0.0"}</strong>

                        </div>

                        <button

                          type="button"

                          className="btn-toolbar"

                          onClick={() => checkForUpdates(true)}

                          disabled={isCheckingUpdate || isUpdating}

                        >

                          <RefreshCw size={13} className={isCheckingUpdate ? "animate-spin" : ""} />

                          <span>{isCheckingUpdate ? t.settings.checkingUpdates : t.settings.checkUpdatesBtn}</span>

                        </button>

                      </div>



                      {updateInfo?.update_available ? (

                        <div style={{ marginTop: "14px", background: "rgba(37, 99, 235, 0.15)", border: "1px solid rgba(59, 130, 246, 0.4)", borderRadius: "8px", padding: "14px 16px" }}>

                          <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center", flexWrap: "wrap", gap: "10px" }}>

                            <div>

                              <strong style={{ color: "var(--accent)", fontSize: "14px" }}>

                                {t.settings.updateAvailable} (v{updateInfo.latest_version})

                              </strong>

                              {updateInfo.release_name && (

                                <div style={{ fontSize: "12px", color: "var(--text-primary)", marginTop: "2px" }}>

                                  {updateInfo.release_name}

                                </div>

                              )}

                              {updateInfo.changelog && (

                                <div style={{ fontSize: "12px", color: "var(--text-muted)", marginTop: "6px", maxHeight: "90px", overflowY: "auto", whiteSpace: "pre-line" }}>

                                  {updateInfo.changelog}

                                </div>

                              )}

                            </div>

                            <button

                              type="button"

                              className="btn-toolbar"

                              style={{ background: "var(--accent-strong)", color: "white", padding: "9px 18px", fontWeight: "bold" }}

                              onClick={handleInstallUpdate}

                              disabled={isUpdating}

                            >

                              <Download size={14} />

                              <span>{isUpdating ? t.updater.downloadingUpdate : t.settings.installUpdateBtn}</span>

                            </button>

                          </div>

                        </div>

                      ) : (

                        <div style={{ marginTop: "10px", fontSize: "12px", color: "#10b981" }}>

                          ✓ {t.settings.upToDateMsg}

                        </div>

                      )}

                    </div>



                    {/* SERVEUR DE MANIFESTS */}

                    <div className="setting-card wide">

                      <div className="setting-head">
                        <span className="setting-icon"><Server size={17} /></span>
                        <h3>{t.settings.manifestServerTitle}</h3>
                      </div>

                      <p className="setting-desc">

                        {t.settings.manifestServerDesc}

                      </p>

                      <div className="server-choice-grid">
                        {[
                          { id: "20770407", label: "20770407 (Défaut)", url: "https://20770407.xyz/manifest/{depotId}/{gid}" },
                          { id: "sdm", label: "SDM", url: "https://steamapi.993499094.xyz/manifest/{depotId}/{gid}" },
                          { id: "manifestdex", label: "manifestdex", url: "https://manifest.manifestdex.com/{gid}" },
                          { id: "wudrm", label: "wudrm", url: "http://gmrc.wudrm.com/manifest/{gid}" },
                          { id: "steamrun", label: "steamrun", url: "https://manifest.steam.run/api/manifest/{gid}" },
                        ].map((srv) => (
                          <label
                            key={srv.id}
                            className={`server-option ${manifestServer === srv.id ? "selected" : ""}`}
                            onClick={() => handleChangeManifestServer(srv.id)}
                          >
                            <input
                              type="radio"
                              name="manifest_srv"
                              checked={manifestServer === srv.id}
                              onChange={() => {}}
                            />
                            <div>
                              <strong>{srv.label}</strong>
                              <div className="server-url">{srv.url}</div>
                            </div>
                          </label>
                        ))}
                      </div>

                    </div>
                    {/* HOOK OPENSTEAMTOOL UNIFIÉ */}

                    <div className="setting-card wide">

                      <div style={{ display: "flex", justifyContent: "space-between", alignItems: "flex-start", flexWrap: "wrap", gap: "12px" }}>

                        <div>

                          <h3 style={{ display: "flex", alignItems: "center", gap: "10px" }}>

                            <span>Hook OpenSteamTool (Steam)</span>

                            <span style={{

                              fontSize: "11px",

                              fontWeight: "bold",

                              padding: "2px 8px",

                              borderRadius: "4px",

                              background: ostStatus?.installed ? "rgba(16, 185, 129, 0.2)" : "rgba(239, 68, 68, 0.2)",

                              color: ostStatus?.installed ? "#10b981" : "#ef4444",

                              border: `1px solid ${ostStatus?.installed ? "rgba(16, 185, 129, 0.4)" : "rgba(239, 68, 68, 0.4)"}`

                            }}>

                              {ostStatus?.installed ? "Actif dans Steam" : "Inactif / Non installé"}

                            </span>

                          </h3>

                          <p className="setting-desc" style={{ marginTop: "4px" }}>

                            Intégration OpenSteamTool compilée avec <strong>fallback multi-fournisseurs automatique</strong> (SteamRun ➔ WuDRM).

                          </p>

                          {ostStatus?.steam_path && (

                            <div style={{ fontSize: "11px", color: "var(--text-muted)", marginTop: "6px" }}>

                              Cible Steam : <code>{ostStatus.steam_path}</code>

                            </div>

                          )}

                        </div>

                        <div style={{ display: "flex", gap: "8px", flexWrap: "wrap" }}>

                          <button

                            type="button"

                            className="btn-toolbar"

                            style={{ background: "var(--accent-strong)", color: "white", padding: "8px 14px" }}

                            onClick={handleInstallOst}

                            disabled={isSyncingDlls}

                          >

                            <RefreshCw size={13} className={isSyncingDlls ? "animate-spin" : ""} />

                            <span>{ostStatus?.installed ? "Resynchroniser le hook" : "Installer dans Steam"}</span>

                          </button>

                          {ostStatus?.installed && (

                            <button

                              type="button"

                              className="btn-toolbar"

                              style={{ background: "rgba(239, 68, 68, 0.15)", color: "#ef4444", border: "1px solid rgba(239, 68, 68, 0.3)", padding: "8px 14px" }}

                              onClick={handleUninstallOst}

                            >

                              <Trash2 size={13} />

                              <span>Désinstaller (Steam Vanilla)</span>

                            </button>

                          )}

                        </div>

                      </div>

                    </div>



                    {/* DISCORD RICH PRESENCE */}

                    <div className="setting-card">

                      <div className="setting-head">
                        <span className="setting-icon"><MessageCircle size={17} /></span>
                        <h3>Discord Rich Presence</h3>
                      </div>

                      <p className="setting-desc">

                        Affiche votre jeu en cours et votre activité Clemtout Launcher à vos amis Discord.

                      </p>

                      <div className="path-input-row" style={{ marginTop: "10px" }}>

                        <input

                          type="text"

                          value={settings.discord_client_id || ""}

                          placeholder="ID Client Discord personnalisée (laisser vide pour l'ID par défaut)"

                          onChange={(e) => handleSaveSettings({ ...settings, discord_client_id: e.target.value })}

                        />

                      </div>

                    </div>

                    {/* CONTRIBUTION BASE DE DONNÉES PARTAGÉE */}

                    <div className="setting-card">

                      <div
                        className="setting-head"
                        style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: "12px" }}
                      >
                        <div style={{ display: "flex", alignItems: "center", gap: "8px" }}>
                          <span className="setting-icon"><Database size={17} /></span>
                          <h3 style={{ margin: 0 }}>Contribuer à la base de données</h3>
                        </div>

                        <label
                          style={{
                            position: "relative",
                            display: "inline-block",
                            width: "44px",
                            height: "24px",
                            flexShrink: 0,
                            cursor: "pointer"
                          }}
                        >
                          <input
                            type="checkbox"
                            checked={settings.db_contribute_enabled}
                            onChange={(e) =>
                              handleSaveSettings({ ...settings, db_contribute_enabled: e.target.checked })
                            }
                            style={{ opacity: 0, width: 0, height: 0 }}
                          />
                          <span
                            style={{
                              position: "absolute",
                              inset: 0,
                              background: settings.db_contribute_enabled ? "#3fa864" : "#3a3a3a",
                              borderRadius: "999px",
                              transition: "background 180ms ease",
                              boxShadow: "inset 0 0 0 1px rgba(255,255,255,0.08)"
                            }}
                          />
                          <span
                            style={{
                              position: "absolute",
                              top: "3px",
                              left: settings.db_contribute_enabled ? "23px" : "3px",
                              width: "18px",
                              height: "18px",
                              background: "#fff",
                              borderRadius: "50%",
                              transition: "left 180ms ease",
                              boxShadow: "0 1px 3px rgba(0,0,0,0.35)"
                            }}
                          />
                        </label>
                      </div>

                      <p className="setting-desc">

                        À chaque lancement, Clemtout Launcher envoie anonymement les clés de dépôt des jeux que
                        vous possédez pour enrichir la base commune. Aucune donnée personnelle, uniquement les
                        paires (appid, depot_id, clé).

                      </p>

                    </div>

                    {/* SANTÉ DES SOURCES MANIFEST */}

                    <div className="setting-card">

                      <div className="setting-head">
                        <span className="setting-icon"><Server size={17} /></span>
                        <h3>Santé des sources de manifest</h3>
                      </div>

                      <p className="setting-desc">
                        Le launcher surveille les 5 fournisseurs OpenSteamTool toutes les 5 min et bascule automatiquement sur le plus rapide si celui configuré tombe. Lance un test ponctuel pour voir leur état en direct.
                      </p>

                      <div style={{ display: "flex", gap: "8px", marginTop: "12px", flexWrap: "wrap" }}>
                        <button
                          className="btn-toolbar"
                          disabled={manifestHealthLoading}
                          onClick={async () => {
                            setManifestHealthLoading(true);
                            try {
                              const r = await invoke<HealthReport>("probe_manifest_sources");
                              setManifestHealth(r);
                            } catch (e) {
                              console.error(e);
                            } finally {
                              setManifestHealthLoading(false);
                            }
                          }}
                        >
                          {manifestHealthLoading ? <RefreshCw size={14} className="spin" /> : <Activity size={14} />}
                          <span>{manifestHealthLoading ? "Test…" : "Tester les 5 sources"}</span>
                        </button>

                        <button
                          className="btn-toolbar"
                          disabled={manifestHealthLoading}
                          onClick={async () => {
                            setManifestHealthLoading(true);
                            try {
                              await invoke("auto_switch_manifest_source");
                              const r = await invoke<HealthReport>("probe_manifest_sources");
                              setManifestHealth(r);
                            } catch (e) {
                              console.error(e);
                            } finally {
                              setManifestHealthLoading(false);
                            }
                          }}
                        >
                          <Zap size={14} />
                          <span>Basculer sur le meilleur maintenant</span>
                        </button>
                      </div>

                      {manifestHealth && (
                        <div style={{ marginTop: "14px", display: "flex", flexDirection: "column", gap: "6px" }}>
                          {manifestHealth.sources.map((s) => {
                            const isCurrent = s.key === manifestHealth.current_server;
                            const isRecommended = s.key === manifestHealth.recommended;
                            return (
                              <div
                                key={s.key}
                                style={{
                                  display: "flex",
                                  alignItems: "center",
                                  gap: "10px",
                                  padding: "8px 12px",
                                  background: isCurrent ? "rgba(63,168,100,0.08)" : "rgba(255,255,255,0.03)",
                                  border: `1px solid ${isCurrent ? "rgba(63,168,100,0.3)" : "rgba(255,255,255,0.06)"}`,
                                  borderRadius: "8px",
                                  fontSize: "13px",
                                }}
                              >
                                {s.reachable ? (
                                  <CheckCircle2 size={14} style={{ color: "#6fd58f", flexShrink: 0 }} />
                                ) : (
                                  <XCircle size={14} style={{ color: "#ff8a8a", flexShrink: 0 }} />
                                )}
                                <strong style={{ flex: 1 }}>{s.label}</strong>
                                {isCurrent && (
                                  <span style={{ fontSize: "11px", padding: "2px 8px", background: "rgba(63,168,100,0.2)", color: "#6fd58f", borderRadius: "999px" }}>
                                    actif
                                  </span>
                                )}
                                {isRecommended && !isCurrent && (
                                  <span style={{ fontSize: "11px", padding: "2px 8px", background: "rgba(100,150,255,0.2)", color: "#8ab4ff", borderRadius: "999px" }}>
                                    recommandé
                                  </span>
                                )}
                                <span style={{ fontSize: "12px", opacity: 0.7, minWidth: "60px", textAlign: "right" }}>
                                  {s.reachable && s.latency_ms !== null ? `${s.latency_ms}ms` : "down"}
                                </span>
                              </div>
                            );
                          })}
                        </div>
                      )}
                    </div>

                    {/* RÉPERTOIRE STEAM */}

                    <div className="setting-card">

                      <div className="setting-head">
                        <span className="setting-icon"><FolderOpen size={17} /></span>
                        <h3>{t.settings.steamPathTitle}</h3>
                      </div>

                      <p className="setting-desc">

                        {t.settings.steamPathDesc}

                      </p>

                      <div className="path-input-row">

                        <input

                          type="text"

                          value={settings.steam_path || detectedSteamPath}

                          placeholder="C:\Program Files (x86)\Steam"

                          onChange={(e) => handleSaveSettings({ ...settings, steam_path: e.target.value })}

                        />

                        <button

                          className="btn-toolbar"

                          onClick={async () => {

                            await loadSteamConfig();

                            if (detectedSteamPath) {

                              handleSaveSettings({ ...settings, steam_path: detectedSteamPath });

                            }

                          }}

                        >

                          <RefreshCw size={14} />

                          <span>{t.actions.detect}</span>

                        </button>

                      </div>

                    </div>

                  </div>

                </div>

              )}

              {/* TAB 6: DIAGNOSTIC */}

              {activeTab === "diagnostic" && (
                <div className="page active settings-page">
                  <header className="settings-header">
                    <h1 className="page-heading">Diagnostic</h1>
                    <p className="settings-subtitle">
                      Teste automatiquement chaque jeu de ta bibliothèque pour identifier ceux qui crashent au lancement.
                    </p>
                  </header>

                  <div className="settings-wrapper">
                    <div className="setting-card">
                      <div className="setting-head">
                        <span className="setting-icon"><Activity size={17} /></span>
                        <h3>Test universel des jeux</h3>
                      </div>
                      <p className="setting-desc">
                        Lance chaque jeu via le pipeline du launcher, attend {diagnosticTimeout}s, puis grep Player.log et détecte UnityCrashHandler, Fatal GC, VersionMismatch, timeout SteamAPI, codes de sortie connus.
                      </p>

                      <div style={{ display: "flex", gap: "12px", alignItems: "center", marginTop: "12px", flexWrap: "wrap" }}>
                        <label style={{ display: "flex", alignItems: "center", gap: "8px", fontSize: "13px" }}>
                          Fenêtre d'observation :
                          <input
                            type="number"
                            min={5}
                            max={120}
                            value={diagnosticTimeout}
                            onChange={(e) => setDiagnosticTimeout(Math.max(5, Math.min(120, parseInt(e.target.value) || 20)))}
                            disabled={diagnosticRunning}
                            style={{ width: "70px", padding: "4px 8px", background: "#1a1a1a", border: "1px solid #333", borderRadius: "6px", color: "#eee" }}
                          />
                          s
                        </label>

                        <button
                          className="btn-toolbar"
                          disabled={diagnosticRunning || games.length === 0}
                          onClick={async () => {
                            setDiagnosticRunning(true);
                            setDiagnosticResults([]);
                            setDiagnosticCurrentGame(null);
                            try {
                              // Test each game sequentially so we can show live progress.
                              const results: TestReport[] = [];
                              for (const g of games) {
                                setDiagnosticCurrentGame(g.name);
                                try {
                                  const r = await invoke<TestReport>("test_game_launch", {
                                    gameId: g.id,
                                    timeoutSecs: diagnosticTimeout
                                  });
                                  results.push(r);
                                  setDiagnosticResults([...results]);
                                } catch (e: any) {
                                  results.push({
                                    game_id: g.id,
                                    game_name: g.name,
                                    verdict: "launchfailed",
                                    elapsed_secs: 0,
                                    exit_code: null,
                                    exit_code_hex: null,
                                    crash_category: null,
                                    diagnostic: String(e),
                                    matched_signatures: [],
                                    unity_crash_handler_seen: false,
                                    log_tail: null,
                                    log_source: null,
                                  });
                                  setDiagnosticResults([...results]);
                                }
                                // breathe between games
                                await new Promise((r) => setTimeout(r, 1500));
                              }
                            } finally {
                              setDiagnosticRunning(false);
                              setDiagnosticCurrentGame(null);
                            }
                          }}
                        >
                          {diagnosticRunning ? <RefreshCw size={14} className="spin" /> : <Play size={14} />}
                          <span>{diagnosticRunning ? "Test en cours…" : `Tester les ${games.length} jeux`}</span>
                        </button>

                        {diagnosticResults.length > 0 && !diagnosticRunning && (
                          <>
                            <button
                              className="btn-toolbar"
                              onClick={async () => {
                                try {
                                  const payload = JSON.stringify({
                                    generated_at: new Date().toISOString(),
                                    launcher_version: updateInfo?.current_version ?? "unknown",
                                    total: diagnosticResults.length,
                                    results: diagnosticResults,
                                  }, null, 2);
                                  const path = await invoke<string>("export_diagnostic_json", { payload });
                                  setToastNotice(`Diagnostic exporté : ${path}`);
                                } catch (err) {
                                  setToastNotice(`Export échoué : ${err}`);
                                }
                              }}
                            >
                              <Download size={14} />
                              <span>Exporter JSON</span>
                            </button>
                            <button
                              className="btn-toolbar"
                              onClick={() => setDiagnosticResults([])}
                            >
                              <X size={14} />
                              <span>Effacer</span>
                            </button>
                          </>
                        )}
                      </div>

                      {diagnosticRunning && diagnosticCurrentGame && (
                        <div style={{ marginTop: "12px", padding: "10px 12px", background: "rgba(255,255,255,0.03)", borderRadius: "8px", fontSize: "13px" }}>
                          <strong>En cours :</strong> {diagnosticCurrentGame}
                          <span style={{ marginLeft: "12px", opacity: 0.6 }}>
                            ({diagnosticResults.length} / {games.length} testés)
                          </span>
                        </div>
                      )}
                    </div>

                    {diagnosticResults.length > 0 && (
                      <div className="setting-card">
                        <div className="setting-head">
                          <span className="setting-icon"><CheckCircle2 size={17} /></span>
                          <h3>Résultats ({diagnosticResults.length})</h3>
                        </div>

                        {(() => {
                          const summary = diagnosticResults.reduce((acc, r) => {
                            acc[r.verdict] = (acc[r.verdict] || 0) + 1;
                            return acc;
                          }, {} as Record<string, number>);
                          return (
                            <div style={{ display: "flex", gap: "8px", flexWrap: "wrap", marginBottom: "12px" }}>
                              {summary.running > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(63,168,100,0.15)", color: "#6fd58f", borderRadius: "999px", fontSize: "12px" }}>
                                  OK : {summary.running}
                                </span>
                              )}
                              {summary.handedoff > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(100,150,255,0.15)", color: "#8ab4ff", borderRadius: "999px", fontSize: "12px" }}>
                                  Handed off : {summary.handedoff}
                                </span>
                              )}
                              {summary.crashed > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(255,80,80,0.15)", color: "#ff8a8a", borderRadius: "999px", fontSize: "12px" }}>
                                  Crash : {summary.crashed}
                                </span>
                              )}
                              {summary.earlyexit > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(255,180,80,0.15)", color: "#ffc98a", borderRadius: "999px", fontSize: "12px" }}>
                                  Exit précoce : {summary.earlyexit}
                                </span>
                              )}
                              {summary.diagnosedfail > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(255,120,80,0.15)", color: "#ffa98a", borderRadius: "999px", fontSize: "12px" }}>
                                  Signature détectée : {summary.diagnosedfail}
                                </span>
                              )}
                              {summary.launchfailed > 0 && (
                                <span style={{ padding: "4px 10px", background: "rgba(200,200,200,0.15)", color: "#bbb", borderRadius: "999px", fontSize: "12px" }}>
                                  Lancement impossible : {summary.launchfailed}
                                </span>
                              )}
                            </div>
                          );
                        })()}

                        <div style={{ display: "flex", flexDirection: "column", gap: "6px" }}>
                          {diagnosticResults.map((r) => {
                            const isOk = r.verdict === "running";
                            const isHandedOff = r.verdict === "handedoff";
                            const Icon = isOk ? CheckCircle2 : isHandedOff ? AlertCircle : XCircle;
                            const color = isOk ? "#6fd58f" : isHandedOff ? "#8ab4ff" : "#ff8a8a";
                            return (
                              <details
                                key={r.game_id}
                                style={{
                                  background: "rgba(255,255,255,0.03)",
                                  border: "1px solid rgba(255,255,255,0.06)",
                                  borderRadius: "8px",
                                  padding: "10px 12px",
                                }}
                              >
                                <summary style={{ display: "flex", alignItems: "center", gap: "10px", cursor: "pointer", listStyle: "none" }}>
                                  <Icon size={16} style={{ color, flexShrink: 0 }} />
                                  <strong style={{ flex: 1 }}>{r.game_name}</strong>
                                  <span style={{ fontSize: "12px", opacity: 0.7 }}>{r.elapsed_secs.toFixed(1)}s</span>
                                  <span style={{ fontSize: "11px", padding: "2px 8px", borderRadius: "999px", background: `${color}22`, color }}>
                                    {r.verdict}
                                  </span>
                                </summary>
                                <div style={{ marginTop: "10px", paddingTop: "10px", borderTop: "1px solid rgba(255,255,255,0.06)", fontSize: "12px", lineHeight: 1.6 }}>
                                  {r.exit_code !== null && (
                                    <div>Exit : {r.exit_code} ({r.exit_code_hex || "—"})</div>
                                  )}
                                  {r.crash_category && <div>Catégorie : {r.crash_category}</div>}
                                  {r.diagnostic && <div>Diagnostic : {r.diagnostic}</div>}
                                  {r.unity_crash_handler_seen && (
                                    <div style={{ color: "#ffa98a" }}>UnityCrashHandler64.exe vu en vie</div>
                                  )}
                                  {r.matched_signatures.length > 0 && (
                                    <div>
                                      Signatures :{" "}
                                      {r.matched_signatures.map((s) => (
                                        <code
                                          key={s}
                                          style={{ background: "rgba(255,120,80,0.12)", color: "#ffa98a", padding: "1px 6px", borderRadius: "4px", marginRight: "4px" }}
                                        >
                                          {s}
                                        </code>
                                      ))}
                                    </div>
                                  )}
                                  {r.log_tail && (
                                    <details style={{ marginTop: "8px" }}>
                                      <summary style={{ cursor: "pointer", fontSize: "11px", opacity: 0.7 }}>
                                        Log tail {r.log_source && `(${r.log_source})`}
                                      </summary>
                                      <pre
                                        style={{
                                          marginTop: "6px",
                                          padding: "8px",
                                          background: "#0f0f0f",
                                          border: "1px solid #222",
                                          borderRadius: "6px",
                                          fontSize: "11px",
                                          maxHeight: "300px",
                                          overflow: "auto",
                                          whiteSpace: "pre-wrap",
                                          wordBreak: "break-word",
                                        }}
                                      >
                                        {r.log_tail}
                                      </pre>
                                    </details>
                                  )}
                                </div>
                              </details>
                            );
                          })}
                        </div>
                      </div>
                    )}
                  </div>
                </div>
              )}

            </>

          )}

        </div>

      </main>



      </div>



      {/* MODAL AJOUTER UN JEU */}

      {/* STARTUP CRASH DIAGNOSTIC MODAL */}

      {crashReport && (

        <div className="crash-modal-overlay" onClick={handleCloseCrashModal}>

          <div className="crash-modal-box" onClick={(e) => e.stopPropagation()}>

            <div className="crash-modal-header">

              <div className="crash-icon-wrap">

                <AlertTriangle size={22} />

              </div>

              <div className="crash-header-text">

                <h3>{t.crashModal.title} — {crashReport.game_name}</h3>

                <p>{t.crashModal.subtitle}</p>

              </div>

              <button

                className="modal-close"

                style={{ marginLeft: "auto" }}

                onClick={handleCloseCrashModal}

              >

                <X size={18} />

              </button>

            </div>



            <div className="crash-modal-body">

              {/* EXIT CODE & DURATION */}

              <div className="crash-meta-row">

                <div className="crash-meta-pill">

                  <span className="label">{t.crashModal.exitCode}</span>

                  <span className="val" style={{ color: "#ef4444", fontFamily: "monospace" }}>

                    {crashReport.exit_code_hex} ({crashReport.error_category})

                  </span>

                </div>

                <div className="crash-meta-pill">

                  <span className="label">{t.crashModal.duration}</span>

                  <span className="val">{crashReport.elapsed_secs.toFixed(2)}s</span>

                </div>

              </div>



              {/* DIAGNOSTIC */}

              <div className="crash-card-block">

                <h4>{t.crashModal.diagnostic}</h4>

                <p className="crash-desc-text">{crashReport.error_description}</p>

              </div>



              {/* RECOMMENDATIONS */}

              {crashReport.recommendations && crashReport.recommendations.length > 0 && (

                <div className="crash-card-block">

                  <h4>{t.crashModal.recommendations}</h4>

                  <ul className="crash-recos-ul">

                    {crashReport.recommendations.map((r, i) => (

                      <li key={i}>{r}</li>

                    ))}

                  </ul>

                </div>

              )}



              {/* RECENT LOGS */}

              {crashReport.recent_logs && (

                <div className="crash-card-block">

                  <h4>{t.crashModal.logsTitle} ({crashReport.log_source})</h4>

                  <pre className="crash-logs-box">{crashReport.recent_logs}</pre>

                </div>

              )}

            </div>



            <div className="crash-modal-footer">

              <button

                type="button"

                className="btn-crash-open-folder"

                onClick={handleOpenGameFolder}

              >

                <FolderOpen size={15} />

                <span>{t.crashModal.openFolder}</span>

              </button>



              <button

                type="button"

                className={`btn-crash-copy ${crashCopied ? "copied" : ""}`}

                onClick={handleCopyDiscordTicket}

              >

                {crashCopied ? <Check size={15} /> : <Copy size={15} />}

                <span>{crashCopied ? t.crashModal.copied : t.crashModal.copyDiscord}</span>

              </button>



              <button

                type="button"

                className="btn-crash-close-action"

                onClick={handleCloseCrashModal}

              >

                {t.crashModal.close}

              </button>

            </div>

          </div>

        </div>

      )}



      {showModal && (

        <div className="modal-overlay" onClick={() => setShowModal(false)}>

          <div className="modal-box" onClick={(e) => e.stopPropagation()}>

            <div className="modal-header">

              <h2>{t.addModal.title}</h2>

              <button className="modal-close" onClick={() => setShowModal(false)}>

                <X size={20} />

              </button>

            </div>



            <form onSubmit={handleSaveModal}>

              <div className="modal-body">

                <div className="form-group" style={{ position: "relative" }}>

                  <label>{t.addModal.name}</label>

                  <input

                    type="text"

                    required

                    value={formName}

                    onChange={(e) => handleSearchSteam(e.target.value)}

                    placeholder="Ex: Satisfactory..."

                  />

                  {steamResults.length > 0 && (

                    <div className="autocomplete-dropdown">

                      {steamResults.map((sr) => (

                        <div

                          key={sr.appid}

                          className="autocomplete-item"

                          onClick={() => handleSelectSteamResult(sr)}

                        >

                          <img src={sr.header_image} alt="" />

                          <span>{sr.name}</span>

                        </div>

                      ))}

                    </div>

                  )}

                </div>



                <div className="form-group">

                  <label>{t.addModal.path}</label>

                  <input

                    type="text"

                    required

                    value={formPath}

                    onChange={(e) => setFormPath(e.target.value)}

                    placeholder="C:\Jeux\MonJeu\Game.exe"

                  />

                </div>



                <div className="form-group">

                  <label>{t.addModal.arguments}</label>

                  <input

                    type="text"

                    value={formArgs}

                    onChange={(e) => setFormArgs(e.target.value)}

                    placeholder="-windowed -high"

                  />

                </div>



                <div className="form-group">

                  <label>{t.addModal.appId}</label>

                  <input

                    type="text"

                    value={formAppId}

                    onChange={(e) => setFormAppId(e.target.value)}

                    placeholder="ex: 526870"

                  />

                </div>

              </div>



              <div className="modal-footer">

                <button

                  type="button"

                  className="btn-modal-cancel"

                  onClick={() => setShowModal(false)}

                >

                  Annuler

                </button>

                <button type="submit" className="btn-modal-save">

                  Ajouter le jeu

                </button>

              </div>

            </form>

          </div>

        </div>

      )}

    </div>

  );

}

