/** Startup steps shown on the splash screen (shared by splash + main window). */
export const BOOT_STEPS = [
  { id: "update", label: "Recherche de mises à jour" },
  { id: "components", label: "Vérification des composants" },
  { id: "steam", label: "Synchronisation Steam" },
  { id: "library", label: "Chargement de la bibliothèque" },
] as const;

export type BootStepId = (typeof BOOT_STEPS)[number]["id"];
export type BootStepState = "pending" | "active" | "done" | "warn";

export interface BootProgress {
  steps: Partial<Record<BootStepId, BootStepState>>;
  details: Partial<Record<BootStepId, string>>;
  status: string;
}

export const TIMEOUT = Symbol("timeout");

/** Resolves to TIMEOUT instead of hanging the splash on a slow network/disk. */
export function withTimeout<T>(p: Promise<T>, ms: number): Promise<T | typeof TIMEOUT> {
  return Promise.race([p, new Promise<typeof TIMEOUT>((r) => setTimeout(() => r(TIMEOUT), ms))]);
}
