import { bridge } from "./bridge";
import type {
  DirListing,
  FileReadResult,
  FontListResult,
  FsChangedPayload,
  GitBranches,
  GitBlameLine,
  GitCommitInfo,
  GitCredentialStatus,
  GitDiffResult,
  GitFileContent,
  GitFileDiff,
  GitInfo,
  GitNetworkStatus,
  GitOperationResult,
  GitRemote,
  GitStashEntry,
  GitStatus,
  OutlineSymbol,
  RenameFileEdit,
  RenameFilePayload,
  LspCompletionResponse,
  LspDiagnostic,
  LspHover,
  LspLocationsResult,
  LspPosition,
  LspRange,
  LspSignatureHelp,
  LspStatusPayload,
  RecentProject,
  SearchFilesResult,
  SecurityInfo,
  Settings,
  SystemInfo,
  WorkspaceOpenResult,
} from "./types";

export interface LspTextChange {
  range?: LspRange;
  text: string;
}

export const api = {
  systemInfo: () => bridge.request<SystemInfo>("system/info", {}, 10_000),

  openWorkspace: (path: string) =>
    bridge.request<WorkspaceOpenResult>("workspace/open", { path }, 20_000),

  closeWorkspace: () => bridge.request<{ ok: boolean }>("workspace/close", {}, 10_000),

  saveWorkspaceState: (tabs: string[], active: string) =>
    bridge.request<{ ok: boolean }>("workspace/saveState", { tabs, active }, 8_000),

  readFile: (path: string, maxBytes?: number) =>
    bridge.request<FileReadResult>(
      "fs/read",
      maxBytes === undefined ? { path } : { path, maxBytes },
      20_000,
    ),

  writeFile: (
    path: string,
    content: string,
    expectedMtime?: number,
    force?: boolean,
  ) =>
    bridge.request<{ path: string; mtime: number; size: number }>(
      "fs/write",
      {
        path,
        content,
        ...(expectedMtime === undefined ? {} : { expectedMtime }),
        ...(force ? { force: true } : {}),
      },
      30_000,
    ),

  listDir: (path: string) =>
    bridge.request<DirListing>("fs/list", { path }, 20_000),

  stat: (path: string) =>
    bridge.request<{
      path: string;
      isDir: boolean;
      isFile: boolean;
      isSymlink: boolean;
      size: number;
      mtime: number;
    }>("fs/stat", { path }, 10_000),

  createEntry: (path: string, kind: "file" | "directory") =>
    bridge.request<{ path: string; isDir: boolean; isFile: boolean }>(
      "fs/create",
      { path, kind },
      10_000,
    ),

  renameEntry: (from: string, to: string) =>
    bridge.request<{ path: string }>("fs/rename", { from, to }, 10_000),

  deleteEntry: (path: string, recursive = false) =>
    bridge.request<{ ok: boolean }>("fs/delete", { path, recursive }, 10_000),

  searchFiles: (query: string, limit = 200) =>
    bridge.request<SearchFilesResult>("fs/searchFiles", { query, limit }, 10_000),

  settingsSet: (key: string, value: unknown) =>
    bridge.request<Settings>("settings/set", { key, value }, 10_000),

  securityStatus: () => bridge.request<SecurityInfo>("security/status", {}, 10_000),

  gitBranch: () => bridge.request<GitInfo>("git/branch", {}, 8_000),

  gitStatus: () => bridge.request<GitStatus>("git/status", {}, 20_000),

  gitDiff: (path: string, staged: boolean) =>
    bridge.request<GitDiffResult>("git/diff", { path, staged }, 20_000),

  gitStage: (paths: string[]) =>
    bridge.request<{ ok: boolean }>("git/stage", { paths }, 20_000),

  gitUnstage: (paths: string[]) =>
    bridge.request<{ ok: boolean }>("git/unstage", { paths }, 20_000),

  gitCommit: (message: string) =>
    bridge.request<{ ok: boolean; summary: string }>("git/commit", { message }, 40_000),

  // ---- 0.0.4: branches, diff editor, history, stash, operations ----------
  gitBranches: () => bridge.request<GitBranches>("git/branches", {}, 15_000),

  gitSwitch: (name: string, create = false) =>
    bridge.request<GitStatus>("git/switch", { name, create }, 60_000),

  gitBranchDelete: (name: string, force = false) =>
    bridge.request<{ ok: boolean }>("git/branchDelete", { name, force }, 20_000),

  gitFileDiff: (path: string, staged: boolean) =>
    bridge.request<GitFileDiff>("git/fileDiff", { path, staged }, 20_000),

  gitFileContent: (path: string, side: "head" | "index") =>
    bridge.request<GitFileContent>("git/fileContent", { path, side }, 20_000),

  gitApplySelection: (path: string, hash: string, staged: boolean, lineIds: number[]) =>
    bridge.request<GitStatus>(
      "git/applySelection",
      { path, hash, staged, lineIds },
      25_000,
    ),

  gitDiscard: (paths: string[], untracked: boolean) =>
    bridge.request<GitStatus>("git/discard", { paths, untracked }, 25_000),

  gitLog: (path: string | null, limit = 50) =>
    bridge.request<{ commits: GitCommitInfo[] }>(
      "git/log",
      path ? { path, limit } : { limit },
      25_000,
    ),

  gitShow: (hash: string) =>
    bridge.request<{ hash: string; patch: string }>("git/show", { hash }, 25_000),

  gitBlame: (path: string) =>
    bridge.request<{ lines: GitBlameLine[] }>("git/blame", { path }, 30_000),

  gitStashList: () =>
    bridge.request<{ stashes: GitStashEntry[] }>("git/stashList", {}, 15_000),

  gitStashPush: (message: string) =>
    bridge.request<GitStatus>("git/stashPush", { message }, 25_000),

  gitStashApply: (index: number, pop: boolean) =>
    bridge.request<GitStatus>("git/stashApply", { index, pop }, 25_000),

  gitStashDrop: (index: number) =>
    bridge.request<{ stashes: GitStashEntry[] }>("git/stashDrop", { index }, 20_000),

  gitMerge: (branch: string) =>
    bridge.request<GitOperationResult>("git/merge", { branch }, 120_000),

  gitRebase: (branch: string) =>
    bridge.request<GitOperationResult>("git/rebase", { branch }, 180_000),

  gitAbort: (operation: "merge" | "rebase" | "cherry-pick") =>
    bridge.request<GitStatus>("git/abort", { operation }, 30_000),

  gitContinue: (operation: "merge" | "rebase" | "cherry-pick") =>
    bridge.request<GitStatus>("git/continue", { operation }, 120_000),

  gitRemotes: () => bridge.request<{ remotes: GitRemote[] }>("git/remotes", {}, 15_000),

  gitRemoteAdd: (name: string, url: string) =>
    bridge.request<{ remotes: GitRemote[] }>("git/remoteAdd", { name, url }, 15_000),

  gitRemoteRemove: (name: string) =>
    bridge.request<{ remotes: GitRemote[] }>("git/remoteRemove", { name }, 15_000),

  gitRemoteRename: (from: string, to: string) =>
    bridge.request<{ remotes: GitRemote[] }>("git/remoteRename", { from, to }, 15_000),

  gitFetch: (remote: string, refspec?: string) =>
    bridge.request<GitNetworkStatus>(
      "git/fetch",
      refspec ? { remote, refspec } : { remote },
      200_000,
    ),

  gitPull: (remote: string, branch?: string) =>
    bridge.request<GitNetworkStatus>(
      "git/pull",
      branch ? { remote, branch } : { remote },
      240_000,
    ),

  gitPush: (remote: string, refspec: string | undefined, force: boolean) =>
    bridge.request<GitNetworkStatus>(
      "git/push",
      refspec ? { remote, refspec, force } : { remote, force },
      240_000,
    ),

  gitClone: (url: string, destination: string) =>
    bridge.request<{ destination: string; output: string }>(
      "git/clone",
      { url, destination },
      240_000,
    ),

  gitCredentialStatus: () =>
    bridge.request<GitCredentialStatus>("git/credentialStatus", {}, 10_000),

  // The token travels UI -> core once and lands in the keyring. It is never
  // echoed back: the reply carries only a boolean.
  gitCredentialStore: (protocol: string, host: string, username: string, token: string) =>
    bridge.request<{ stored: boolean }>(
      "git/credentialStore",
      { protocol, host, username, token },
      20_000,
    ),

  gitCredentialErase: (protocol: string, host: string) =>
    bridge.request<{ erased: boolean }>("git/credentialErase", { protocol, host }, 10_000),

  recentList: () =>
    bridge.request<{ recent: RecentProject[] }>("recent/list", {}, 8_000),

  removeRecent: (path: string) =>
    bridge.request<{ removed: boolean }>("recent/remove", { path }, 8_000),

  lspEnsure: (path: string, languageId: string) =>
    bridge.request<{ languageId: string; state: string; server: string; version: string }>(
      "lsp/ensure",
      { path, languageId },
      35_000,
    ),

  lspDidOpen: (path: string, languageId: string, text: string, version: number) =>
    bridge.request<{ ok: boolean }>(
      "lsp/didOpen",
      { path, languageId, text, version },
      35_000,
    ),

  lspDidChange: (
    path: string,
    version: number,
    payload: { changes: LspTextChange[] } | { fullText: string },
  ) =>
    bridge.request<{ version?: number; ignored?: boolean }>(
      "lsp/didChange",
      { path, version, ...payload },
      20_000,
    ),

  lspDidSave: (path: string) =>
    bridge.request<{ ok: boolean }>("lsp/didSave", { path }, 10_000),

  lspDidClose: (path: string) =>
    bridge.request<{ ok: boolean }>("lsp/didClose", { path }, 10_000),

  lspHover: (path: string, position: LspPosition) =>
    bridge.request<LspHover | null>("lsp/hover", {
      path,
      line: position.line,
      character: position.character,
    }, 20_000),

  lspCompletion: (
    path: string,
    position: LspPosition,
    triggerCharacter?: string,
  ) =>
    bridge.request<LspCompletionResponse>(
      "lsp/completion",
      {
        path,
        line: position.line,
        character: position.character,
        ...(triggerCharacter ? { triggerCharacter } : {}),
      },
      30_000,
    ),

  lspDefinition: (path: string, position: LspPosition) =>
    bridge.request<LspLocationsResult>("lsp/definition", {
      path,
      line: position.line,
      character: position.character,
    }, 25_000),

  lspReferences: (
    path: string,
    position: LspPosition,
    includeDeclaration = true,
  ) =>
    bridge.request<LspLocationsResult>("lsp/references", {
      path,
      line: position.line,
      character: position.character,
      includeDeclaration,
    }, 25_000),

  lspDocumentSymbols: (path: string) =>
    bridge.request<{ symbols: OutlineSymbol[] }>("lsp/documentSymbols", { path }, 20_000),

  // Workspace-wide symbol index (lexical, bounded, no compiler needed).
  workspaceSymbols: (query: string, limit = 200) =>
    bridge.request<{ symbols: OutlineSymbol[] }>(
      "workspace/symbols",
      { query, limit },
      25_000,
    ),

  // Rename is a two-step flow: the preview is computed from the real files and
  // carries each file's mtime, and the apply step refuses a file that changed
  // in between. Nothing is written outside the workspace.
  lspRenamePreview: (path: string, position: LspPosition, newName: string) =>
    bridge.request<{ files: RenameFileEdit[] }>(
      "lsp/renamePreview",
      { path, line: position.line, character: position.character, newName },
      30_000,
    ),

  lspRenameApply: (files: RenameFilePayload[]) =>
    bridge.request<{ written: string[] }>("lsp/renameApply", { files }, 60_000),

  lspSignatureHelp: (path: string, position: LspPosition) =>
    bridge.request<LspSignatureHelp | null>("lsp/signatureHelp", {
      path,
      line: position.line,
      character: position.character,
    }, 15_000),

  lspFormat: (path: string, tabSize: number, insertSpaces: boolean) =>
    bridge.request<Array<{ range: LspRange; newText: string }> | null>(
      "lsp/format",
      { path, tabSize, insertSpaces },
      25_000,
    ),

  lspRestart: (languageId = "") =>
    bridge.request<{ ok: boolean }>("lsp/restart", { languageId }, 15_000),

  lspStatus: () =>
    bridge.request<{
      servers: LspStatusPayload[];
      sandbox: { available: boolean; networkNamespace: boolean; reason: string };
    }>("lsp/status", {}, 10_000),

  shellOpenFolder: () =>
    bridge.request<{ path?: string; cancelled?: boolean }>("shell/openFolder", {}, 120_000),

  shellOpenFile: () =>
    bridge.request<{ path?: string; cancelled?: boolean }>("shell/openFile", {}, 120_000),

  shellSetTitle: (title: string) =>
    bridge.request<{ ok: boolean }>("shell/setTitle", { title }, 5_000),

  shellClose: () => bridge.request<{ ok: boolean }>("shell/close", {}, 5_000),

  shellRestartCore: () =>
    bridge.request<{ ok: boolean }>("shell/restartCore", {}, 15_000),

  shellListFonts: () => bridge.request<FontListResult>("shell/listFonts", {}, 10_000),
};

export type { LspDiagnostic, FsChangedPayload };
