import { useEffect } from "react";

export interface ShortcutOptions {
  enableSelectAll: boolean;
  onSelectAll: () => void;
  onEscape: () => void;
}

export function useKeyboardShortcuts({
  enableSelectAll,
  onSelectAll,
  onEscape,
}: ShortcutOptions) {
  useEffect(() => {
    const handler = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "a") {
        if (enableSelectAll) {
          e.preventDefault();
          onSelectAll();
        }
      } else if (e.key === "Escape") {
        onEscape();
      }
    };
    window.addEventListener("keydown", handler);
    return () => window.removeEventListener("keydown", handler);
  }, [enableSelectAll, onSelectAll, onEscape]);
}
