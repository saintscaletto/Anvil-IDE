export interface LspPosition {
  line: number;
  character: number;
}

export interface LspRange {
  start: LspPosition;
  end: LspPosition;
}

export interface LspDiagnostic {
  range: LspRange;
  severity?: 1 | 2 | 3 | 4;
  code?: string | number;
  source?: string;
  message: string;
  relatedInformation?: unknown[];
  tags?: number[];
}

export interface LspMarkupContent {
  kind: "markdown" | "plaintext";
  value: string;
}

export interface LspHover {
  contents: string | LspMarkupContent | Array<string | { language: string; value: string }>;
  range?: LspRange;
}

export interface LspCompletionItem {
  label: string | { label: string; detail?: string; description?: string };
  kind?: number;
  detail?: string;
  documentation?: string | LspMarkupContent;
  sortText?: string;
  filterText?: string;
  insertText?: string;
  insertTextFormat?: 1 | 2;
  textEdit?: { range: LspRange; newText: string };
  additionalTextEdits?: Array<{ range: LspRange; newText: string }>;
  deprecated?: boolean;
  preselect?: boolean;
  labelDetails?: { detail?: string; description?: string };
}

export interface LspCompletionList {
  isIncomplete: boolean;
  items: LspCompletionItem[];
}

export type LspCompletionResponse = LspCompletionItem[] | LspCompletionList | null;

export interface LspLocation {
  path: string;
  range: LspRange;
  originSelectionRange?: LspRange;
}

export interface LspLocationsResult {
  locations: LspLocation[];
}

export interface LspSignatureHelp {
  signatures: Array<{
    label: string;
    documentation?: string | LspMarkupContent;
    parameters?: Array<{ label: string | [number, number]; documentation?: string | LspMarkupContent }>;
  }>;
  activeSignature?: number;
  activeParameter?: number;
}

export interface RecentProject {
  path: string;
  name: string;
  lastOpened: number;
}

export interface DirEntry {
  name: string;
  path: string;
  isDir: boolean;
  isSymlink: boolean;
  size: number;
  mtime: number;
}

export interface DirListing {
  path: string;
  entries: DirEntry[];
  truncated: boolean;
}

export interface FileReadResult {
  path: string;
  content: string;
  language: string;
  mtime: number;
  size: number;
}

export interface GitChange {
  path: string;
  originalPath: string;
  index: string;
  worktree: string;
}

export type GitOperation = "none" | "merge" | "rebase" | "cherry-pick" | "revert" | "bisect";

export interface GitStatus {
  repository: boolean;
  branch: string;
  detached: boolean;
  unborn: boolean;
  ahead: number;
  behind: number;
  operation: GitOperation;
  changes: GitChange[];
  reason: string;
}

export interface GitBranch {
  name: string;
  current: boolean;
  upstream: string;
  ahead: number;
  behind: number;
}

export interface GitBranches {
  repository: boolean;
  current: string;
  head: string;
  detached: boolean;
  unborn: boolean;
  branches: GitBranch[];
  reason: string;
}

export interface GitDiffLine {
  id: number;
  kind: " " | "+" | "-";
  text: string;
  oldLine: number;
  newLine: number;
}

export interface GitDiffHunk {
  oldStart: number;
  oldCount: number;
  newStart: number;
  newCount: number;
  header: string;
  lines: GitDiffLine[];
}

export interface GitFileDiff {
  path: string;
  hash: string;
  binary: boolean;
  untracked: boolean;
  staged: boolean;
  hunks: GitDiffHunk[];
}

export interface GitFileContent {
  path: string;
  side: "head" | "index";
  exists: boolean;
  text: string;
}

export interface GitCommitInfo {
  hash: string;
  shortHash: string;
  author: string;
  email: string;
  date: string;
  subject: string;
}

export interface GitBlameLine {
  line: number;
  hash: string;
  shortHash: string;
  author: string;
  date: string;
  summary: string;
}

export interface GitStashEntry {
  index: number;
  branch: string;
  message: string;
}

export interface GitRemote {
  name: string;
  url: string;
}

export interface GitOperationResult {
  ok: boolean;
  conflicts: string[];
  message: string;
  status: GitStatus;
}

export interface GitNetworkStatus {
  output: string;
  status: GitStatus;
}

export interface OutlineSymbol {
  name: string;
  kind: number;
  depth: number;
  line: number;
  character: number;
  endLine: number;
  path?: string;
  container?: string;
}

export interface RenameLinePreview {
  line: number;
  before: string;
  after: string;
}

export interface RenameTextEdit {
  startLine: number;
  startCharacter: number;
  endLine: number;
  endCharacter: number;
  newText: string;
}

export interface RenameFileEdit {
  path: string;
  expectedMtime: number;
  editCount: number;
  lines: RenameLinePreview[];
  edits: RenameTextEdit[];
}

export interface RenameFilePayload {
  path: string;
  expectedMtime: number;
  edits: RenameTextEdit[];
}

export interface GitCredentialStatus {
  mode: "helper" | "libsecret" | "prompt";
  /** The installed `anvil-git-credential` binary exists and is executable. */
  helperAvailable: boolean;
  helperPath?: string;
  /** A Secret Service answers on D-Bus (not merely "the library is installed"). */
  libsecretAvailable: boolean;
  libsecretLibrary: boolean;
}

export interface GitDiffResult {
  path: string;
  staged: boolean;
  diff: string;
}

export interface GitInfo {
  repository: boolean;
  branch?: string;
  detached?: boolean;
  worktree?: boolean;
  reason?: string;
}

export interface WorkspaceState {
  tabs: string[];
  active: string;
}

export interface WorkspaceOpenResult {
  root: string;
  name: string;
  state: WorkspaceState;
  recent: RecentProject[];
  settings: Settings;
  git: GitInfo;
  watch: boolean;
}

export interface SandboxInfo {
  available: boolean;
  networkNamespace: boolean;
  bwrap: string;
  reason: string;
}

export interface SecurityInfo {
  sandbox: SandboxInfo;
  policy: {
    workspaceScoped: boolean;
    shellExecution: boolean;
    seccomp: boolean;
    lspIsolation: string;
    networkForLsp: boolean;
  };
  logs: { security: string };
  workspace: { open: boolean; root: string };
}

export interface SystemInfo {
  product: string;
  version: string;
  apiVersion: number;
  core: string;
  platform: string;
  configDir: string;
  cacheDir: string;
  devMode: boolean;
  workspace: { open: boolean; root?: string; name?: string };
  settings: Settings;
  recent: RecentProject[];
  security: { sandbox: SandboxInfo };
  capabilities: {
    fsWatch: boolean;
    fileSearch: boolean;
    gitBranch: boolean;
    lspLanguages: string[];
  };
}

export type ThemePreference =
  | "auto"
  | "dark"
  | "light"
  | "high-contrast"
  | "monokai"
  | "dracula"
  | "nord";
export type LanguagePreference = "auto" | "en" | "ru";
export type EditorLineHeight = "compact" | "normal" | "relaxed";

export interface Settings {
  "editor.fontSize": number;
  "editor.tabSize": number;
  "editor.wordWrap": boolean;
  "editor.minimap": boolean;
  "editor.formatOnSave": boolean;
  "editor.fontFamily": string;
  "editor.fontLigatures": boolean;
  "editor.lineHeight": EditorLineHeight;
  "lsp.clangdPath": string;
  "lsp.clangdArgs": string[];
  "lsp.enableProjectConfig": boolean;
  "lsp.includePaths": string[];
  "lsp.queryDriver": string;
  "lsp.compileCommandsPath": string;
  "security.allowUnsandboxedLsp": boolean;
  "git.credentialMode": "helper" | "libsecret" | "prompt";
  "explorer.hideGit": boolean;
  "ui.theme": ThemePreference;
  "ui.fontFamily": string;
  "ui.fontSize": number;
  "ui.language": LanguagePreference;
}

export interface IncludeCandidate {
  root: string;
  include: string;
}

export interface UnresolvedIncludesPayload {
  languageId: string;
  path: string;
  candidates: IncludeCandidate[];
}

export interface FontFamilyInfo {
  family: string;
  monospace: boolean;
}

export interface FontListResult {
  families: FontFamilyInfo[];
  truncated: boolean;
}

export interface LspStatusPayload {
  languageId: string;
  state: "starting" | "running" | "stopped" | "error";
  message: string;
  server: string;
  version: string;
  binary: string;
  openDocuments: number;
}

export interface LspDiagnosticsPayload {
  languageId: string;
  path: string;
  version?: number;
  diagnostics: LspDiagnostic[];
}

export interface SearchResult {
  path: string;
  name: string;
}

export interface SearchFilesResult {
  results: SearchResult[];
  truncated: boolean;
}

export interface FsChange {
  path: string;
  kind: "created" | "deleted" | "modified" | "renamed" | string;
}

export interface FsChangedPayload {
  changes: FsChange[];
}
