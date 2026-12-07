import { useEffect, useState } from "react";
import { useI18n } from "../i18n";
import { useNavigationStore } from "../stores/navigation";
import { useEditorStore } from "../stores/editor";
import { basename } from "../lib/paths";
import type { OutlineSymbol } from "../ipc/types";

// LSP SymbolKind → a short glyph, so the outline reads like a symbol tree and
// not like a list of names. The set is deliberately small: what a C++ project
// actually contains.
export function symbolGlyph(kind: number): string {
  switch (kind) {
    case 2:
    case 3:
    case 12:
      return "ƒ"; // method, function
    case 4:
      return "◻"; // constructor
    case 5:
      return "▫"; // field
    case 6:
    case 13:
      return "·"; // variable
    case 7:
    case 11:
      return "◇"; // class, interface
    case 8:
    case 9:
    case 10:
      return "▦"; // module, namespace, package
    case 14:
      return "#"; // enum member
    case 22:
    case 23:
      return "◆"; // struct
    case 24:
      return "≡"; // macro, typedef
    default:
      return "•";
  }
}

function SymbolRow({
  symbol,
  path,
  onPick,
}: {
  symbol: OutlineSymbol;
  path: string;
  onPick: () => void;
}) {
  return (
    <button
      type="button"
      className="outline-row"
      style={{ paddingLeft: `${10 + symbol.depth * 12}px` }}
      title={`${symbol.path ?? path}:${symbol.line}`}
      onClick={onPick}
    >
      <span className="outline-glyph">{symbolGlyph(symbol.kind)}</span>
      <span className="outline-name">{symbol.name}</span>
      <span className="outline-line">{symbol.line}</span>
    </button>
  );
}

export function OutlinePanel() {
  const { t } = useI18n();
  const activePath = useEditorStore((state) => state.activePath);
  const outline = useNavigationStore((state) => state.outline);
  const loading = useNavigationStore((state) => state.outlineLoading);
  const loadOutline = useNavigationStore((state) => state.loadOutline);
  const [filter, setFilter] = useState("");

  // The outline follows the active document and refreshes when the file is
  // saved, because a new function only exists for clangd after a parse.
  useEffect(() => {
    void loadOutline(activePath);
  }, [activePath, loadOutline]);

  const symbols = outline?.symbols ?? [];
  const needle = filter.trim().toLowerCase();
  const visible = needle
    ? symbols.filter((symbol) => symbol.name.toLowerCase().includes(needle))
    : symbols;

  const navigate = (symbol: OutlineSymbol) => {
    const path = symbol.path ?? outline?.path;
    if (!path) return;
    void useEditorStore.getState().openFile(path, {
      line: symbol.line,
      character: symbol.character,
    });
  };

  return (
    <div className="sidebar-panel">
      <div className="sidebar-header">
        <span>{t("nav.outline")}</span>
        {activePath ? <span className="scm-chip">{basename(activePath)}</span> : null}
      </div>
      {!activePath ? (
        <div className="sidebar-empty">
          <p>{t("nav.outlineNoFile")}</p>
        </div>
      ) : (
        <>
          <div className="outline-filter">
            <input
              value={filter}
              onChange={(event) => setFilter(event.target.value)}
              placeholder={t("nav.outlineFilter")}
              aria-label={t("nav.outlineFilter")}
            />
          </div>
          <div className="outline-list">
            {visible.map((symbol, index) => (
              <SymbolRow
                key={`${symbol.name}-${symbol.line}-${index}`}
                symbol={symbol}
                path={activePath}
                onPick={() => navigate(symbol)}
              />
            ))}
            {visible.length === 0 ? (
              <div className="scm-empty">
                {loading ? t("scm.refreshing") : t("nav.outlineEmpty")}
              </div>
            ) : null}
          </div>
        </>
      )}
    </div>
  );
}
