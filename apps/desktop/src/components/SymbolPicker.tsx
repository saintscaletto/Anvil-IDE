import { useEffect, useMemo, useRef, useState } from "react";
import { Modal } from "./Modal";
import { useI18n } from "../i18n";
import { useNavigationStore } from "../stores/navigation";
import { useEditorStore } from "../stores/editor";
import { symbolGlyph } from "../features/OutlinePanel";
import type { OutlineSymbol } from "../ipc/types";

// Ctrl+Shift+O and Ctrl+T share this picker. File scope filters the symbols
// clangd already returned for the open document; workspace scope queries the
// bounded symbol index and re-queries as the user types.
export function SymbolPicker() {
  const { t } = useI18n();
  const mode = useNavigationStore((state) => state.picker);
  const symbols = useNavigationStore((state) => state.pickerSymbols);
  const loading = useNavigationStore((state) => state.pickerLoading);
  const setPicker = useNavigationStore((state) => state.setPicker);
  const searchPicker = useNavigationStore((state) => state.searchPicker);
  const [query, setQuery] = useState("");
  const [highlight, setHighlight] = useState(0);
  const timer = useRef(0);

  useEffect(() => {
    setQuery("");
    setHighlight(0);
  }, [mode]);

  useEffect(() => {
    if (mode !== "workspace") return;
    if (timer.current !== 0) window.clearTimeout(timer.current);
    // 120 ms keeps typing responsive without a request per keystroke.
    timer.current = window.setTimeout(() => {
      void searchPicker("workspace", query);
    }, 120);
    return () => {
      if (timer.current !== 0) window.clearTimeout(timer.current);
    };
  }, [query, mode, searchPicker]);

  const visible = useMemo(() => {
    if (mode !== "file") return symbols;
    const needle = query.trim().toLowerCase();
    if (!needle) return symbols;
    return symbols.filter((symbol) => symbol.name.toLowerCase().includes(needle));
  }, [mode, symbols, query]);

  if (!mode) return null;

  const close = () => setPicker(null);

  const choose = (symbol: OutlineSymbol) => {
    const editor = useEditorStore.getState();
    const path = symbol.path ?? editor.activePath;
    if (!path) return;
    close();
    void editor.openFile(path, { line: symbol.line, character: symbol.character });
  };

  return (
    <Modal
      title={mode === "file" ? t("nav.goToSymbolFile") : t("nav.goToSymbolWorkspace")}
      onClose={close}
      footer={
        <button type="button" className="primary-button" onClick={close}>
          {t("common.close")}
        </button>
      }
    >
      <div className="symbol-picker">
        <input
          autoFocus
          value={query}
          onChange={(event) => {
            setQuery(event.target.value);
            setHighlight(0);
          }}
          onKeyDown={(event) => {
            if (event.key === "ArrowDown") {
              event.preventDefault();
              setHighlight((current) => Math.min(current + 1, visible.length - 1));
            } else if (event.key === "ArrowUp") {
              event.preventDefault();
              setHighlight((current) => Math.max(current - 1, 0));
            } else if (event.key === "Enter") {
              event.preventDefault();
              const symbol = visible[highlight];
              if (symbol) choose(symbol);
            }
          }}
          placeholder={t("nav.symbolPlaceholder")}
          aria-label={t("nav.symbolPlaceholder")}
        />
        <div className="symbol-list" role="listbox">
          {visible.map((symbol, index) => (
            <button
              type="button"
              role="option"
              aria-selected={index === highlight}
              className={`symbol-row${index === highlight ? " active" : ""}`}
              key={`${symbol.path ?? ""}-${symbol.name}-${symbol.line}-${index}`}
              onMouseEnter={() => setHighlight(index)}
              onClick={() => choose(symbol)}
            >
              <span className="outline-glyph">{symbolGlyph(symbol.kind)}</span>
              <span className="symbol-name">{symbol.name}</span>
              <span className="symbol-path">
                {symbol.path ? `${symbol.path}:${symbol.line}` : t("nav.inThisFile")}
              </span>
            </button>
          ))}
          {loading ? <div className="scm-empty">{t("scm.refreshing")}</div> : null}
          {!loading && visible.length === 0 ? (
            <div className="scm-empty">{t("nav.noSymbols")}</div>
          ) : null}
        </div>
      </div>
    </Modal>
  );
}
