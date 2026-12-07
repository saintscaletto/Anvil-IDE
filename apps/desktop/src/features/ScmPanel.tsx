import { useEffect, useMemo, useState, type ReactNode } from "react";
import { Modal } from "../components/Modal";
import {
  BranchIcon,
  CheckIcon,
  CloseIcon,
  EditIcon,
  RefreshIcon,
} from "../components/Icons";
import { useGitStore } from "../stores/git";
import { useEditorStore } from "../stores/editor";
import { useWorkspaceStore } from "../stores/workspace";
import { useUiStore } from "../stores/ui";
import { useI18n, type MessageKey } from "../i18n";
import { basename, dirname } from "../lib/paths";
import { openWorkspacePath } from "../actions";
import { GitDiffView } from "./GitDiffView";
import { api } from "../ipc/api";
import { bridge } from "../ipc/bridge";
import type { GitChange } from "../ipc/types";

type ScmSection = "changes" | "branches" | "history" | "stash" | "remotes";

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

function isConflict(change: GitChange): boolean {
  return (
    change.index === "U" ||
    change.worktree === "U" ||
    (change.index === "A" && change.worktree === "A") ||
    (change.index === "D" && change.worktree === "D")
  );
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
  secondaryIcon,
  secondaryTitle,
  onSecondary,
}: {
  change: GitChange;
  letter: string;
  onOpen: () => void;
  onDiff: () => void;
  actionIcon: ReactNode;
  actionTitle: string;
  diffTitle: string;
  onAction: () => void;
  secondaryIcon?: ReactNode;
  secondaryTitle?: string;
  onSecondary?: () => void;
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
        {secondaryIcon && onSecondary ? (
          <button
            type="button"
            className="scm-action"
            title={secondaryTitle}
            aria-label={`${secondaryTitle ?? ""} ${change.path}`}
            onClick={onSecondary}
          >
            {secondaryIcon}
          </button>
        ) : null}
      </div>
    </div>
  );
}

const NETWORK_TITLES: Record<"fetch" | "pull" | "push", MessageKey> = {
  fetch: "scm.fetchTitle",
  pull: "scm.pullTitle",
  push: "scm.pushTitle",
};

const NETWORK_LABELS: Record<"fetch" | "pull" | "push", MessageKey> = {
  fetch: "scm.fetch",
  pull: "scm.pull",
  push: "scm.push",
};

const SECTIONS: Array<{ id: ScmSection; labelKey: MessageKey }> = [
  { id: "changes", labelKey: "scm.sectionChanges" },
  { id: "branches", labelKey: "scm.sectionBranches" },
  { id: "history", labelKey: "scm.sectionHistory" },
  { id: "stash", labelKey: "scm.sectionStash" },
  { id: "remotes", labelKey: "scm.sectionRemotes" },
];

export function ScmPanel() {
  const { t } = useI18n();
  const root = useWorkspaceStore((state) => state.root);
  const status = useGitStore((state) => state.status);
  const loading = useGitStore((state) => state.loading);
  const diff = useGitStore((state) => state.diff);
  const branches = useGitStore((state) => state.branches);
  const commits = useGitStore((state) => state.commits);
  const commitPath = useGitStore((state) => state.commitPath);
  const stashes = useGitStore((state) => state.stashes);
  const remotes = useGitStore((state) => state.remotes);
  const blame = useGitStore((state) => state.blame);

  const refresh = useGitStore((state) => state.refresh);
  const noteFsActivity = useGitStore((state) => state.noteFsActivity);
  const stage = useGitStore((state) => state.stage);
  const unstage = useGitStore((state) => state.unstage);
  const commit = useGitStore((state) => state.commit);
  const discard = useGitStore((state) => state.discard);
  const openDiff = useGitStore((state) => state.openDiff);
  const closeDiff = useGitStore((state) => state.closeDiff);
  const loadBranches = useGitStore((state) => state.loadBranches);
  const switchBranch = useGitStore((state) => state.switchBranch);
  const deleteBranch = useGitStore((state) => state.deleteBranch);
  const loadLog = useGitStore((state) => state.loadLog);
  const loadBlame = useGitStore((state) => state.loadBlame);
  const clearBlame = useGitStore((state) => state.clearBlame);
  const loadStashes = useGitStore((state) => state.loadStashes);
  const stashPush = useGitStore((state) => state.stashPush);
  const stashApply = useGitStore((state) => state.stashApply);
  const stashDrop = useGitStore((state) => state.stashDrop);
  const merge = useGitStore((state) => state.merge);
  const rebase = useGitStore((state) => state.rebase);
  const abortOperation = useGitStore((state) => state.abortOperation);
  const loadRemotes = useGitStore((state) => state.loadRemotes);
  const fetch = useGitStore((state) => state.fetch);
  const pull = useGitStore((state) => state.pull);
  const push = useGitStore((state) => state.push);
  const reset = useGitStore((state) => state.reset);

  const [section, setSection] = useState<ScmSection>("changes");
  const [message, setMessage] = useState("");
  const [newBranch, setNewBranch] = useState("");
  const [stashMessage, setStashMessage] = useState("");
  const [remoteName, setRemoteName] = useState("");
  const [remoteUrl, setRemoteUrl] = useState("");
  const [forcePush, setForcePush] = useState(false);
  const [showPatch, setShowPatch] = useState<{ hash: string; patch: string } | null>(
    null,
  );

  useEffect(() => {
    if (!root) {
      reset();
      return;
    }
    void refresh();
    void loadBranches();
    void loadLog(null);
    void loadStashes();
    void loadRemotes();
  }, [root, refresh, loadBranches, loadLog, loadStashes, loadRemotes, reset]);

  // Status must never go stale: every watcher event schedules a coalesced
  // refresh, so an edit anywhere in the project reaches the panel in <1 s.
  useEffect(() => bridge.on("fs:changed", () => noteFsActivity()), [noteFsActivity]);

  const changes = status?.changes ?? [];
  const conflicts = useMemo(() => changes.filter(isConflict), [changes]);
  const unstaged = changes.filter(
    (change) => change.worktree !== " " || change.index === "?",
  );
  const staged = changes.filter(
    (change) => change.index !== " " && change.index !== "?",
  );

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

  const openFile = (path: string) => {
    void useEditorStore.getState().openFile(path);
  };

  const submitCommit = async () => {
    const done = await commit(message);
    if (done) setMessage("");
  };

  const confirmDiscard = (paths: string[], untracked: boolean) => {
    useUiStore.getState().showConfirm({
      title: t("scm.discardTitle"),
      message: untracked
        ? t("scm.discardUntrackedMessage", { paths: paths.join(", ") })
        : t("scm.discardMessage", { paths: paths.join(", ") }),
      confirmLabel: t("scm.discard"),
      danger: true,
      onConfirm: async () => {
        await discard(paths, untracked);
      },
    });
  };

  const createBranch = async () => {
    const name = newBranch.trim();
    if (!name) return;
    const ok = await switchBranch(name, true);
    if (ok) setNewBranch("");
  };

  const confirmDeleteBranch = (name: string) => {
    useUiStore.getState().showConfirm({
      title: t("scm.deleteBranchTitle"),
      message: t("scm.deleteBranchMessage", { name }),
      confirmLabel: t("common.delete"),
      danger: true,
      onConfirm: async () => {
        await deleteBranch(name, true);
      },
    });
  };

  const confirmMerge = (name: string) => {
    useUiStore.getState().showConfirm({
      title: t("scm.mergeTitle"),
      message: t("scm.mergeMessage", { name, current: status?.branch ?? "" }),
      confirmLabel: t("scm.merge"),
      onConfirm: async () => {
        await merge(name);
      },
    });
  };

  const confirmRebase = (name: string) => {
    useUiStore.getState().showConfirm({
      title: t("scm.rebaseTitle"),
      message: t("scm.rebaseMessage", { name, current: status?.branch ?? "" }),
      confirmLabel: t("scm.rebase"),
      danger: true,
      onConfirm: async () => {
        await rebase(name);
      },
    });
  };

  const showCommitPatch = async (hash: string) => {
    try {
      const result = await api.gitShow(hash);
      setShowPatch({ hash, patch: result.patch });
    } catch (error) {
      useUiStore
        .getState()
        .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
    }
  };

  // Every network action names the exact remote and refspec before it runs.
  const confirmNetwork = (
    kind: "fetch" | "pull" | "push",
    remote: string,
    refspec: string,
  ) => {
    const branch = status?.branch ?? "HEAD";
    const target = kind === "fetch" ? "-" : kind === "pull" ? branch : refspec;
    const command =
      kind === "fetch"
        ? `git fetch ${remote}`
        : kind === "pull"
          ? `git pull ${remote} ${branch}`
          : `git push ${remote} ${refspec}${forcePush ? " --force-with-lease" : ""}`;
    useUiStore.getState().showConfirm({
      title: t(NETWORK_TITLES[kind]),
      message: t("scm.networkConfirm", { command, remote, refspec: target }),
      confirmLabel: t(NETWORK_LABELS[kind]),
      danger: kind === "push" && forcePush,
      onConfirm: async () => {
        if (kind === "fetch") await fetch(remote);
        else if (kind === "pull") await pull(remote);
        else await push(remote, forcePush);
      },
    });
  };

  const addRemote = async () => {
    const name = remoteName.trim();
    const url = remoteUrl.trim();
    if (!name || !url) return;
    try {
      await api.gitRemoteAdd(name, url);
      setRemoteName("");
      setRemoteUrl("");
      await loadRemotes();
    } catch (error) {
      useUiStore
        .getState()
        .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
    }
  };

  const removeRemote = (name: string) => {
    useUiStore.getState().showConfirm({
      title: t("scm.removeRemoteTitle"),
      message: t("scm.removeRemoteMessage", { name }),
      confirmLabel: t("common.delete"),
      danger: true,
      onConfirm: async () => {
        try {
          await api.gitRemoteRemove(name);
          await loadRemotes();
        } catch (error) {
          useUiStore
            .getState()
            .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
        }
      },
    });
  };

  const cloneInto = async () => {
    const url = remoteUrl.trim();
    if (!url) {
      useUiStore.getState().toast("warning", t("scm.cloneUrlRequired"));
      return;
    }
    // The destination comes from the native folder dialog, never from a typed
    // path, so clone cannot write outside a directory the user chose.
    const chosen = await api.shellOpenFolder();
    if (chosen.cancelled || !chosen.path) return;
    const destination = chosen.path;
    useUiStore.getState().showConfirm({
      title: t("scm.cloneTitle"),
      message: t("scm.cloneMessage", { url, destination }),
      confirmLabel: t("scm.clone"),
      onConfirm: async () => {
        try {
          await api.gitClone(url, destination);
          await openWorkspacePath(destination);
        } catch (error) {
          useUiStore
            .getState()
            .toast("error", error instanceof Error ? error.message : t("scm.operationFailed"));
        }
      },
    });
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
              {status.detached ? (
                <span className="scm-chip">{t("scm.detachedHead")}</span>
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

            {status.operation !== "none" ? (
              <div className="scm-operation">
                <span className="scm-operation-label">
                  {t("scm.operationInProgress", { operation: status.operation })}
                </span>
                <div className="scm-operation-actions">
                  <button
                    type="button"
                    className="text-button"
                    onClick={() => {
                      const operation = status.operation;
                      useUiStore.getState().showConfirm({
                        title: t("scm.abortTitle"),
                        message: t("scm.abortMessage", { operation }),
                        confirmLabel: t("scm.abort"),
                        danger: true,
                        onConfirm: async () => {
                          if (operation === "merge" || operation === "rebase" ||
                              operation === "cherry-pick") {
                            await abortOperation(operation);
                          }
                        },
                      });
                    }}
                  >
                    {t("scm.abort")}
                  </button>
                  <button
                    type="button"
                    className="text-button"
                    onClick={async () => {
                      const operation = status.operation;
                      if (operation === "none" || operation === "revert" || operation === "bisect") {
                        return;
                      }
                      try {
                        await api.gitContinue(operation);
                        await refresh();
                      } catch (error) {
                        useUiStore.getState().toast(
                          "error",
                          error instanceof Error ? error.message : t("scm.operationFailed"),
                        );
                      }
                    }}
                  >
                    {t("scm.continue")}
                  </button>
                </div>
              </div>
            ) : null}

            {conflicts.length > 0 ? (
              <div className="scm-section scm-conflicts">
                <div className="scm-section-header">
                  <span>{t("scm.conflicts")}</span>
                  <span className="scm-count">{conflicts.length}</span>
                </div>
                {conflicts.map((change) => (
                  <div className="scm-row" key={`conflict-${change.path}`}>
                    <button
                      type="button"
                      className="scm-row-main"
                      onClick={() => openFile(change.path)}
                      title={t("scm.openConflicted")}
                    >
                      <span className="scm-status scm-status-conflict">!</span>
                      <span className="scm-path">
                        <span className="scm-name">{basename(change.path)}</span>
                        <span className="scm-dir">{dirname(change.path)}</span>
                      </span>
                    </button>
                  </div>
                ))}
              </div>
            ) : null}

            <div className="scm-tabs" role="tablist">
              {SECTIONS.map((item) => (
                <button
                  key={item.id}
                  type="button"
                  role="tab"
                  aria-selected={section === item.id}
                  className={`scm-tab${section === item.id ? " active" : ""}`}
                  onClick={() => setSection(item.id)}
                >
                  {t(item.labelKey)}
                </button>
              ))}
            </div>

            {section === "changes" ? (
              <>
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
                        secondaryIcon={<CloseIcon size={11} />}
                        secondaryTitle={
                          change.index === "?" ? t("scm.deleteUntracked") : t("scm.discard")
                        }
                        onSecondary={() =>
                          confirmDiscard([change.path], change.index === "?")
                        }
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
                  <div className="scm-commit-actions">
                    <button
                      type="button"
                      className="secondary-button"
                      disabled={changes.length === 0}
                      onClick={() => {
                        useUiStore.getState().showPrompt({
                          title: t("scm.stashTitle"),
                          label: t("scm.stashMessage"),
                          onSubmit: async (value) => {
                            await stashPush(value.trim());
                          },
                        });
                      }}
                    >
                      {t("scm.stash")}
                    </button>
                    <button
                      type="button"
                      className="primary-button"
                      disabled={staged.length === 0 || message.trim().length === 0}
                      onClick={() => void submitCommit()}
                    >
                      {t("scm.commit")}
                    </button>
                  </div>
                </div>
              </>
            ) : null}

            {section === "branches" ? (
              <div className="scm-section">
                <div className="scm-inline-form">
                  <input
                    value={newBranch}
                    onChange={(event) => setNewBranch(event.target.value)}
                    placeholder={t("scm.newBranchPlaceholder")}
                    aria-label={t("scm.newBranch")}
                    onKeyDown={(event) => {
                      if (event.key === "Enter") void createBranch();
                    }}
                  />
                  <button
                    type="button"
                    className="secondary-button"
                    disabled={!newBranch.trim()}
                    onClick={() => void createBranch()}
                  >
                    {t("scm.createBranch")}
                  </button>
                </div>
                {branches.map((branch) => (
                  <div className="scm-row" key={`branch-${branch.name}`}>
                    <button
                      type="button"
                      className="scm-row-main"
                      onClick={() => {
                        if (!branch.current) void switchBranch(branch.name);
                      }}
                      title={branch.name}
                    >
                      <span
                        className={`scm-status${branch.current ? " scm-status-branch" : ""}`}
                      >
                        {branch.current ? "●" : "○"}
                      </span>
                      <span className="scm-path">
                        <span className="scm-name">{branch.name}</span>
                        {branch.upstream ? (
                          <span className="scm-dir">{branch.upstream}</span>
                        ) : null}
                      </span>
                      {branch.ahead > 0 ? (
                        <span className="scm-chip">↑{branch.ahead}</span>
                      ) : null}
                      {branch.behind > 0 ? (
                        <span className="scm-chip">↓{branch.behind}</span>
                      ) : null}
                    </button>
                    <div className="scm-row-actions">
                      {!branch.current ? (
                        <>
                          <button
                            type="button"
                            className="scm-action"
                            title={t("scm.merge")}
                            aria-label={`${t("scm.merge")} ${branch.name}`}
                            onClick={() => confirmMerge(branch.name)}
                          >
                            <BranchIcon size={11} />
                          </button>
                          <button
                            type="button"
                            className="scm-action"
                            title={t("scm.rebase")}
                            aria-label={`${t("scm.rebase")} ${branch.name}`}
                            onClick={() => confirmRebase(branch.name)}
                          >
                            <EditIcon size={11} />
                          </button>
                          <button
                            type="button"
                            className="scm-action"
                            title={t("common.delete")}
                            aria-label={`${t("common.delete")} ${branch.name}`}
                            onClick={() => confirmDeleteBranch(branch.name)}
                          >
                            <CloseIcon size={11} />
                          </button>
                        </>
                      ) : null}
                    </div>
                  </div>
                ))}
                {branches.length === 0 ? (
                  <div className="scm-empty">{t("scm.noBranches")}</div>
                ) : null}
              </div>
            ) : null}

            {section === "history" ? (
              <div className="scm-section">
                <div className="scm-section-header">
                  <span>
                    {commitPath
                      ? t("scm.historyForFile", { path: basename(commitPath) })
                      : t("scm.historyAll")}
                  </span>
                  {commits.length > 0 ? (
                    <span className="scm-count">{commits.length}</span>
                  ) : null}
                  {commitPath ? (
                    <button
                      type="button"
                      className="text-button"
                      onClick={() => void loadLog(null)}
                    >
                      {t("scm.showAllHistory")}
                    </button>
                  ) : null}
                </div>
                {commits.map((entry) => (
                  <button
                    type="button"
                    className="scm-commit-row"
                    key={entry.hash}
                    title={`${entry.hash} · ${entry.author} · ${entry.date}`}
                    onClick={() => void showCommitPatch(entry.hash)}
                  >
                    <span className="scm-commit-subject">{entry.subject}</span>
                    <span className="scm-commit-meta">
                      <code>{entry.shortHash}</code> · {entry.author} · {entry.date}
                    </span>
                  </button>
                ))}
                {commits.length === 0 ? (
                  <div className="scm-empty">{t("scm.noHistory")}</div>
                ) : null}
              </div>
            ) : null}

            {section === "stash" ? (
              <div className="scm-section">
                <div className="scm-inline-form">
                  <input
                    value={stashMessage}
                    onChange={(event) => setStashMessage(event.target.value)}
                    placeholder={t("scm.stashMessage")}
                    aria-label={t("scm.stashMessage")}
                  />
                  <button
                    type="button"
                    className="secondary-button"
                    disabled={changes.length === 0}
                    onClick={async () => {
                      const ok = await stashPush(stashMessage.trim());
                      if (ok) setStashMessage("");
                    }}
                  >
                    {t("scm.stash")}
                  </button>
                </div>
                {stashes.map((entry) => (
                  <div className="scm-row" key={`stash-${entry.index}`}>
                    <div className="scm-row-main scm-row-static">
                      <span className="scm-status scm-status-stash">≡</span>
                      <span className="scm-path">
                        <span className="scm-name">
                          {entry.message || `stash@{${entry.index}}`}
                        </span>
                        <span className="scm-dir">
                          {"stash@{"}
                          {entry.index}
                          {"}"}
                          {entry.branch ? ` · ${entry.branch}` : ""}
                        </span>
                      </span>
                    </div>
                    <div className="scm-row-actions">
                      <button
                        type="button"
                        className="scm-action"
                        title={t("scm.stashPop")}
                        aria-label={`${t("scm.stashPop")} ${entry.index}`}
                        onClick={() => void stashApply(entry.index, true)}
                      >
                        <CheckIcon size={11} />
                      </button>
                      <button
                        type="button"
                        className="scm-action"
                        title={t("scm.stashApply")}
                        aria-label={`${t("scm.stashApply")} ${entry.index}`}
                        onClick={() => void stashApply(entry.index, false)}
                      >
                        <EditIcon size={11} />
                      </button>
                      <button
                        type="button"
                        className="scm-action"
                        title={t("scm.stashDrop")}
                        aria-label={`${t("scm.stashDrop")} ${entry.index}`}
                        onClick={() => {
                          useUiStore.getState().showConfirm({
                            title: t("scm.stashDropTitle"),
                            message: t("scm.stashDropMessage", { index: entry.index }),
                            confirmLabel: t("common.delete"),
                            danger: true,
                            onConfirm: async () => {
                              await stashDrop(entry.index);
                            },
                          });
                        }}
                      >
                        <CloseIcon size={11} />
                      </button>
                    </div>
                  </div>
                ))}
                {stashes.length === 0 ? (
                  <div className="scm-empty">{t("scm.noStashes")}</div>
                ) : null}
              </div>
            ) : null}

            {section === "remotes" ? (
              <div className="scm-section">
                {remotes.map((remote) => (
                  <div className="scm-remote" key={`remote-${remote.name}`}>
                    <div className="scm-remote-head">
                      <span className="scm-name">{remote.name}</span>
                      <button
                        type="button"
                        className="scm-action"
                        title={t("scm.removeRemote")}
                        aria-label={`${t("scm.removeRemote")} ${remote.name}`}
                        onClick={() => removeRemote(remote.name)}
                      >
                        <CloseIcon size={11} />
                      </button>
                    </div>
                    <div className="scm-remote-url" title={remote.url}>
                      {remote.url}
                    </div>
                    <div className="scm-remote-actions">
                      <button
                        type="button"
                        className="text-button"
                        onClick={() => confirmNetwork("fetch", remote.name, "")}
                      >
                        {t("scm.fetch")}
                      </button>
                      <button
                        type="button"
                        className="text-button"
                        onClick={() => confirmNetwork("pull", remote.name, "")}
                      >
                        {t("scm.pull")}
                      </button>
                      <button
                        type="button"
                        className="text-button"
                        onClick={() =>
                          confirmNetwork(
                            "push",
                            remote.name,
                            `${status.branch || "HEAD"}:refs/heads/${status.branch || "HEAD"}`,
                          )
                        }
                      >
                        {t("scm.push")}
                      </button>
                    </div>
                  </div>
                ))}
                {remotes.length === 0 ? (
                  <div className="scm-empty">{t("scm.noRemotes")}</div>
                ) : null}

                <label className="scm-checkbox">
                  <input
                    type="checkbox"
                    checked={forcePush}
                    onChange={(event) => setForcePush(event.target.checked)}
                  />
                  <span>{t("scm.forcePushWithLease")}</span>
                </label>

                <div className="scm-remote-form">
                  <input
                    value={remoteName}
                    onChange={(event) => setRemoteName(event.target.value)}
                    placeholder={t("scm.remoteName")}
                    aria-label={t("scm.remoteName")}
                  />
                  <input
                    value={remoteUrl}
                    onChange={(event) => setRemoteUrl(event.target.value)}
                    placeholder={t("scm.remoteUrlPlaceholder")}
                    aria-label={t("scm.remoteUrl")}
                    spellCheck={false}
                  />
                  <div className="scm-remote-form-actions">
                    <button
                      type="button"
                      className="secondary-button"
                      disabled={!remoteName.trim() || !remoteUrl.trim()}
                      onClick={() => void addRemote()}
                    >
                      {t("scm.addRemote")}
                    </button>
                    <button
                      type="button"
                      className="secondary-button"
                      onClick={() => void cloneInto()}
                    >
                      {t("scm.clone")}
                    </button>
                  </div>
                </div>
              </div>
            ) : null}
          </>
        ) : (
          <div className="sidebar-empty">
            <p>{t("scm.noRepo")}</p>
            <p className="muted">{status?.reason ?? t("scm.gitUnavailable")}</p>
          </div>
        )}
      </div>

      {blame ? (
        <Modal
          title={t("scm.blameTitle", { path: blame.path })}
          onClose={clearBlame}
          wide
          footer={
            <button type="button" className="primary-button" onClick={clearBlame}>
              {t("common.close")}
            </button>
          }
        >
          <table className="scm-blame-table">
            <tbody>
              {blame.lines.map((line) => (
                <tr key={`blame-${line.line}`}>
                  <td className="scm-blame-line">{line.line}</td>
                  <td>
                    <code>{line.shortHash}</code>
                  </td>
                  <td>{line.author}</td>
                  <td>{line.summary}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </Modal>
      ) : null}

      {showPatch ? (
        <Modal
          title={t("scm.commitPatchTitle", { hash: showPatch.hash.slice(0, 8) })}
          onClose={() => setShowPatch(null)}
          wide
          footer={
            <button
              type="button"
              className="primary-button"
              onClick={() => setShowPatch(null)}
            >
              {t("common.close")}
            </button>
          }
        >
          <pre className="git-diff">{showPatch.patch || t("scm.noDiff")}</pre>
        </Modal>
      ) : null}

      {diff ? (
        <Modal
          title={t("scm.diffTitle", { path: diff.path })}
          onClose={closeDiff}
          wide
          className="scm-diff-modal"
          footer={
            <>
              <button
                type="button"
                className="secondary-button"
                onClick={() => {
                  // Per-file history: close the diff, switch to the history
                  // tab and ask for this path only.
                  const path = diff.path;
                  closeDiff();
                  setSection("history");
                  void loadLog(path);
                }}
              >
                {t("scm.fileHistory")}
              </button>
              <button
                type="button"
                className="secondary-button"
                onClick={() => void loadBlame(diff.path)}
              >
                {t("scm.showBlame")}
              </button>
              <button type="button" className="primary-button" onClick={closeDiff}>
                {t("common.close")}
              </button>
            </>
          }
        >
          <GitDiffView />
        </Modal>
      ) : null}
    </div>
  );
}
