import { listen, emit } from "@tauri-apps/api/event";
import { invoke, convertFileSrc } from "@tauri-apps/api/core";
import "./splash.css";
import { BOOT_STEPS, BootProgress } from "./boot";

const progressEl = document.getElementById("progress")!;
const statusEl = document.getElementById("status")!;
const bgEl = document.getElementById("bg")!;

// Background: hero art of the most recently played Steam game (if any).
async function loadBackground() {
  try {
    const games = await invoke<{ steam_appid?: string; last_played?: number }[]>("get_games");
    const game = games
      .filter((g) => g.steam_appid)
      .sort((a, b) => (b.last_played || 0) - (a.last_played || 0))[0];
    if (!game) return;
    const [dir, art] = await Promise.all([
      invoke<string>("get_banners_dir_path"),
      invoke<{ hero?: string | null }>("get_game_artwork", { appid: game.steam_appid }),
    ]);
    if (!art.hero) return;
    const url = convertFileSrc(dir + "\\" + art.hero);
    const img = new Image();
    img.onload = () => {
      bgEl.style.backgroundImage = `url("${url}")`;
      bgEl.classList.add("on");
    };
    img.src = url;
  } catch {
    // No art: the plain dark background stays.
  }
}

loadBackground();

// While a launcher update downloads, the bar shows the download instead.
let downloading = false;

function setStatus(text: string) {
  if (statusEl.textContent === text) return;
  statusEl.classList.remove("swap");
  void statusEl.offsetWidth; // restart the fade-in animation
  statusEl.textContent = text;
  statusEl.classList.add("swap");
}

function render(p: BootProgress) {
  if (downloading && p.steps.update === "active") return;
  let done = 0;
  for (const step of BOOT_STEPS) {
    const state = p.steps[step.id];
    if (state === "done" || state === "warn") done += 1;
    else if (state === "active") done += 0.35;
  }
  progressEl.style.width = `${Math.round((done / BOOT_STEPS.length) * 100)}%`;
  setStatus(p.status);
}

listen<number>("update:progress", (e) => {
  downloading = e.payload < 100;
  progressEl.style.width = `${e.payload}%`;
  setStatus(e.payload < 100 ? `Téléchargement de la mise à jour… ${e.payload}%` : "Installation de la mise à jour…");
});

listen<BootProgress>("splash:progress", (e) => render(e.payload)).then(() => {
  // Tell the main window we're listening (it waits for this before starting).
  emit("splash:ready").catch(() => {});
});
