import { useState, useEffect } from "react";
import { invoke } from "@tauri-apps/api/core";
import {
  AlertTriangle,
  Wifi,
  FileCode,
  HelpCircle,
  Search,
  ArrowRight,
  ShieldAlert,
  CheckCircle2,
  XCircle,
  Info
} from "lucide-react";
import { Language } from "./i18n";
import { LauncherErrorGuide } from "./types";

interface GuidePageProps {
  language: Language;
  onNavigate: (tab: "home" | "library" | "generate" | "settings") => void;
}

export function GuidePage({ language, onNavigate }: GuidePageProps) {
  const [guideData, setGuideData] = useState<LauncherErrorGuide | null>(null);
  const [selectedCategory, setSelectedCategory] = useState<string>("all");
  const [searchQuery, setSearchQuery] = useState("");
  const [loading, setLoading] = useState(true);

  const isFr = language === "fr";

  useEffect(() => {
    let active = true;
    setLoading(true);
    invoke<LauncherErrorGuide>("get_error_guide", { lang: language })
      .then((data) => {
        if (active) setGuideData(data);
      })
      .catch((err) => {
        console.error("Failed to load error guide:", err);
      })
      .finally(() => {
        if (active) setLoading(false);
      });

    return () => {
      active = false;
    };
  }, [language]);

  const allItems = guideData?.categories.flatMap((cat) => cat.items) || [];

  const filteredItems = allItems.filter((item) => {
    const matchesCategory =
      selectedCategory === "all" ||
      guideData?.categories.find((c) => c.id === selectedCategory)?.items.some((i) => i.id === item.id);

    if (!matchesCategory) return false;

    if (!searchQuery.trim()) return true;

    const q = searchQuery.toLowerCase();
    return (
      item.title.toLowerCase().includes(q) ||
      item.tag.toLowerCase().includes(q) ||
      item.description.toLowerCase().includes(q) ||
      item.solutions.some((s) => s.toLowerCase().includes(q)) ||
      item.symptoms.some((s) => s.toLowerCase().includes(q))
    );
  });

  const getCategoryIcon = (id: string) => {
    switch (id) {
      case "crash":
        return <AlertTriangle size={15} />;
      case "multiplayer":
        return <Wifi size={15} />;
      case "generator":
        return <FileCode size={15} />;
      default:
        return <HelpCircle size={15} />;
    }
  };

  const getSeverityBadge = (severity: string, tag: string) => {
    switch (severity) {
      case "critical":
        return (
          <span className="faq-tag-err" style={{ display: "inline-flex", alignItems: "center", gap: "4px" }}>
            <XCircle size={12} />
            {tag}
          </span>
        );
      case "warning":
        return (
          <span className="faq-tag-warn" style={{ display: "inline-flex", alignItems: "center", gap: "4px" }}>
            <AlertTriangle size={12} />
            {tag}
          </span>
        );
      default:
        return (
          <span className="faq-tag-info" style={{ display: "inline-flex", alignItems: "center", gap: "4px" }}>
            <Info size={12} />
            {tag}
          </span>
        );
    }
  };

  return (
    <div className="page active guide-page">
      <header className="guide-header">
        <div className="guide-header-badges">
          <span className="guide-badge-pill" style={{ color: "var(--accent)", borderColor: "var(--accent-ring)" }}>
            <ShieldAlert size={13} />
            <span>{isFr ? "Centre de Dépannage & Erreurs" : "Troubleshooting & Error Center"}</span>
          </span>
        </div>
        <h1 className="page-heading">
          {isFr ? "Résolution des Erreurs Fréquentes" : "Common Error Troubleshooting"}
        </h1>
        <p className="guide-subtitle">
          {isFr
            ? "Trouvez la solution rapide si un jeu plante au lancement, si le multijoueur ne répond pas ou en cas de problème de téléchargement."
            : "Find fast fixes when a game crashes at startup, multiplayer fails to connect, or download errors occur."}
        </p>

        {/* SEARCH & FILTERS */}
        <div className="guide-controls-row">
          <div className="guide-search-box">
            <Search size={16} className="guide-search-icon" />
            <input
              type="text"
              placeholder={
                isFr
                  ? "Rechercher une erreur (ex: crash, overlay, anticheat, Cloudflare, chemin)..."
                  : "Search an error (e.g. crash, overlay, anticheat, Cloudflare, path)..."
              }
              value={searchQuery}
              onChange={(e) => setSearchQuery(e.target.value)}
            />
            {searchQuery && (
              <button className="guide-search-clear" onClick={() => setSearchQuery("")}>
                ✕
              </button>
            )}
          </div>

          <div className="guide-category-tabs">
            <button
              className={`guide-tab-btn ${selectedCategory === "all" ? "active" : ""}`}
              onClick={() => setSelectedCategory("all")}
            >
              <span>{isFr ? "Toutes les erreurs" : "All Errors"}</span>
              <span className="nav-badge" style={{ marginLeft: "4px" }}>{allItems.length}</span>
            </button>
            {guideData?.categories.map((cat) => (
              <button
                key={cat.id}
                className={`guide-tab-btn ${selectedCategory === cat.id ? "active" : ""}`}
                onClick={() => setSelectedCategory(cat.id)}
              >
                {getCategoryIcon(cat.id)}
                <span>{cat.name}</span>
                <span className="nav-badge" style={{ marginLeft: "4px" }}>{cat.items.length}</span>
              </button>
            ))}
          </div>
        </div>
      </header>

      <div className="guide-content-wrapper">
        {loading && !guideData ? (
          <div className="guide-card" style={{ textAlign: "center", padding: "40px" }}>
            <span style={{ color: "var(--text-muted)" }}>
              {isFr ? "Chargement des solutions..." : "Loading solutions..."}
            </span>
          </div>
        ) : null}

        {filteredItems.length === 0 && !loading && (
          <div className="guide-card" style={{ textAlign: "center", padding: "40px" }}>
            <p style={{ color: "var(--text-muted)", margin: 0 }}>
              {isFr ? "Aucune erreur ne correspond à votre recherche." : "No error matches your search query."}
            </p>
          </div>
        )}

        <div className="guide-faq-list">
          {filteredItems.map((item) => (
            <div className="guide-card" key={item.id} style={{ gap: "14px" }}>
              <div style={{ display: "flex", alignItems: "flex-start", justifyContent: "space-between", gap: "12px", flexWrap: "wrap" }}>
                <div style={{ display: "flex", alignItems: "center", gap: "10px", flexWrap: "wrap" }}>
                  {getSeverityBadge(item.severity, item.tag)}
                  <h3 style={{ fontSize: "15.5px", fontWeight: 700, color: "var(--text-primary)", margin: 0 }}>
                    {item.title}
                  </h3>
                </div>

                {item.action_tab && item.action_label && (
                  <button
                    className="btn-toolbar"
                    style={{ fontSize: "12px", padding: "6px 12px", gap: "6px" }}
                    onClick={() => onNavigate(item.action_tab as any)}
                  >
                    <span>{item.action_label}</span>
                    <ArrowRight size={13} />
                  </button>
                )}
              </div>

              <p style={{ fontSize: "13px", color: "var(--text-secondary)", margin: 0, lineHeight: 1.5 }}>
                {item.description}
              </p>

              {item.symptoms.length > 0 && (
                <div style={{ background: "rgba(0, 0, 0, 0.25)", padding: "10px 14px", borderRadius: "8px", border: "1px solid var(--glass-border)" }}>
                  <div style={{ fontSize: "11.5px", fontWeight: 700, color: "var(--text-muted)", textTransform: "uppercase", letterSpacing: "0.05em", marginBottom: "6px" }}>
                    {isFr ? "Symptômes constatés :" : "Symptoms:"}
                  </div>
                  <ul style={{ margin: 0, paddingLeft: "18px", fontSize: "12.5px", color: "var(--text-secondary)", display: "flex", flexDirection: "column", gap: "4px" }}>
                    {item.symptoms.map((sym, idx) => (
                      <li key={idx}>{sym}</li>
                    ))}
                  </ul>
                </div>
              )}

              <div style={{ background: "rgba(16, 20, 28, 0.6)", padding: "12px 16px", borderRadius: "10px", border: "1px solid rgba(96, 165, 250, 0.2)" }}>
                <div style={{ display: "flex", alignItems: "center", gap: "6px", fontSize: "12px", fontWeight: 700, color: "var(--accent)", marginBottom: "8px" }}>
                  <CheckCircle2 size={14} />
                  <span>{isFr ? "Comment résoudre ce problème :" : "How to resolve this issue:"}</span>
                </div>
                <ol style={{ margin: 0, paddingLeft: "20px", fontSize: "13px", color: "#f1f5f9", display: "flex", flexDirection: "column", gap: "6px", lineHeight: 1.55 }}>
                  {item.solutions.map((sol, idx) => (
                    <li key={idx}>{sol}</li>
                  ))}
                </ol>
              </div>
            </div>
          ))}
        </div>
      </div>
    </div>
  );
}
