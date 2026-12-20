import { ReactNode, useState } from "react";
import { Check, Download, Gamepad2, Play } from "lucide-react";

interface GameCardProps {
  name: string;
  /** Portrait 600x900 cover. */
  cover?: string;
  /** Landscape art, used when there is no portrait cover. */
  banner?: string;
  meta: ReactNode;
  variant?: "installed" | "uninstalled";
  badge?: string;
  selected?: boolean;
  /** Selection mode on: checkboxes stay visible on every card. */
  selecting?: boolean;
  onOpen: () => void;
  onPrimary?: () => void;
  primaryLabel: string;
  onToggleSelect?: (e: React.MouseEvent) => void;
}

export function GameCard({
  name,
  cover,
  banner,
  meta,
  variant = "installed",
  badge,
  selected,
  selecting,
  onOpen,
  onPrimary,
  primaryLabel,
  onToggleSelect,
}: GameCardProps) {
  const [coverFailed, setCoverFailed] = useState(false);
  const [bannerFailed, setBannerFailed] = useState(false);
  const showCover = cover && !coverFailed;
  const showBanner = !showCover && banner && !bannerFailed;

  return (
    <div
      className={`gcard ${variant}${selected ? " selected" : ""}${selecting ? " selecting" : ""}`}
      onClick={onOpen}
      title={name}
    >
      <div className="gcard-art">
        {showCover ? (
          <img className="gcard-cover" src={cover} alt={name} loading="lazy" onError={() => setCoverFailed(true)} />
        ) : showBanner ? (
          <>
            <div className="gcard-blur" style={{ backgroundImage: `url("${banner}")` }} />
            <img className="gcard-landscape" src={banner} alt={name} loading="lazy" onError={() => setBannerFailed(true)} />
          </>
        ) : (
          <div className="gcard-placeholder">
            <Gamepad2 size={30} />
            <span>{name}</span>
          </div>
        )}

        <div className="gcard-shade" />

        {badge && <span className="gcard-badge">{badge}</span>}

        {onToggleSelect && (
          <button
            type="button"
            className="gcard-select"
            aria-label="Sélectionner"
            onClick={(e) => {
              e.stopPropagation();
              onToggleSelect(e);
            }}
          >
            {selected && <Check size={13} strokeWidth={3} />}
          </button>
        )}

        {onPrimary && (
          <button
            type="button"
            className={`gcard-action ${variant === "uninstalled" ? "pill" : "round"}`}
            aria-label={primaryLabel}
            title={primaryLabel}
            onClick={(e) => {
              e.stopPropagation();
              onPrimary();
            }}
          >
            {variant === "uninstalled" ? (
              <>
                <Download size={15} />
                <span>{primaryLabel}</span>
              </>
            ) : (
              <Play size={20} fill="currentColor" />
            )}
          </button>
        )}
      </div>

      <div className="gcard-info">
        <h3>{name}</h3>
        <div className="gcard-meta">{meta}</div>
      </div>
    </div>
  );
}
