import { useCallback, useEffect, useRef, useState } from "react";

export interface ToastController {
  message: string | null;
  show: (msg: string, durationMs?: number) => void;
  clear: () => void;
}

/**
 * Transient status toast. Replaces the scattered
 *   setToastNotice(msg); setTimeout(() => setToastNotice(null), N)
 * pattern. Each show() cancels the previous timer, so rapid
 * updates never fight each other.
 */
export function useToast(defaultDurationMs = 3000): ToastController {
  const [message, setMessage] = useState<string | null>(null);
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);

  const clear = useCallback(() => {
    if (timer.current) {
      clearTimeout(timer.current);
      timer.current = null;
    }
    setMessage(null);
  }, []);

  const show = useCallback(
    (msg: string, durationMs: number = defaultDurationMs) => {
      if (timer.current) clearTimeout(timer.current);
      setMessage(msg);
      timer.current = setTimeout(() => {
        setMessage(null);
        timer.current = null;
      }, durationMs);
    },
    [defaultDurationMs]
  );

  useEffect(() => () => {
    if (timer.current) clearTimeout(timer.current);
  }, []);

  return { message, show, clear };
}
