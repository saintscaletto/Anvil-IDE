import { create } from "zustand";
import { api } from "../ipc/api";
import type {
  GitBlameLine,
  GitBranch,
  GitCommitInfo,
  GitFileDiff,
  GitOperationResult,
  GitRemote,
  GitStashEntry,
  GitStatus,
} from "../ipc/types";
import { t } from "../i18n";
import { useUiStore } from "./ui";

export interface GitDiffState {
  path: string;
  staged: boolean;
  diff: GitFileDiff;
  left: string;
  right: string;
  binary: boolean;
}

interface GitState {
  status: GitStatus | null;
  loading: boolean;
  diff: GitDiffState | null;
  branches: GitBranch[];
  branchesLoaded: boolean;
  commits: GitCommitInfo[];
  commitPath: string | null;
  stashes: GitStashEntry[];
  remotes: GitRemote[];
  blame: { path: string; lines: GitBlameLine[] } | null;

  refresh: () => Promise<void>;
  noteFsActivity: () => void;
  stage: (paths: string[]) => Promise<boolean>;
  unstage: (paths: string[]) => Promise<boolean>;
  commit: (message: string) => Promise<boolean>;
  discard: (paths: string[], untracked: boolean) => Promise<boolean>;
  openDiff: (path: string, staged: boolean) => Promise<void>;
  closeDiff: () => void;
  loadBranches: () => Promise<void>;
  switchBranch: (name: string, create?: boolean) => Promise<boolean>;
  deleteBranch: (name: string, force?: boolean) => Promise<boolean>;
  loadLog: (path: string | null) => Promise<void>;
  loadBlame: (path: string) => Promise<void>;
  clearBlame: () => void;
  loadStashes: () => Promise<void>;
  stashPush: (message: string) => Promise<boolean>;
  stashApply: (index: number, pop: boolean) => Promise<boolean>;
  stashDrop: (index: number) => Promise<boolean>;
  merge: (branch: string) => Promise<GitOperationResult | null>;
  rebase: (branch: string) => Promise<GitOperationResult | null>;
  abortOperation: (operation: "merge" | "rebase" | "cherry-pick") => Promise<boolean>;
  loadRemotes: () => Promise<void>;
  fetch: (remote: string) => Promise<boolean>;
  pull: (remote: string) => Promise<boolean>;
  push: (remote: string, force: boolean) => Promise<boolean>;
  reset: () => void;
}

function messageOf(error: unknown): string {
  return error instanceof Error ? error.message : t("scm.operationFailed");
}

function toastError(error: unknown): void {
  useUiStore.getState().toast("error", messageOf(error));
}

// Git reports an exhausted credential path in a few stable ways. When one of
// them appears and the user chose the prompt mode, the UI offers the token
// dialog instead of repeating a wall of transport output.
function needsCredential(error: unknown): boolean {
  const text = messageOf(error).toLowerCase();
  return (
    text.includes("authentication failed") ||
    text.includes("could not read username") ||
    text.includes("could not read password") ||
    text.includes("terminal prompts disabled") ||
    text.includes("invalid username or password") ||
    text.includes("403")
  );
}

function hostOf(url: string): string {
  const scheme = url.indexOf("://");
  if (scheme >= 0) {
    const rest = url.slice(scheme + 3);
    const slash = rest.indexOf("/");
    const authority = slash >= 0 ? rest.slice(0, slash) : rest;
    const at = authority.lastIndexOf("@");
    return at >= 0 ? authority.slice(at + 1) : authority;
  }
  // scp-style remotes have no protocol to prompt for; SSH handles its own
  // authentication through the agent.
  return "";
}

// The watcher fires once per changed path and a checkout can touch hundreds,
// so Git refreshes are coalesced into one status read per burst.
let refreshTimer = 0;
let refreshInFlight = false;
let refreshQueued = false;

const emptyState = {
  status: null as GitStatus | null,
  loading: false,
  diff: null as GitDiffState | null,
  branches: [] as GitBranch[],
  branchesLoaded: false,
  commits: [] as GitCommitInfo[],
  commitPath: null as string | null,
  stashes: [] as GitStashEntry[],
  remotes: [] as GitRemote[],
  blame: null as { path: string; lines: GitBlameLine[] } | null,
};

// A transport failure that looks like an exhausted credential path becomes a
// token dialog; anything else is reported as-is. Prompt mode only: with Git's
// own helper configured, Anvil must not second-guess it.
function offerCredential(
  state: GitState,
  error: unknown,
  remote: string,
  retry: () => Promise<boolean>,
): void {
  if (!needsCredential(error)) {
    toastError(error);
    return;
  }
  const found = state.remotes.find((item) => item.name === remote);
  const url = found?.url ?? "";
  const host = hostOf(url);
  if (!host || !url.startsWith("https://")) {
    // SSH and local remotes authenticate through the agent or the filesystem;
    // Anvil has nothing to ask for.
    toastError(error);
    return;
  }
  useUiStore.getState().showCredentialPrompt({
    host,
    protocol: "https",
    retry: async () => {
      await retry();
    },
  });
}

async function readWorktree(path: string): Promise<string> {
  try {
    const file = await api.readFile(path, 4 * 1024 * 1024);
    return file.content;
  } catch {
    // A deleted or unreadable file has no worktree side; the diff still shows
    // the removal instead of failing the whole view.
    return "";
  }
}

export const useGitStore = create<GitState>((set, get) => ({
  ...emptyState,

  refresh: async () => {
    if (refreshInFlight) {
      refreshQueued = true;
      return;
    }
    refreshInFlight = true;
    set({ loading: true });
    try {
      const status = await api.gitStatus();
      set({ status, loading: false });
    } catch (error) {
      set({ loading: false });
      toastError(error);
    } finally {
      refreshInFlight = false;
      if (refreshQueued) {
        refreshQueued = false;
        void get().refresh();
      }
    }
  },

  noteFsActivity: () => {
    if (refreshTimer !== 0) window.clearTimeout(refreshTimer);
    // 250 ms is well inside the one-second promise in IMP-011 and still
    // coalesces the burst of events a checkout or a build produces.
    refreshTimer = window.setTimeout(() => {
      refreshTimer = 0;
      void get().refresh();
    }, 250);
  },

  stage: async (paths) => {
    if (paths.length === 0) return false;
    try {
      await api.gitStage(paths);
      await get().refresh();
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  unstage: async (paths) => {
    if (paths.length === 0) return false;
    try {
      await api.gitUnstage(paths);
      await get().refresh();
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  commit: async (message) => {
    const trimmed = message.trim();
    if (!trimmed) {
      useUiStore.getState().toast("warning", t("scm.commitEmpty"));
      return false;
    }
    try {
      const result = await api.gitCommit(trimmed);
      await get().refresh();
      useUiStore
        .getState()
        .toast("success", result.summary || t("scm.committed"));
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  discard: async (paths, untracked) => {
    if (paths.length === 0) return false;
    try {
      const status = await api.gitDiscard(paths, untracked);
      set({ status });
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  openDiff: async (path, staged) => {
    try {
      const [diff, head, index] = await Promise.all([
        api.gitFileDiff(path, staged),
        api.gitFileContent(path, "head"),
        api.gitFileContent(path, "index"),
      ]);
      // The panes must show the same pair of texts the diff and its hunk ids
      // were computed from, or a hunk button would stage lines that are not
      // the ones on screen:
      //   unstaged: index -> working copy  (git diff)
      //   staged:   HEAD -> index          (git diff --cached)
      const left = staged ? head.text : index.text;
      const right = staged ? index.text : await readWorktree(path);
      set({ diff: { path, staged, diff, left, right, binary: diff.binary } });
    } catch (error) {
      toastError(error);
    }
  },

  closeDiff: () => set({ diff: null }),

  loadBranches: async () => {
    try {
      const result = await api.gitBranches();
      set({ branches: result.branches, branchesLoaded: true });
    } catch (error) {
      toastError(error);
    }
  },

  switchBranch: async (name, create = false) => {
    try {
      const status = await api.gitSwitch(name, create);
      set({ status });
      await get().loadBranches();
      await get().loadLog(null);
      useUiStore.getState().toast("success", t("scm.branchSwitched", { name }));
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  deleteBranch: async (name, force = false) => {
    try {
      await api.gitBranchDelete(name, force);
      await get().loadBranches();
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  loadLog: async (path) => {
    try {
      const result = await api.gitLog(path, 100);
      set({ commits: result.commits, commitPath: path });
    } catch (error) {
      toastError(error);
    }
  },

  loadBlame: async (path) => {
    try {
      const result = await api.gitBlame(path);
      set({ blame: { path, lines: result.lines } });
    } catch (error) {
      toastError(error);
    }
  },

  clearBlame: () => set({ blame: null }),

  loadStashes: async () => {
    try {
      const result = await api.gitStashList();
      set({ stashes: result.stashes });
    } catch (error) {
      toastError(error);
    }
  },

  stashPush: async (message) => {
    try {
      const status = await api.gitStashPush(message);
      set({ status });
      await get().loadStashes();
      useUiStore.getState().toast("success", t("scm.stashCreated"));
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  stashApply: async (index, pop) => {
    try {
      const status = await api.gitStashApply(index, pop);
      set({ status });
      await get().loadStashes();
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  stashDrop: async (index) => {
    try {
      const result = await api.gitStashDrop(index);
      set({ stashes: result.stashes });
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  merge: async (branch) => {
    try {
      const result = await api.gitMerge(branch);
      set({ status: result.status });
      await get().loadBranches();
      await get().loadLog(null);
      if (result.ok) {
        useUiStore.getState().toast("success", t("scm.mergeDone", { branch }));
      } else {
        useUiStore.getState().toast("warning", t("scm.conflictsDetected", {
          count: result.conflicts.length,
        }));
      }
      return result;
    } catch (error) {
      toastError(error);
      return null;
    }
  },

  rebase: async (branch) => {
    try {
      const result = await api.gitRebase(branch);
      set({ status: result.status });
      await get().loadBranches();
      await get().loadLog(null);
      if (result.ok) {
        useUiStore.getState().toast("success", t("scm.rebaseDone", { branch }));
      } else {
        useUiStore.getState().toast("warning", t("scm.conflictsDetected", {
          count: result.conflicts.length,
        }));
      }
      return result;
    } catch (error) {
      toastError(error);
      return null;
    }
  },

  abortOperation: async (operation) => {
    try {
      const status = await api.gitAbort(operation);
      set({ status });
      await get().refresh();
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  loadRemotes: async () => {
    try {
      const result = await api.gitRemotes();
      set({ remotes: result.remotes });
    } catch (error) {
      toastError(error);
    }
  },

  fetch: async (remote) => {
    const retry = () => get().fetch(remote);
    try {
      const result = await api.gitFetch(remote);
      set({ status: result.status });
      useUiStore.getState().toast("success", t("scm.fetchDone", { remote }));
      return true;
    } catch (error) {
      offerCredential(get(), error, remote, retry);
      return false;
    }
  },

  pull: async (remote) => {
    const retry = () => get().pull(remote);
    try {
      const result = await api.gitPull(remote);
      set({ status: result.status });
      await get().refresh();
      useUiStore.getState().toast("success", t("scm.pullDone", { remote }));
      return true;
    } catch (error) {
      offerCredential(get(), error, remote, retry);
      return false;
    }
  },

  push: async (remote, force) => {
    const retry = () => get().push(remote, force);
    try {
      const result = await api.gitPush(remote, undefined, force);
      set({ status: result.status });
      useUiStore.getState().toast("success", t("scm.pushDone", { remote }));
      return true;
    } catch (error) {
      offerCredential(get(), error, remote, retry);
      return false;
    }
  },

  reset: () => {
    if (refreshTimer !== 0) {
      window.clearTimeout(refreshTimer);
      refreshTimer = 0;
    }
    set({ ...emptyState });
  },
}));
