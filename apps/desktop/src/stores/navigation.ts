import { create } from "zustand";
import { api } from "../ipc/api";
import type { OutlineSymbol, RenameFileEdit } from "../ipc/types";
import { t } from "../i18n";
import { useUiStore } from "./ui";
import { useEditorStore } from "./editor";

export type SymbolPickerMode = "file" | "workspace";

interface NavigationState {
  outline: { path: string; symbols: OutlineSymbol[] } | null;
  outlineLoading: boolean;
  picker: SymbolPickerMode | null;
  pickerSymbols: OutlineSymbol[];
  pickerLoading: boolean;
  rename: {
    path: string;
    newName: string;
    files: RenameFileEdit[];
  } | null;
  renameBusy: boolean;

  loadOutline: (path: string | null) => Promise<void>;
  openPicker: (mode: SymbolPickerMode) => Promise<void>;
  setPicker: (mode: SymbolPickerMode | null) => void;
  searchPicker: (mode: SymbolPickerMode, query: string) => Promise<void>;
  startRename: (newName: string) => Promise<boolean>;
  cancelRename: () => void;
  applyRename: () => Promise<boolean>;
  reset: () => void;
}

function messageOf(error: unknown): string {
  return error instanceof Error ? error.message : t("nav.operationFailed");
}

function toastError(error: unknown): void {
  useUiStore.getState().toast("error", messageOf(error));
}

const empty = {
  outline: null as { path: string; symbols: OutlineSymbol[] } | null,
  outlineLoading: false,
  picker: null as SymbolPickerMode | null,
  pickerSymbols: [] as OutlineSymbol[],
  pickerLoading: false,
  rename: null as { path: string; newName: string; files: RenameFileEdit[] } | null,
  renameBusy: false,
};

export const useNavigationStore = create<NavigationState>((set, get) => ({
  ...empty,

  loadOutline: async (path) => {
    if (!path) {
      set({ outline: null, outlineLoading: false });
      return;
    }
    set({ outlineLoading: true });
    try {
      const result = await api.lspDocumentSymbols(path);
      set({ outline: { path, symbols: result.symbols }, outlineLoading: false });
    } catch {
      // The document may not be synchronized yet (no clangd, non-C++ file).
      // An empty outline is honest; it is not an error the user must dismiss.
      set({ outline: { path, symbols: [] }, outlineLoading: false });
    }
  },

  openPicker: async (mode) => {
    set({ picker: mode, pickerSymbols: [], pickerLoading: true });
    try {
      if (mode === "file") {
        const editor = useEditorStore.getState();
        const path = editor.activePath;
        if (!path) {
          set({ picker: null, pickerLoading: false });
          return;
        }
        const result = await api.lspDocumentSymbols(path);
        set({ pickerSymbols: result.symbols, pickerLoading: false });
      } else {
        const result = await api.workspaceSymbols("", 200);
        set({ pickerSymbols: result.symbols, pickerLoading: false });
      }
    } catch (error) {
      set({ pickerLoading: false });
      toastError(error);
    }
  },

  setPicker: (mode) => set({ picker: mode }),

  searchPicker: async (mode, query) => {
    if (mode === "file") {
      // File scope is a local filter; the symbol list is already loaded.
      return;
    }
    set({ pickerLoading: true });
    try {
      const result = await api.workspaceSymbols(query, 200);
      set({ pickerSymbols: result.symbols, pickerLoading: false });
    } catch (error) {
      set({ pickerLoading: false });
      toastError(error);
    }
  },

  startRename: async (newName) => {
    const editor = useEditorStore.getState();
    const path = editor.activePath;
    if (!path) return false;
    const position = { line: editor.cursor.line - 1, character: editor.cursor.column - 1 };
    const trimmed = newName.trim();
    if (!trimmed) return false;
    try {
      const preview = await api.lspRenamePreview(path, position, trimmed);
      if (preview.files.length === 0) {
        useUiStore.getState().toast("info", t("nav.renameNothing"));
        return false;
      }
      set({ rename: { path, newName: trimmed, files: preview.files } });
      return true;
    } catch (error) {
      toastError(error);
      return false;
    }
  },

  cancelRename: () => set({ rename: null }),

  applyRename: async () => {
    const rename = get().rename;
    if (!rename) return false;
    set({ renameBusy: true });
    try {
      const files = rename.files.map((file) => ({
        path: file.path,
        expectedMtime: file.expectedMtime,
        edits: file.edits,
      }));
      const result = await api.lspRenameApply(files);
      // Open models hold the pre-rename text; reload them so the editor never
      // shows stale content that a later save would write back.
      const open = useEditorStore.getState();
      for (const path of result.written) {
        if (open.tabs.some((tab) => tab.path === path)) {
          await open.reloadFromDisk(path, true);
        }
      }
      set({ rename: null });
      useUiStore
        .getState()
        .toast("success", t("nav.renameDone", { count: result.written.length }));
      await get().loadOutline(rename.path);
      return true;
    } catch (error) {
      toastError(error);
      return false;
    } finally {
      set({ renameBusy: false });
    }
  },

  reset: () => set({ ...empty }),
}));
