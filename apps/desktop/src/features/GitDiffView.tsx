import { useEffect, useRef, useState } from "react";
import { monaco } from "../editor/models";
import { useI18n } from "../i18n";
import { useGitStore } from "../stores/git";
import { useUiStore } from "../stores/ui";
import { api } from "../ipc/api";
import type { GitDiffHunk } from "../ipc/types";

// A side-by-side diff inside the SCM panel. Monaco's diff editor is used for
// the text itself, and each hunk carries its own stage/unstage action so a
// change can be split without leaving the editor.
function hunkLineIds(hunk: GitDiffHunk): number[] {
  return hunk.lines.map((line) => line.id);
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

  const applyHunk = async (hunk: GitDiffHunk) => {
    setBusy(true);
    try {
      await api.gitApplySelection(
        diff.path,
        diff.diff.hash,
        diff.staged,
        hunkLineIds(hunk),
      );
      await refresh();
      // Reload the diff so the hunk list matches the new index state.
      await useGitStore.getState().openDiff(diff.path, diff.staged);
      useUiStore.getState().toast(
        "success",
        diff.staged ? t("scm.hunkUnstaged") : t("scm.hunkStaged"),
      );
    } catch (error) {
      useUiStore
        .getState()
        .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
    } finally {
      setBusy(false);
    }
  };

  const applyHunks = async (hunks: GitDiffHunk[]) => {
    setBusy(true);
    try {
      const ids = hunks.flatMap(hunkLineIds);
      await api.gitApplySelection(diff.path, diff.diff.hash, diff.staged, ids);
      await refresh();
      await useGitStore.getState().openDiff(diff.path, diff.staged);
    } catch (error) {
      useUiStore
        .getState()
        .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="scm-diff-view">
      <div className="scm-diff-toolbar">
        <span className="scm-diff-title">{diff.path}</span>
        <div className="scm-diff-actions">
          {diff.diff.hunks.length > 0 && !diff.binary ? (
            <button
              type="button"
              className="text-button"
              disabled={busy}
              onClick={() => void applyHunks(diff.diff.hunks)}
            >
              {diff.staged ? t("scm.unstageAllHunks") : t("scm.stageAllHunks")}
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
            {diff.diff.hunks.map((hunk, index) => (
              <div className="scm-hunk-row" role="listitem" key={hunk.header + index}>
                <code className="scm-hunk-header">{hunk.header}</code>
                <span className="scm-hunk-counts">{hunkLabel(hunk)}</span>
                <button
                  type="button"
                  className="text-button"
                  disabled={busy}
                  onClick={() => void applyHunk(hunk)}
                >
                  {diff.staged ? t("scm.unstageHunk") : t("scm.stageHunk")}
                </button>
              </div>
            ))}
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
