import { useEffect, useMemo, useRef, useState } from "react";
import type { FontFamilyInfo } from "../ipc/types";
import { fontStack } from "../theme/fonts";

interface Props {
  value: string;
  fonts: FontFamilyInfo[];
  onChange: (family: string) => void;
  /** Label for the empty value, e.g. "System default". */
  defaultLabel: string;
  searchLabel: string;
  ariaLabel: string;
  fallbackStack: string;
}

/**
 * A font picker that renders every family name in that family. A native
 * <select> cannot style individual options portably in WebKit, so this is a
 * listbox button with a filter field.
 */
export function FontPicker({
  value,
  fonts,
  onChange,
  defaultLabel,
  searchLabel,
  ariaLabel,
  fallbackStack,
}: Props) {
  const [open, setOpen] = useState(false);
  const [query, setQuery] = useState("");
  const [active, setActive] = useState(0);
  const rootRef = useRef<HTMLDivElement | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);

  const entries = useMemo(() => {
    const list: FontFamilyInfo[] = fonts.map((font) => ({
      family: font.family,
      monospace: font.monospace,
    }));
    if (value && !list.some((font) => font.family === value)) {
      list.unshift({ family: value, monospace: false });
    }
    const needle = query.trim().toLocaleLowerCase();
    if (!needle) return list;
    return list.filter((font) => font.family.toLocaleLowerCase().includes(needle));
  }, [fonts, value, query]);

  useEffect(() => {
    if (!open) return;
    setQuery("");
    setActive(0);
    const onPointerDown = (event: MouseEvent) => {
      if (!rootRef.current?.contains(event.target as Node)) setOpen(false);
    };
    document.addEventListener("mousedown", onPointerDown);
    window.setTimeout(() => inputRef.current?.focus(), 0);
    return () => document.removeEventListener("mousedown", onPointerDown);
  }, [open]);

  useEffect(() => {
    if (active >= entries.length) setActive(Math.max(0, entries.length - 1));
  }, [entries.length, active]);

  const choose = (family: string) => {
    onChange(family);
    setOpen(false);
  };

  const currentLabel = value || defaultLabel;
  const currentStyle = {
    fontFamily: fontStack(value, fallbackStack),
  } as const;

  return (
    <div className="font-picker" ref={rootRef}>
      <button
        type="button"
        className="font-picker-button"
        aria-haspopup="listbox"
        aria-expanded={open}
        aria-label={ariaLabel}
        onClick={() => setOpen((previous) => !previous)}
        onKeyDown={(event) => {
          if (event.key === "Enter" || event.key === " " || event.key === "ArrowDown") {
            event.preventDefault();
            setOpen(true);
          }
        }}
      >
        <span className="font-picker-current" style={currentStyle}>
          {currentLabel}
        </span>
        <span className={`font-picker-caret${open ? " open" : ""}`} aria-hidden="true">
          ▾
        </span>
      </button>
      {open ? (
        <div className="font-picker-popover">
          <input
            ref={inputRef}
            type="search"
            className="font-picker-search"
            value={query}
            placeholder={searchLabel}
            aria-label={searchLabel}
            onChange={(event) => {
              setQuery(event.target.value);
              setActive(0);
            }}
            onKeyDown={(event) => {
              if (event.key === "Escape") {
                event.preventDefault();
                setOpen(false);
              } else if (event.key === "ArrowDown") {
                event.preventDefault();
                setActive((index) => Math.min(index + 1, entries.length - 1));
              } else if (event.key === "ArrowUp") {
                event.preventDefault();
                setActive((index) => Math.max(index - 1, 0));
              } else if (event.key === "Enter") {
                event.preventDefault();
                const entry = entries[active];
                if (entry) choose(entry.family);
                else if (active === 0 && entries.length === 0) choose("");
              }
            }}
          />
          <ul className="font-picker-list" role="listbox" aria-label={ariaLabel}>
            <li
              role="option"
              aria-selected={value === ""}
              className={`font-picker-item${value === "" ? " selected" : ""}`}
              onMouseDown={(event) => event.preventDefault()}
              onClick={() => choose("")}
            >
              <span style={{ fontFamily: fallbackStack }}>{defaultLabel}</span>
            </li>
            {entries.map((font, index) => {
              const family = fontStack(font.family, fallbackStack);
              return (
                <li
                  key={font.family}
                  role="option"
                  aria-selected={font.family === value}
                  className={`font-picker-item${font.family === value ? " selected" : ""}${
                    index === active ? " active" : ""
                  }`}
                  onMouseEnter={() => setActive(index)}
                  onMouseDown={(event) => event.preventDefault()}
                  onClick={() => choose(font.family)}
                >
                  <span className="font-picker-name" style={{ fontFamily: family }}>
                    {font.family}
                  </span>
                  <span className="font-picker-sample" style={{ fontFamily: family }}>
                    Aa 0123
                  </span>
                  {font.monospace ? <span className="font-picker-tag">mono</span> : null}
                </li>
              );
            })}
            {entries.length === 0 ? (
              <li className="font-picker-empty">{searchLabel}</li>
            ) : null}
          </ul>
        </div>
      ) : null}
    </div>
  );
}
