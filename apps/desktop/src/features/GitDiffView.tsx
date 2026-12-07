import { useEffect, useMemo, useRef, useState } from "react";
import { monaco } from "../editor/models";
import { useI18n } from "../i18n";
import { useGitStore } from "../stores/git";
import { useUiStore } from "../stores/ui";
import { api } from "../ipc/api";
import type { GitDiffHunk } from "../ipc/types";

// A side-by-side diff inside the SCM panel. Monaco shows the two texts, and the
// list above it is the staging control: every hunk can be staged whole, or
// expanded to pick individual changed lines. Selected lines are the only thing
// sent to the core, which rebuilds a patch for exactly those ids — so a single
// added line can be staged without touching the rest of the hunk.
function changedLineIds(hunk: GitDiffHunk): number[] {
  return hunk.lines.filter((line) => line.kind !== " ").map((line) => line.id);
}

function hunkLabel(hunk: GitDiffHunk): string {
  const added = hunk.lines.filter((line) => line.kind === "+").length;
  const removed = hunk.lines.filter((line) => line.kind === "-").length;
  return `−${removed} +${added}`;
}

function languageOf(path: string): string {
  const extension = path.slice(path.lastIndexOf(".") + 1).toLowerCase();
  switch (extension) {
    case "c":
    case "cc":
    case "cpp":
    case "cxx":
    case "h":
    case "hh":
    case "hpp":
    case "hxx":
    case "inl":
    case "ipp":
    case "tpp":
      return "cpp";
    case "json":
      return "json";
    case "md":
      return "markdown";
    case "py":
      return "python";
    case "rs":
      return "rust";
    case "js":
    case "mjs":
    case "cjs":
      return "javascript";
    case "ts":
    case "tsx":
      return "typescript";
    case "yml":
    case "yaml":
      return "yaml";
    case "sh":
      return "shell";
    default:
      return "plaintext";
  }
}

export function GitDiffView() {
  const { t } = useI18n();
  const diff = useGitStore((state) => state.diff);
  const closeDiff = useGitStore((state) => state.closeDiff);
  const refresh = useGitStore((state) => state.refresh);
  const containerRef = useRef<HTMLDivElement | null>(null);
  const editorRef = useRef<monaco.editor.IStandaloneDiffEditor | null>(null);
  const [busy, setBusy] = useState(false);
  // Changed-line ids are selected by default, so the simple "stage this hunk"
  // path stays one click while line-level work is opt-out.
  const [selected, setSelected] = useState<Set<number>>(() => new Set());
  const [expanded, setExpanded] = useState<Set<number>>(() => new Set());

  const allChangedIds = useMemo(
    () => diff?.diff.hunks.flatMap(changedLineIds) ?? [],
    [diff],
  );

  // A new diff (another file, another direction, or a reload after applying)
  // resets both the selection and the expansion state.
  useEffect(() => {
    setSelected(new Set(allChangedIds));
    setExpanded(new Set());
  }, [diff?.path, diff?.staged, diff?.diff.hash, allChangedIds]);

  useEffect(() => {
    const container = containerRef.current;
    if (!container || !diff) return;
    const editor = monaco.editor.createDiffEditor(container, {
      readOnly: true,
      renderSideBySide: true,
      automaticLayout: true,
      originalEditable: false,
      ignoreTrimWhitespace: false,
      renderOverviewRuler: false,
      scrollBeyondLastLine: false,
      minimap: { enabled: false },
      fontSize: 13,
    });
    editorRef.current = editor;
    editor.setModel({
      original: monaco.editor.createModel(diff.left, languageOf(diff.path)),
      modified: monaco.editor.createModel(diff.right, languageOf(diff.path)),
    });
    return () => {
      const model = editor.getModel();
      editor.dispose();
      model?.original.dispose();
      model?.modified.dispose();
      editorRef.current = null;
    };
  }, [diff]);

  if (!diff) return null;

  const toggleLine = (id: number) => {
    setSelected((current) => {
      const next = new Set(current);
      if (next.has(id)) next.delete(id);
      else next.add(id);
      return next;
    });
  };

  const toggleHunk = (hunk: GitDiffHunk) => {
    const ids = changedLineIds(hunk);
    setSelected((current) => {
      const next = new Set(current);
      const allSelected = ids.every((id) => next.has(id));
      for (const id of ids) {
        if (allSelected) next.delete(id);
        else next.add(id);
      }
      return next;
    });
  };

  const toggleExpanded = (index: number) => {
    setExpanded((current) => {
      const next = new Set(current);
      if (next.has(index)) next.delete(index);
      else next.add(index);
      return next;
    });
  };

  const applySelection = async (ids: number[]) => {
    if (ids.length === 0) return;
    setBusy(true);
    try {
      await api.gitApplySelection(diff.path, diff.diff.hash, diff.staged, ids);
      await refresh();
      // Reload the diff so the list matches the new index state.
      await useGitStore.getState().openDiff(diff.path, diff.staged);
      useUiStore.getState().toast(
        "success",
        diff.staged
          ? t("scm.linesUnstaged", { count: ids.length })
          : t("scm.linesStaged", { count: ids.length }),
      );
    } catch (error) {
      useUiStore
        .getState()
        .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
    } finally {
      setBusy(false);
    }
  };

  const selectedIds = allChangedIds.filter((id) => selected.has(id));

  return (
    <div className="scm-diff-view">
      <div className="scm-diff-toolbar">
        <span className="scm-diff-title">{diff.path}</span>
        <div className="scm-diff-actions">
          {allChangedIds.length > 0 && !diff.binary ? (
            <button
              type="button"
              className="text-button"
              disabled={busy || selectedIds.length === 0}
              onClick={() => void applySelection(selectedIds)}
            >
              {diff.staged
                ? t("scm.unstageSelected", { count: selectedIds.length })
                : t("scm.stageSelected", { count: selectedIds.length })}
            </button>
          ) : null}
          <button type="button" className="text-button" onClick={closeDiff}>
            {t("common.close")}
          </button>
        </div>
      </div>
      {diff.binary ? (
        <div className="scm-diff-binary">{t("scm.binaryDiff")}</div>
      ) : (
        <>
          <div className="scm-hunk-list" role="list">
            {diff.diff.hunks.map((hunk, index) => {
              const ids = changedLineIds(hunk);
              const picked = ids.filter((id) => selected.has(id));
              const open = expanded.has(index);
              return (
                <div className="scm-hunk-block" role="listitem" key={hunk.header + index}>
                  <div className="scm-hunk-row">
                    <input
                      type="checkbox"
                      className="scm-line-check"
                      checked={ids.length > 0 && picked.length === ids.length}
                      aria-label={t("scm.selectHunkLines")}
                      disabled={busy || ids.length === 0}
                      onChange={() => toggleHunk(hunk)}
                    />
                    <code className="scm-hunk-header">{hunk.header}</code>
                    <span className="scm-hunk-counts">{hunkLabel(hunk)}</span>
                    <button
                      type="button"
                      className="text-button"
                      onClick={() => toggleExpanded(index)}
                    >
                      {open ? t("scm.hideLines") : t("scm.showLines")}
                    </button>
                    <button
                      type="button"
                      className="text-button"
                      disabled={busy || picked.length === 0}
                      onClick={() => void applySelection(picked)}
                    >
                      {diff.staged ? t("scm.unstageHunk") : t("scm.stageHunk")}
                    </button>
                  </div>
                  {open ? (
                    <div className="scm-hunk-lines">
                      {hunk.lines.map((line) => (
                        <label
                          key={line.id}
                          className={`scm-hunk-line scm-hunk-line-${line.kind === "+" ? "add" : line.kind === "-" ? "del" : "ctx"}`}
                        >
                          <input
                            type="checkbox"
                            className="scm-line-check"
                            checked={selected.has(line.id)}
                            disabled={busy || line.kind === " "}
                            onChange={() => toggleLine(line.id)}
                          />
                          <span className="scm-line-sign">{line.kind === " " ? " " : line.kind}</span>
                          <code className="scm-line-text">{line.text || " "}</code>
                        </label>
                      ))}
                    </div>
                  ) : null}
                </div>
              );
            })}
            {diff.diff.hunks.length === 0 ? (
              <div className="scm-empty">{t("scm.noDiff")}</div>
            ) : null}
          </div>
          <div className="scm-diff-editor" ref={containerRef} />
        </>
      )}
    </div>
  );
}
