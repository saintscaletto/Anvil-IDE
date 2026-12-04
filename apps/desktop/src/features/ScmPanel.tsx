import { useEffect, useState, type ReactNode } from "react";
import { Modal } from "../components/Modal";
import { BranchIcon, CheckIcon, CloseIcon, EditIcon, RefreshIcon } from "../components/Icons";
import { useGitStore } from "../stores/git";
import { useEditorStore } from "../stores/editor";
import { useWorkspaceStore } from "../stores/workspace";
import { useI18n } from "../i18n";
import { basename, dirname } from "../lib/paths";
import type { GitChange } from "../ipc/types";

function statusLetter(status: string): string {
  switch (status) {
    case "?":
      return "U";
    case "A":
      return "A";
    case "D":
      return "D";
    case "R":
      return "R";
    case "C":
      return "C";
    case "U":
      return "!";
    default:
      return "M";
  }
}

function statusClass(letter: string): string {
  return letter === "!" ? "conflict" : letter.toLowerCase();
}

function ChangeRow({
  change,
  letter,
  onOpen,
  onDiff,
  actionIcon,
  actionTitle,
  diffTitle,
  onAction,
}: {
  change: GitChange;
  letter: string;
  onOpen: () => void;
  onDiff: () => void;
  actionIcon: ReactNode;
  actionTitle: string;
  diffTitle: string;
  onAction: () => void;
}) {
  const directory = dirname(change.path);
  return (
    <div className="scm-row">
      <button type="button" className="scm-row-main" onClick={onOpen} title={change.path}>
        <span className={`scm-status scm-status-${statusClass(letter)}`}>{letter}</span>
        <span className="scm-path">
          <span className="scm-name">{basename(change.path)}</span>
          {directory ? <span className="scm-dir">{directory}</span> : null}
        </span>
      </button>
      <div className="scm-row-actions">
        <button
          type="button"
          className="scm-action"
          title={actionTitle}
          aria-label={`${actionTitle} ${change.path}`}
          onClick={onAction}
        >
          {actionIcon}
        </button>
        <button
          type="button"
          className="scm-action"
          title={diffTitle}
          aria-label={`${diffTitle} ${change.path}`}
          onClick={onDiff}
        >
          <EditIcon size={11} />
        </button>
      </div>
    </div>
  );
}

export function ScmPanel() {
  const { t } = useI18n();
  const root = useWorkspaceStore((state) => state.root);
  const status = useGitStore((state) => state.status);
  const loading = useGitStore((state) => state.loading);
  const diff = useGitStore((state) => state.diff);
  const refresh = useGitStore((state) => state.refresh);
  const stage = useGitStore((state) => state.stage);
  const unstage = useGitStore((state) => state.unstage);
  const commit = useGitStore((state) => state.commit);
  const openDiff = useGitStore((state) => state.openDiff);
  const closeDiff = useGitStore((state) => state.closeDiff);
  const reset = useGitStore((state) => state.reset);
  const [message, setMessage] = useState("");

  useEffect(() => {
    if (root) void refresh();
    else reset();
  }, [root, refresh, reset]);

  if (!root) {
    return (
      <div className="sidebar-panel">
        <div className="sidebar-header">{t("scm.title")}</div>
        <div className="sidebar-empty">
          <p>{t("scm.openFolder")}</p>
        </div>
      </div>
    );
  }

  const changes = status?.changes ?? [];
  const unstaged = changes.filter(
    (change) => change.worktree !== " " || change.index === "?",
  );
  const staged = changes.filter(
    (change) => change.index !== " " && change.index !== "?",
  );
  const openFile = (path: string) => {
    void useEditorStore.getState().openFile(path);
  };

  const submitCommit = async () => {
    const done = await commit(message);
    if (done) setMessage("");
  };

  return (
    <div className="sidebar-panel">
      <div className="sidebar-header">
        <span>{t("scm.title")}</span>
        <div className="sidebar-actions">
          <button
            type="button"
            className="icon-button"
            title={t("scm.refreshBranch")}
            aria-label={t("scm.refreshBranch")}
            onClick={() => void refresh()}
          >
            <RefreshIcon size={14} />
          </button>
        </div>
      </div>
      <div className="scm-panel">
        {status?.repository ? (
          <>
            <div className="scm-branch">
              <BranchIcon size={15} />
              <span className="scm-branch-name">
                {status.branch || t("scm.detachedHead")}
              </span>
              {status.unborn ? (
                <span className="scm-chip">{t("scm.unborn")}</span>
              ) : null}
              {status.ahead > 0 ? (
                <span className="scm-chip" title={t("scm.ahead")}>
                  ↑{status.ahead}
                </span>
              ) : null}
              {status.behind > 0 ? (
                <span className="scm-chip" title={t("scm.behind")}>
                  ↓{status.behind}
                </span>
              ) : null}
            </div>

            <div className="scm-section">
              <div className="scm-section-header">
                <span>{t("scm.staged")}</span>
                <span className="scm-count">{staged.length}</span>
                {staged.length > 0 ? (
                  <button
                    type="button"
                    className="text-button"
                    onClick={() => void unstage(staged.map((change) => change.path))}
                  >
                    {t("scm.unstageAll")}
                  </button>
                ) : null}
              </div>
              {staged.length === 0 ? (
                <div className="scm-empty">{t("scm.nothingStaged")}</div>
              ) : (
                staged.map((change) => (
                  <ChangeRow
                    key={`staged-${change.path}`}
                    change={change}
                    letter={statusLetter(change.index)}
                    onOpen={() => openFile(change.path)}
                    onDiff={() => void openDiff(change.path, true)}
                    actionIcon={<CloseIcon size={11} />}
                    actionTitle={t("scm.unstage")}
                    diffTitle={t("scm.showDiff")}
                    onAction={() => void unstage([change.path])}
                  />
                ))
              )}
            </div>

            <div className="scm-section">
              <div className="scm-section-header">
                <span>{t("scm.changes")}</span>
                <span className="scm-count">{unstaged.length}</span>
                {unstaged.length > 0 ? (
                  <button
                    type="button"
                    className="text-button"
                    onClick={() => void stage(unstaged.map((change) => change.path))}
                  >
                    {t("scm.stageAll")}
                  </button>
                ) : null}
              </div>
              {unstaged.length === 0 ? (
                <div className="scm-empty">
                  {loading ? t("scm.refreshing") : t("scm.noChanges")}
                </div>
              ) : (
                unstaged.map((change) => (
                  <ChangeRow
                    key={`unstaged-${change.path}`}
                    change={change}
                    letter={statusLetter(
                      change.worktree === " " ? change.index : change.worktree,
                    )}
                    onOpen={() => openFile(change.path)}
                    onDiff={() => void openDiff(change.path, false)}
                    actionIcon={<CheckIcon size={11} />}
                    actionTitle={t("scm.stage")}
                    diffTitle={t("scm.showDiff")}
                    onAction={() => void stage([change.path])}
                  />
                ))
              )}
            </div>

            <div className="scm-commit">
              <textarea
                value={message}
                onChange={(event) => setMessage(event.target.value)}
                placeholder={t("scm.commitPlaceholder")}
                aria-label={t("scm.commitMessage")}
                rows={3}
              />
              <button
                type="button"
                className="primary-button"
                disabled={staged.length === 0 || message.trim().length === 0}
                onClick={() => void submitCommit()}
              >
                {t("scm.commit")}
              </button>
            </div>
          </>
        ) : (
          <div className="sidebar-empty">
            <p>{t("scm.noRepo")}</p>
            <p className="muted">{status?.reason ?? t("scm.gitUnavailable")}</p>
          </div>
        )}
      </div>

      {diff ? (
        <Modal
          title={t("scm.diffTitle", { path: diff.path })}
          onClose={closeDiff}
          wide
          footer={
            <button type="button" className="primary-button" onClick={closeDiff}>
              {t("common.close")}
            </button>
          }
        >
          <pre className="git-diff">{diff.text || t("scm.noDiff")}</pre>
        </Modal>
      ) : null}
    </div>
  );
}
