import { create } from "zustand";
import { api } from "../ipc/api";
import type { GitStatus } from "../ipc/types";
import { t } from "../i18n";
import { useUiStore } from "./ui";

interface GitDiffState {
  path: string;
  staged: boolean;
  text: string;
}

interface GitState {
  status: GitStatus | null;
  loading: boolean;
  diff: GitDiffState | null;
  refresh: () => Promise<void>;
  stage: (paths: string[]) => Promise<boolean>;
  unstage: (paths: string[]) => Promise<boolean>;
  commit: (message: string) => Promise<boolean>;
  openDiff: (path: string, staged: boolean) => Promise<void>;
  closeDiff: () => void;
  reset: () => void;
}

function messageOf(error: unknown): string {
  return error instanceof Error ? error.message : t("scm.operationFailed");
}

export const useGitStore = create<GitState>((set, get) => ({
  status: null,
  loading: false,
  diff: null,

  refresh: async () => {
    set({ loading: true });
    try {
      const status = await api.gitStatus();
      set({ status, loading: false });
    } catch (error) {
      set({ loading: false });
      useUiStore.getState().toast("error", messageOf(error));
    }
  },

  stage: async (paths) => {
    if (paths.length === 0) return false;
    try {
      await api.gitStage(paths);
      await get().refresh();
      return true;
    } catch (error) {
      useUiStore.getState().toast("error", messageOf(error));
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
      useUiStore.getState().toast("error", messageOf(error));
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
      useUiStore.getState().toast("error", messageOf(error));
      return false;
    }
  },

  openDiff: async (path, staged) => {
    try {
      const result = await api.gitDiff(path, staged);
      set({ diff: { path, staged, text: result.diff } });
    } catch (error) {
      useUiStore.getState().toast("error", messageOf(error));
    }
  },

  closeDiff: () => set({ diff: null }),
  reset: () => set({ status: null, loading: false, diff: null }),
}));
