import { useCallback, useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { CrashReport } from "../types";

export interface CrashReportController {
  report: CrashReport | null;
  copied: boolean;
  poll: () => void;
  clear: () => Promise<void>;
  copyDiscord: () => Promise<void>;
  openFolder: () => Promise<void>;
}

const POLL_ATTEMPTS = 7;
const POLL_INTERVAL_MS = 1000;
const COPY_FEEDBACK_MS = 2500;

export function useCrashReport(): CrashReportController {
  const [report, setReport] = useState<CrashReport | null>(null);
  const [copied, setCopied] = useState(false);
  const activePoll = useRef<ReturnType<typeof setInterval> | null>(null);

  const stopPoll = () => {
    if (activePoll.current) {
      clearInterval(activePoll.current);
      activePoll.current = null;
    }
  };

  const poll = useCallback(() => {
    stopPoll();
    let attempts = 0;
    activePoll.current = setInterval(async () => {
      attempts++;
      try {
        const crash = await invoke<CrashReport | null>("get_last_crash");
        if (crash) {
          setReport(crash);
          stopPoll();
          return;
        }
      } catch {}
      if (attempts >= POLL_ATTEMPTS) stopPoll();
    }, POLL_INTERVAL_MS);
  }, []);

  const clear = useCallback(async () => {
    setReport(null);
    try {
      await invoke("clear_last_crash");
    } catch {}
  }, []);

  const copyDiscord = useCallback(async () => {
    if (!report) return;
    try {
      await navigator.clipboard.writeText(report.discord_markdown);
      setCopied(true);
      setTimeout(() => setCopied(false), COPY_FEEDBACK_MS);
    } catch (e) {
      console.error("Clipboard copy failed:", e);
    }
  }, [report]);

  const openFolder = useCallback(async () => {
    if (!report) return;
    try {
      await invoke("open_game_folder", { path: report.exe_path });
    } catch (e) {
      console.error("Failed to open folder:", e);
    }
  }, [report]);

  useEffect(() => () => stopPoll(), []);

  return { report, copied, poll, clear, copyDiscord, openFolder };
}
