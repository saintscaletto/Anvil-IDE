# Anvil IDE — Project Handbook

> **Single source of truth for any new working session.**
> Read this file first. It is written so a fresh chat can start useful work in
> minutes without re-reading the full master prompt or the entire codebase.

| Field | Value |
|---|---|
| File version | 2.7 |
| Applies to | Anvil IDE **0.0.4** (released 2026-12-08); **0.0.4.1** in preparation |
| Last updated | 2026-12-08 |
| Owner | Project author |
| Repository | `github.com/saintscaletto/Anvil-IDE` |
| Working branch | `devel/0.0.4.1` (0.0.4.1 in preparation; `main` holds 0.0.4) |
| Current artifact | `dist/<target>/anvil_0.0.4-6_<target>_amd64.deb` for the six targets, plus the `tar.gz` fallback |
| Target platform | Ubuntu 20.04–26.04 LTS, Astra Linux 1.7 and 2.12, x86_64 |
| License | Apache-2.0 (bundled Monaco/React/Zustand are MIT) |

---

## 60-second orientation

- **Product:** C++-first IDE; Monaco UI in a system WebView, native C++ core.
- **Stack:** C++20 core (`anvil-core`), C++ GTK3/WebKitGTK shell (`anvil`),
  React 18 + TypeScript + Zustand + Monaco UI, JSON-RPC 2.0 over stdio.
- **Security:** workspace jail, argv-only spawn, sandboxed clangd
  (bubblewrap + seccomp), no telemetry, no remote content. §2 is binding.
- **Released:** 0.0.1 — open/edit C++, clangd intelligence, diagnostics, `.deb`.
- **Released:** 0.0.2 — Russian/English UI, six themes, font picker,
  automatic include resolution, Git panel, VS Code benchmarks.
- **Released:** 0.0.3 — one `.deb` per Ubuntu LTS release (20.04, 22.04, 24.04,
  26.04), each built inside its own userland; `tar.gz` fallback; CI matrix.
- **Released:** 0.0.4 — a complete Git client (local and network), credentials
  through the keyring, and code navigation (IMP-011, IMP-014, IMP-012).
- **Next:** 0.0.4.1 — a short stabilization release between 0.0.4 and 0.0.5:
  clangd include resolution, nested Git repositories, editor change markers,
  Git diff-on-click, terminal detachment, resizable panels, a VS Code-style
  Git panel, fullscreen mode, a clearer outline, a shortcut reference, and
  user-confirmed bug reports (BUG-023…026, IMP-017…022; §7.10).
- **Then:** 0.0.5 — speed and more languages; 0.0.6 — Codewhale agent and an
  interface refresh (§7.10).
- **Roadmap:** §7 — global plan with per-item status for Phase 1–4, release
  map, cross-cutting workstreams, and the definition of 1.0.
- **Your two backlog fields:** §8 Bugs and §9 Improvements. Add entries with
  the templates; never delete old ones.
- **Build/test:** `./scripts/build-distro-matrix.sh` (all packages),
  `./scripts/build.sh release`, `./scripts/test.sh`,
  `./scripts/build-deb.sh` (one release), `./scripts/smoke-deb.sh`,
  `./scripts/check-glibc-symbols.sh`; UI gates: `npm run typecheck`,
  `npm run build`, `npm run check:contrast`, `npm run check:i18n`,
  `npm run check:compat`; version gate: `./scripts/check-version.sh`.
- **Install:** `sudo apt install ./dist/<codename>/anvil_0.0.3-1_amd64.deb`.
- **For a new chat:** use the prompt in §0.1 verbatim.

---

## 0. Как пользоваться этим файлом (для владельца)

- **§8 Bugs** — сюда записывай найденные баги. Одна запись = один блок по
  шаблону. Не удаляй старые записи: меняй `Status` на `FIXED (0.0.x)`.
- **§9 Improvements** — сюда записывай улучшения, которые обязательно нужны
  в следующем релизе. Они не теряются среди фаз: у каждой записи есть ID,
  целевой релиз и критерии приёмки.
- **§7 Roadmap** — глобальная картина по фазам. Улучшения из §9 продублированы
  в плане релиза 0.0.2, чтобы было видно порядок работ.
- Файл можно править вручную и коммитить в git: он не содержит абсолютных
  локальных путей, секретов и машинно-зависимых значений. Именно поэтому его
  можно использовать с другого компьютера.
- Новому чату достаточно дать одну строку: «Read `PROJECT.md` and continue
  from the backlog for release 0.0.2.»

Инструкция для ИИ-сессии — в §10.1. Копируемый стартовый промпт — в §0.1.

### 0.1. Стартовый промпт для нового чата (копировать целиком)

```
You are working on Anvil IDE. Read PROJECT.md at the repository root first.
It is the single source of truth for the product concept, architecture,
security invariants, build/test commands, current state, roadmap, bugs and
improvements.

Do not read prompts/masterprompt_0.0.1.md unless the owner explicitly asks;
PROJECT.md summarizes everything a new session needs. Open only the source
files relevant to the chosen backlog items.

Before coding:
1. Say which backlog IDs (BUG-xxx / IMP-xxx) you will work on and for which
   release.
2. Confirm the change does not violate the invariants in PROJECT.md §2.
3. Produce a short plan with the files you expect to touch.

After coding:
1. Run the verification commands from PROJECT.md §5.
2. Update PROJECT.md statuses and the changelog (§11).
3. Report changed files, evidence, and anything not verified.

Do not push to git, do not rewrite history, and do not start work outside the
selected backlog items without asking.
```

---

## 1. Product concept

**Anvil IDE** is a C++-first desktop IDE: the analytical depth of a heavyweight
IDE with the startup and footprint of a lightweight editor.

- **Slogan:** *Forge C++ at full speed.*
- **Primary audience:** C/C++ and systems developers on real codebases
  (embedded, infrastructure, HFT, scientific computing, robotics).
- **Differentiator:** first-class C++ intelligence (clangd), a native C++ core,
  and a small shell around the system WebView — no Electron, no bundled
  Chromium.
- **Product shape:** a Monaco/React editor UI inside a native WebKitGTK window;
  all filesystem, workspace, language-server, and security logic lives in a
  separate C++ core process.
- **Language scope:** C and C++ are first-class. Rust and Python are planned
  through LSP (Phase 2). The UI shipped in English in 0.0.1; 0.0.2 adds
  English/Russian switching (IMP-001, delivered on `devel/0.0.2`).

### 1.1. What Anvil is not

- Not a web IDE, not a cloud IDE.
- Not an Electron app; Chromium is never bundled.
- Not a generic editor with C++ bolted on: C++ intelligence is the core.
- Not a CLion clone in 0.0.2: build/debug/terminal are later phases.

---

## 2. Invariants (must not be broken)

These override convenience, deadlines, and feature requests. If a request
conflicts with an invariant, stop and name the conflict.

### 2.1. Security invariants

1. **No shell interpolation.** Never use `system()`, `popen()`, or string-built
   `sh -c`. All processes are started with an argv array via the native spawn
   helper. A shell interpreter may only be executed as an explicit,
   user-confirmed, audited action with fixed argv.
2. **Workspace path jail.** Every IPC path is a workspace-relative POSIX path,
   validated for `..`, absolute paths, backslashes, control characters, length,
   and UTF-8. The core canonicalises and checks containment; symlink escapes are
   rejected. Rename/delete/stat operate on links without following them.
3. **Workspace selection is mediated by the shell.** Only a command-line path,
   a native GTK dialog result, or a path from the user's `recent.json` may
   become a workspace root. A UI-initiated `workspace/open` for an arbitrary
   path is rejected.
4. **Language servers are sandboxed.** clangd runs under bubblewrap with
   seccomp, a read-only workspace, a private cache, no network, and a minimal
   environment. Release builds **fail closed** if the sandbox is unavailable.
   There is no silent unsandboxed fallback. The development override requires
   `ANVIL_DEV_MODE=ON`, `ANVIL_DEV_UNSAFE_LSP=1`, and the
   `security.allowUnsandboxedLsp` setting, and is written to the audit log.
5. **No remote content, no telemetry.** The UI is loaded from packaged local
   assets with a strict CSP (`default-src 'none'`, `connect-src 'none'`, no
   frames/objects). Navigation, popups, downloads, and permission requests are
   denied. The UI itself never talks to the network. The only documented
   outbound path is Git, and only as an explicit, foreground, user-confirmed
   action (IMP-011/IMP-014); there is no background fetch, polling, or telemetry.
6. **Secrets never in JSON or logs.** Git credentials use libsecret via D-Bus
   (IMP-014) or a credential helper Git invokes itself; Anvil must never receive
   an API key from the UI, and any token typed into Anvil goes straight to
   libsecret. Nothing secret is written to settings, state, logs, the audit log,
   or crash output; logs and language-server output pass through redaction.
7. **Bounded input.** Requests, files, directory listings, watcher batches,
   diagnostics, search results, and queues are size-limited.
8. **Atomic, conflict-aware saves.** Writes use a temp file + fsync + rename and
   an optimistic mtime check. A stale writer gets a conflict, not a silent
   overwrite.
9. **New processes need a profile.** Any new external process must be started
   with argv, `no_new_privs`, a defined sandbox profile, a minimal explicit
   environment (never the full inherited one), and an audit record.
10. **Project content is untrusted.** `CMakeLists.txt`, `.clangd`,
    `compile_commands.json`, source files, and file names are input, not code to
    execute. Build/configure/setup scripts run only on an explicit, confirmed,
    named action.

### 2.2. Architecture invariants

1. **C++20 core owns business logic.** The shell must stay thin; do not move
   workspace/LSP/security policy into TypeScript or the shell.
2. **Monaco is the editor.** One editor instance, models swapped per tab.
3. **System WebView only.** No Electron, no bundled Chromium, no QtWebEngine.
4. **No UI redesign without an explicit request.** Follow the design tokens and
   layout in `docs/ARCHITECTURE.md` and the existing CSS.
5. **No fake features.** Unimplemented panels show an honest roadmap state; do
   not fabricate content.
6. **Release builds are hardened and reproducible.** LTO, gc-sections, PIE,
   RELRO, stack protector, stripped binaries, no RPATH/RUNPATH, SBOM included.

---

## 3. Architecture

### 3.1. Process model

```
┌──────────────────────────────────────────────────────────────┐
│ WebKitGTK web process                                        │
│ React 18 + TypeScript + Zustand + Monaco                     │
│ CSP: local assets only, no network, no frames                │
└───────────────▲──────────────────────────────────────────────┘
                │ window.webkit.messageHandlers.anvil
                │ {type:request|notification, id, method, params,
                │  apiVersion:1}
┌───────────────┴──────────────────────────────────────────────┐
│ C++ shell: anvil (GTK3 + WebKitGTK 4.1)                      │
│ window, native dialogs, core supervisor, workspace allowlist │
│ forwards non-shell methods as JSON-RPC 2.0 over pipes        │
└───────────────▲──────────────────────────────────────────────┘
                │ newline-delimited JSON-RPC (stdin/stdout)
┌───────────────┴──────────────────────────────────────────────┐
│ C++ core: anvil-core (no GUI dependency)                     │
│ workspace jail · fs · watcher · settings · recent · state    │
│ LSP manager · sandbox/seccomp policy · security audit log    │
└───────────────▲──────────────────────────────────────────────┘
                │ bubblewrap + seccomp, read-only workspace
┌───────────────┴──────────────────────────────────────────────┐
│ clangd (external, installed via apt, not bundled)            │
└──────────────────────────────────────────────────────────────┘
```

### 3.2. Component responsibilities

| Component | Path | Responsibility |
|---|---|---|
| Core | `core/` | Workspace jail, fs, watcher, settings, recent/state, LSP lifecycle, sandbox, audit |
| Shell | `shell/` | Window, WebKit view, JS bridge, native dialogs, core supervision, workspace allowlist, smoke/E2E/screenshot |
| UI | `apps/desktop/` | React/Monaco editor, explorer, tabs, panels, palette, settings dialogs, i18n, themes/fonts |
| Packaging | `packaging/`, `scripts/` | Debian metadata, build/stage/verify, SBOM, signed APT repo |
| Docs | `docs/` | Architecture, threat model, build guide, benchmarks, ADR, release checklist |

### 3.3. IPC contract (summary)

UI → shell → core. All requests carry `apiVersion: 1`. Every core method has a
typed validator in `core/src/ipc/validate.cpp`.

| Domain | Methods |
|---|---|
| System | `system/info`, `system/ping`, `system/shutdown` |
| Workspace | `workspace/open`, `workspace/close`, `workspace/saveState` |
| Filesystem | `fs/read`, `fs/write`, `fs/list`, `fs/stat`, `fs/create`, `fs/rename`, `fs/delete`, `fs/searchFiles` |
| Settings | `settings/get`, `settings/set` |
| Recent | `recent/list`, `recent/remove` |
| LSP docs | `lsp/ensure`, `lsp/didOpen`, `lsp/didChange`, `lsp/didSave`, `lsp/didClose` |
| LSP requests | `lsp/hover`, `lsp/completion`, `lsp/definition`, `lsp/references`, `lsp/documentSymbols`, `lsp/signatureHelp`, `lsp/rename`, `lsp/format` |
| LSP control | `lsp/restart`, `lsp/status` |
| Security | `security/status` |
| Git status | `git/branch`, `git/status`, `git/branches`, `git/operation`-level state in `git/status` |
| Git diff | `git/diff` (unified), `git/fileDiff` (structured, per line id), `git/fileContent` (head or index side) |
| Git index | `git/stage`, `git/unstage`, `git/applySelection` (hunk/line), `git/commit`, `git/discard` |
| Git history | `git/log`, `git/show`, `git/blame` |
| Git branches | `git/switch`, `git/branchDelete` |
| Git stash | `git/stashList`, `git/stashPush`, `git/stashApply`, `git/stashDrop` |
| Git operations | `git/merge`, `git/rebase`, `git/abort`, `git/continue` |
| Git remotes | `git/remotes`, `git/remoteAdd`, `git/remoteRemove`, `git/remoteRename` |
| Git network | `git/fetch`, `git/pull`, `git/push`, `git/clone` |
| Git credentials | `git/credentialStatus`, `git/credentialStore`, `git/credentialErase` |
| Navigation | `lsp/documentSymbols`, `lsp/renamePreview`, `lsp/renameApply`, `workspace/symbols` |
| Cancel | `request/cancel` (notification) |

Core → UI events: `git:changed` (a branch switch, stage, merge, fetch or push
that the UI must reflect), `lsp:status`, `lsp:diagnostics`, `lsp:unresolvedIncludes`,
`lsp:log`, `lsp:message`,
`lsp:progress`, `fs:changed`, `fs:rescan`, `fs:watchUnavailable`.

Shell-only methods: `shell/info`, `shell/openFolder`, `shell/openFile`,
`shell/setTitle`, `shell/close`, `shell/restartCore`.

Error codes are defined in `core/include/anvil/error.hpp` (`-32001`…
`-32015` plus JSON-RPC standard codes).

### 3.4. Key data flows

- **Open file:** shell approves workspace → `workspace/open` → `fs/read`
  (canonical path, UTF-8/size checks) → Monaco model → `lsp/didOpen`.
- **Intelligence:** Monaco provider → `lsp/hover|completion|definition|
  references|signatureHelp` → core maps relative path to `file://` URI →
  clangd request with timeout/cancellation → normalised result.
- **Diagnostics:** clangd `publishDiagnostics` → core filters to workspace
  paths → `lsp:diagnostics` → Monaco markers + Problems panel.
- **Save:** `fs/write` with `expectedMtime` → atomic write → conflict on stale
  mtime → UI offers Reload/Overwrite → `lsp/didSave`.
- **External change:** inotify → `fs:changed` → explorer refresh + editor
  reload/banner.

### 3.5. Persistence

| Path | Content |
|---|---|
| `~/.config/anvil/settings.json` | Flat settings, mode 0600 |
| `~/.config/anvil/recent.json` | Recent projects, mode 0600 |
| `~/.config/anvil/workspace/<hash>.json` | Open tabs and active tab |
| `~/.config/anvil/logs/anvil-core.log` | Rotating application log |
| `~/.config/anvil/logs/security.log` | JSONL audit log (0600, 10 MiB × 5) |
| `~/.cache/anvil/lsp/<workspace-hash>/cpp` | Private clangd HOME/cache |
| `~/.cache/anvil/...` | Future persistent indexes |

The project directory remains the source of truth. Anvil stores no project
metadata in 0.0.1 except files the user creates.

### 3.6. Design system (for UI work)

| Token | Dark (default) | Purpose |
|---|---|---|
| `--bg-primary` | `#1e1f22` | Editor canvas |
| `--bg-secondary` | `#2b2d30` | Sidebar, panels, modals |
| `--bg-tertiary` | `#1a1b1e` | Title bar, tab bar, inputs |
| `--bg-hover` | `#35373a` | Hover |
| `--bg-active` | `#2e436e` | Selection, active states |
| `--border` | `#393b40` | Dividers |
| `--text-primary` | `#dfe1e5` | Primary text |
| `--text-muted` | `#94979c` | Secondary text |
| `--accent` | `#4a88c7` | Brand accent, borders, focus rings |
| `--accent-text` | `#7fb4e8` | Accent-colored text (AA on dark) |
| `--accent-button` | `#2f6fa8` | Solid primary button (white text) |
| `--error` | `#f75464` | Error borders and indicators |
| `--error-text` | `#ff6c7a` | Error text (AA on panels) |
| `--error-button` | `#b3261e` | Solid danger button (white text) |
| `--warning` | `#e5b567` | Warnings |
| `--success` | `#73c991` | Success, additions |
| `--status-bg` / `--status-text` | dark blue / near-white | Status bar |

- **Themes:** `ui.theme` selects `anvil-dark`, `anvil-light`, or
  `anvil-high-contrast`; `auto` follows `prefers-color-scheme`. Tokens are
  scoped under `:root[data-theme="…"]` in `styles.css`; `theme/apply.ts` sets
  the attribute and color scheme. Monaco registers one theme per app theme.
  No component may hardcode a color outside the preview swatches.
- **Fonts:** UI and editor families are validated data stored in settings and
  applied through `--font-ui`, `--font-code`, and `--ui-font-size` by
  `theme/fonts.ts`. The default stacks are system sans and the code stack
  below. Font size scales all chrome; the status bar caps its own chrome text
  so it remains usable at 18 px.
- UI font stack: system sans (`-apple-system, "Segoe UI", Roboto,
  "Noto Sans", sans-serif`). Code: `"JetBrains Mono", "Fira Code", Consolas,
  "Liberation Mono", monospace`.
- Sizes: activity bar 48 px, sidebar 260 px, right panel 320 px, title bar
  36 px, tab bar 34 px, breadcrumbs 22 px, status bar 24 px. 8 px baseline.
- Radius: 3 px inputs/buttons, 6 px modals/panels, 12 px chips.
- Monaco themes: `anvil-dark`, `anvil-light`, `anvil-high-contrast` in
  `apps/desktop/src/editor/theme.ts`; token colors follow the tables there. Do
  not hardcode colors in components — use tokens.
- Accessibility: visible `:focus-visible`, ARIA labels on icon-only buttons,
  focus trap in modals, keyboard path for every primary action. All three
  themes pass WCAG AA (4.5:1) for UI text pairs (`npm run check:contrast`).

### 3.7. Settings schema (current)

| Key | Type | Range / default | Notes |
|---|---|---|---|
| `editor.fontSize` | int | 8–32, default 14 | Monaco |
| `editor.tabSize` | int | 1–8, default 4 | Indentation |
| `editor.wordWrap` | bool | false | Monaco |
| `editor.minimap` | bool | true | Monaco |
| `editor.formatOnSave` | bool | false | Reserved; no silent formatting |
| `lsp.clangdPath` | string | `clangd` | Name or absolute path |
| `lsp.clangdArgs` | string[] | `[]` | ≤ 32 entries, ≤ 256 chars each |
| `lsp.enableProjectConfig` | bool | false | Reads untrusted `.clangd` |
| `lsp.includePaths` | string[] | `[]` | ≤ 16 absolute dependency roots; explicit consent |
| `lsp.queryDriver` | string | `""` | Optional compiler path for system include discovery |
| `lsp.compileCommandsPath` | string | `""` | Absolute `compile_commands.json` file or folder outside the workspace |
| `security.allowUnsandboxedLsp` | bool | false | Dev builds only |
| `explorer.hideGit` | bool | true | Hide `.git` in tree |
| `editor.fontFamily` | string | `""` (default mono stack) | Validated family name |
| `editor.fontLigatures` | bool | true | Monaco |
| `editor.lineHeight` | string | `normal` | `compact`, `normal`, `relaxed` |
| `ui.theme` | string | `dark` | `auto`, `dark`, `light`, `high-contrast` |
| `ui.fontFamily` | string | `""` (system sans) | Validated family name |
| `ui.fontSize` | int | 11–18, default 12 | Scales UI chrome via `--ui-font-size` |
| `ui.language` | string | `auto` | `auto`, `en`, `ru` |
| `git.credentialMode` | string | `helper` | `helper`, `libsecret`, `prompt`; see IMP-014 |

New settings must be added in three places: defaults and validation in
`core/src/settings.cpp`, IPC validation in `core/src/ipc/validate.cpp`, and the
typed interface plus UI in `apps/desktop/src/stores/settings.ts`.

The shell reads only the persisted `ui.theme` id for first-paint boot and the
normalized system locale for `auto`; core remains the owner and validator of
both values. `shell/listFonts` enumerates fontconfig families read-only for the
font picker.

The product version is single-sourced in `core/include/anvil/version.hpp`:
CMake derives the project version from it, the shell uses the CMake macro, and
the Debian changelog, AppStream metadata, UI manifest and SBOM are checked by
`scripts/check-version.sh` (run from `scripts/test.sh`).

---

## 4. Repository map

```
CMakeLists.txt              top-level build, hardening, tests toggle
core/
  include/anvil/            public headers (settings, error, version, …)
  src/ipc/                  JSON-RPC framing, validation, server dispatch
  src/lsp/                  transport, client, manager, URI mapping
  src/security/             sandbox (bwrap), seccomp, (future secrets)
  src/workspace/            workspace jail, inotify watcher
  src/util/                 fs, process, strings, logging, thread pool
  src/settings.cpp          settings schema and persistence
  src/recent.cpp            recent projects + workspace state
  src/git_branch.cpp        read-only .git/HEAD inspection
  src/main.cpp              CLI: --stdio, --self-test, --dev
  tests/                    71 GoogleTest cases + fake LSP server
shell/src/main.cpp          GTK3/WebKitGTK shell, bridge, dialogs, E2E
apps/desktop/
  src/layout/               TitleBar, ActivityBar, Sidebar, EditorArea,
                            RightPanel, StatusBar, palette, modals, toasts
  src/features/             Explorer, Search, SCM, AI, MonacoEditor
  src/editor/               models, theme, providers, markers, text sync
  src/stores/               Zustand: core, workspace, editor, lsp, settings, ui
  src/ipc/                  typed bridge, API wrappers, types
  src/commands.ts           command registry (message-keyed titles)
  src/actions.ts            user-facing workflows
  src/i18n/                 typed en/ru dictionaries, t(), pluralization
  src/theme/                theme resolution and font application
  scripts/                  contrast, i18n, and version-consistency gates
  src/styles.css            theme-scoped design tokens and layout
assets/                     icon PNG/SVG
packaging/debian/           control, changelog, copyright, desktop, metainfo,
                            maintainer scripts, bwrap AppArmor profile
scripts/                    build, test, package, verify, E2E, SBOM, sysroot,
                            version-consistency gate
tests/fixtures/sample_cpp/  C++ fixture used by E2E (run prepare-fixtures.sh)
tests/e2e/                  shell allowlist test page
docs/                       ARCHITECTURE, BUILD, benchmarks, threat-model,
                            RELEASE-CHECKLIST, adr/
prompts/masterprompt_0.0.1.md  original product specification (historical)
dist/                       built .deb, SBOM, signed APT repo (generated)
```

---

## 5. Build, run, test, package

All commands are run from the repository root.

### 5.1. Dependencies (per release)

```bash
# Ubuntu 22.04 / 24.04 / 26.04
sudo apt install -y build-essential cmake ninja-build pkg-config \
  nlohmann-json3-dev libspdlog-dev libgtest-dev \
  libwebkit2gtk-4.1-dev libgtk-3-dev nodejs npm dpkg-dev
# Ubuntu 20.04 needs a C++20 compiler and WebKitGTK 4.0:
sudo apt install -y g++-10 gcc-10 libwebkit2gtk-4.0-dev libjavascriptcoregtk-4.0-dev
# runtime for real C++ intelligence:
sudo apt install -y bubblewrap clangd-18
```

The floor is what 20.04 ships: CMake 3.16, nlohmann_json 3.7, spdlog 1.5,
GTest 1.10, WebKitGTK 4.0, GCC 10 (extra package).

If you cannot use `sudo` (restricted container), extract packages locally:

```bash
./scripts/setup-sysroot.sh
source .sysroot/env.sh
```

### 5.2. Build

```bash
./scripts/build-distro-matrix.sh            # every release's package
./scripts/build-distro-matrix.sh ubuntu_20_04   # one target (aliases: focal, 20.04)
./scripts/build.sh release                  # this release only + production UI
./scripts/build.sh dev                      # debug binaries, tests enabled
```

The release set is produced by the matrix, never by the host alone: each
package is configured, compiled and packaged inside its target release, so the
developer's Ubuntu version does not decide dependency names or the glibc floor.

Outputs: `build/<mode>/core/anvil-core`, `build/<mode>/shell/anvil`,
`apps/desktop/dist/`.

### 5.3. Run from the build tree

```bash
./scripts/run-dev.sh /path/to/project
```

For a container without user namespaces, the development LSP override is
documented in `docs/BUILD.md` §4. It is compiled out of release builds.

### 5.4. Tests and checks

```bash
./scripts/test.sh              # version check + 79 core/security/integration tests
./scripts/prepare-fixtures.sh  # generate the fixture's compile_commands.json
./scripts/test-e2e.sh          # shell workspace-allowlist + bridge smoke
cd apps/desktop && npm run typecheck && npm run build
cd apps/desktop && npm run check:contrast   # WCAG AA gate for every theme
cd apps/desktop && npm run check:i18n       # fails on literal untranslated UI text
cd apps/desktop && npm run check:compat     # fails on syntax WebKitGTK 4.0 rejects
```

The fixture build directory is git-ignored, so a fresh clone must run
`prepare-fixtures.sh` before any clangd E2E/screenshot that relies on project
include paths. The script only configures CMake; it does not compile or execute
project scripts.

Package verification:

```bash
./scripts/build-deb.sh                             # package for this target
./scripts/verify-deb.sh dist/ubuntu_20_04/anvil_0.0.3-1_ubuntu_20_04_amd64.deb
./scripts/smoke-deb.sh dist/ubuntu_20_04/anvil_0.0.3-1_ubuntu_20_04_amd64.deb \
    --suite ubuntu_20_04
./scripts/build-tarball.sh                         # non-Debian fallback
```

`build-deb.sh` runs tests, release build, staging, SBOM, dependency
calculation, `dpkg-deb`, the glibc symbol check, signed APT repo generation,
and the verifier. It refuses to build for a release other than the one it runs
in, and it refuses to guess dependencies if `dpkg-shlibdeps` returns nothing.

### 5.5. Current measured results (reference VM)

| Metric | Value | Target | Status |
|---|---|---|---|
| Startup to interactive welcome | ~0.85 s | < 0.5 s | Missed |
| Idle PSS (no workspace) | ~255 MiB | < 300 MiB | Met (PSS) |
| Full stack with clangd | > 800 MiB RSS | < 300 MiB | Missed |
| `.deb` size | 1.4 MiB (0.0.2) | < 15 MiB | Met |
| Core/security tests | 79/79 | all | Met |
| Startup vs VS Code 1.142 | 869 ms vs 400 ms | — | Slower (L-01) |
| Idle PSS vs VS Code 1.142 | 280 vs 1014 MiB | — | 3.6× lighter |
| Installed size vs VS Code 1.142 | 40 vs 972 MiB | — | 24× smaller |

Details and methodology: `docs/benchmarks.md`. Do not quote these numbers
without re-measuring on the target machine.

0.0.2 was measured against VS Code 1.142 on the same Xvfb display with
extensions disabled; methodology, caveats, and reproduction steps are in
`docs/benchmarks-vscode.md`. Anvil wins memory and disk by a wide margin and
loses startup to first window; the two startup milestones are not identical
and the document says so.

---

## 6. Current state — 0.0.1

### 6.1. Working features

- Open a folder, lazy file tree, create/rename/delete, inotify refresh.
- Tabs, dirty state, atomic saves, external-change detection, view-state
  restore, workspace state persistence.
- Monaco with Anvil dark theme, C++ highlighting, minimap, bracket
  colorization, per-file models.
- clangd lifecycle in a sandbox: hover, completion, definition, references,
  signature help, formatting request, diagnostics.
- Problems panel with click-to-navigate; output panel; command palette;
  quick open; settings; security status; about.
- Status bar: branch, problem counts, cursor, indentation, EOL, encoding,
  language, clangd state, sandbox state.
- Appearance: six themes (Anvil Dark, Light, High Contrast, Monokai,
  Dracula, Nord) plus `auto`; UI and editor font family/size, ligatures, and
  line height, with a font picker that renders every family in its own
  typeface. All text pairs pass WCAG AA.
- Git integration: branch and ahead/behind status, staged and changed file
  lists, per-file and bulk stage/unstage, commit with a message, and a unified
  diff viewer. Hooks, fsmonitor, external diff, textconv, signing, and
  repository filters cannot execute.
- Automatic dependency resolution: every `compile_commands.json` in the project
  and common build layouts is merged; include roots are mounted read-only in the
  clangd sandbox without manual `includePath` configuration (`/usr/local`,
  `/opt`, and safe `$HOME` dependency folders). Roots outside those prefixes get
  a one-click banner that persists `lsp.includePaths`. Sensitive directories
  (`~/.ssh`, `~/.gnupg`, keyrings, credential stores) are never exposed.
- Localization: English and Russian UI dictionaries with live switching
  (`Automatic`, English, Русский), typed message keys, pluralization, localized
  dates, and `<html lang>`. Technical diagnostics/logs stay in their original
  language; native GTK dialogs follow the system locale.
- Smoke/E2E/screenshot modes; shell workspace allowlist E2E. 0.0.2 evidence
  screenshots live in `docs/screenshots/0.0.2/`.
- `.deb` with desktop entry, AppStream metadata, icons, SBOM, threat model,
  bwrap AppArmor profile, signed local APT repository.

### 6.2. Explicit non-features (not bugs)

Terminal, debugger/DAP, build/run/CMake configure, the remaining Git UI
(branch switching, merge/rebase, remotes — 0.0.4), AI provider (0.0.6),
plugins, auto-update, Rust/Python servers (0.0.5), Tree-sitter index. Their
panels show a phase notice; the Start button in run configuration is disabled.

### 6.3. Known limitations carried from 0.0.1

| ID | Limitation | Impact | Plan |
|---|---|---|---|
| L-01 | Startup ~0.85 s, above 500 ms goal | Perceived slowness | Lazy Monaco bundle / custom URI scheme; target 0.0.5 |
| L-02 | Full stack with clangd exceeds 300 MiB | Memory pressure | Tune clangd background index, lazy UI; target 0.0.5 |
| L-03 | Single classic UI bundle (`file://` constraint) | No code splitting | Custom URI scheme in 0.0.5 |
| L-04 | `lintian` unavailable in reference environment | Package lint unverified | Run on a clean Ubuntu box before public release |
| L-05 | Clean-VM `apt install` not executed in container | Install path unverified end-to-end | Owner to verify on a real Ubuntu 24.04 machine |
| L-06 | Demo APT signing key | Not for public distribution | Generate an offline release key before publishing |
| L-07 | Container blocks user namespaces | Release LSP fails closed there | AppArmor profile shipped; verify on a real desktop |
| L-08 | Native GTK dialog labels follow the system locale, not `ui.language` | File/folder dialogs stay in the system language | Documented; no fix planned for 0.0.2 |

Owner-reported bugs belong in §8, not here. If the owner promotes a limitation
to a required fix, convert it to a `BUG-xxx` entry.

---

## 7. Roadmap (global)

This is the maintained global plan. Every item from `prompts/masterprompt_0.0.1.md`
§9 is tracked here with a status and, where relevant, evidence or a note. If this
section and the master prompt disagree about **status or ordering**, this file
wins: it is updated per release, the master prompt is historical.

Phases are themes of work, not version numbers. Releases are cut from phases.

**Status markers**

| Marker | Meaning |
|---|---|
| `[x]` | Done and verified in a shipped build |
| `[~]` | Partially done — the note says what exists and what is missing |
| `[ ]` | Planned, not started |
| `[-]` | Replaced or dropped — the note says why |

### 7.1. Release map

The version numbers after 0.0.2 are **tentative**. The owner sets release
numbers and scope; this table only records the intended order so a new session
knows what comes next.

| Release | Theme | Contents | Status |
|---|---|---|---|
| **0.0.1** | Phase 1 MVP | C++ editing, clangd intelligence, sandbox, `.deb` | Shipped 2026-11-13 |
| **0.0.2** | Personalization + dependency intelligence + Git | IMP-001, IMP-002, IMP-004, IMP-006, IMP-007, IMP-008, IMP-009, IMP-010 (§7.6) | Shipped 2026-12-04 |
| **0.0.3** | Distribution support | IMP-016: install and run on Ubuntu 20.04, 22.04, 24.04, 26.04 and Astra Linux 1.7, 2.12 | Shipped 2026-12-07 |
| **0.0.4** | A complete Git client + navigation | IMP-011 (local + network Git), IMP-014 (credentials), IMP-012 (navigation) | Shipped 2026-12-08 |
| **0.0.4.1** | Stability and daily-use fixes before 0.0.5 | BUG-023…026, IMP-017…022 (§7.10) | In preparation |
| **0.0.5** | Speed and languages | Performance L-01…L-03, Rust/Python through the LSP manager | Planned |
| **0.0.6** | Agent + interface refresh | IMP-003 Codewhale with IMP-013 access modes, IMP-015 UI overhaul | Planned |
| 0.0.7 (tentative) | Build / run / debug | Phase 3 | Planned |
| 1.0.0 (tentative) | Public release | §7.9 criteria | Planned |

### 7.2. Phase 1 — MVP (shipped in 0.0.1)

Goal: open a real C++ project, edit it, see diagnostics, navigate to
definitions.

- [x] Single-file HTML prototype as the design reference (preserved in
      masterprompt §14; not shipped).
- [~] Port the prototype to React + TypeScript + Zustand + Monaco.
      **Tauri host replaced by a native C++ WebKitGTK shell** — see ADR-0001
      and §7.8. The React/Monaco port itself is complete.
- [x] C++ sidecar with a JSON-RPC loop and base `fs/*` methods
      (`core/src/ipc/server.cpp`, `validate.cpp`).
- [x] clangd started in a bubblewrap + seccomp sandbox
      (`core/src/security/sandbox.cpp`, `seccomp.cpp`). Production sandbox
      argv and deny rules are unit-tested; real bwrap cannot run in the
      reference container (L-07), so desktop verification is still open.
- [x] Monaco ↔ clangd: hover, completion, definition, references,
      signature help, formatting request, `publishDiagnostics`.
- [x] File tree on the real filesystem with inotify watching.
- [x] Tab bar on real open files, with dirty state, state restore, and
      external-change handling.
- [x] Problems panel on real diagnostics, click-to-navigate.
- [x] Status bar: line/column, language, encoding, EOL, clangd status,
      sandbox status, branch, problem counts.
- [x] Command palette with 30+ real commands and keyboard shortcuts
      (master prompt asked for ~10).
- [x] IPC validation for every method, with security tests
      (`core/tests/test_validate.cpp`).
- [x] Threat model document (`docs/security/threat-model.md`).
- [x] First `.deb` package with SBOM, AppStream, icons, bwrap AppArmor
      profile, signed local APT repository (`scripts/build-deb.sh`).
- [x] Shell workspace allowlist: only CLI, native dialog, or recent projects
      can become a workspace root (`scripts/test-e2e.sh`).

**Exit criterion status:** open a real CMake project, edit, save, see errors,
navigate by symbol — verified end-to-end with real clangd (screenshots in
`docs/screenshots/`). The clean-VM `apt install` check is still outstanding
(L-05).

### 7.3. Phase 2 — Multi-language and navigation

Goal: Anvil stops being C++-only and gains project-wide navigation.

- [ ] `rust-analyzer` for Cargo projects, in the sandbox.
- [ ] `pylsp`/`pyright` for Python projects, in the sandbox.
- [~] Symbol outline panel. The core method `lsp/documentSymbols` and a typed
      API wrapper exist; there is no outline UI yet.
- [ ] Go to Symbol in File (`Ctrl+Shift+O`) and in Workspace (`Ctrl+T`).
- [x] Find All References with grouping. Delivered early in 0.0.1 as
      `Shift+F12` plus a grouped references dialog (not a Monaco peek view).
- [~] Rename symbol. The core implements `lsp/rename` with workspace-edit
      normalisation and validation tests; there is no UI command or typed
      wrapper yet. Do not call it “done” until the UI applies edits safely.
- [~] Global search. File-name search over the workspace exists
      (`fs/searchFiles`); full-text content search via `ripgrep` (argv style)
      is not implemented.
- [~] Multi-cursor and column selection. Monaco provides multi-cursor and
      column selection out of the box; Anvil has not documented, verified, or
      customised them.
- [ ] LSP completion for languages other than C/C++ in the UI providers
      (providers are currently registered for `cpp` only).

**Exit criterion (from the master prompt):** a Rust or Python project gets
completion, diagnostics, and navigation inside Anvil, sandboxed, with no
C++ regressions.

### 7.4. Phase 3 — Build, run, debug

Goal: build, run, and debug a real CMake project without leaving Anvil.

- [ ] CMake configuration: parse and run CMake only on an explicit, confirmed
      user action, inside the sandbox.
- [ ] Build runner (`cmake --build`, `cargo build`, `make`), streamed to the
      panel.
- [ ] Build stderr parsed into Problems with file:line mapping.
- [~] Run configurations UI. The dialog exists as a disabled Phase 3 preview;
      there is no real launch logic.
- [ ] DAP: launch, attach, breakpoints (gutter + panel), step, continue,
      pause, stop.
- [ ] Debug panel: call stack, variables tree, watch, breakpoints.
- [ ] Integrated terminal (xterm.js + native PTY, isolated).

**Exit criterion:** open a CMake project, build, run under GDB, hit a
breakpoint, inspect variables — all inside Anvil.

### 7.5. Phase 4 — Parity and ecosystem

Goal: an IDE that can replace a heavyweight one for daily C++ work, plus an
extension surface.

- [~] Git panel. **IMP-009** delivered in 0.0.2: status, stage, unstage,
      commit, and a unified diff viewer. **IMP-011** completes it in 0.0.4:
      branches, hunk staging, side-by-side diff, history, blame, stash,
      merge/rebase, conflict resolution.
- [ ] Diff editor (Monaco `createDiffEditor`) driven by Git status.
- [ ] Refactorings beyond LSP: extract function, inline variable
      (through `libclang` in the core).
- [ ] Global index (Tree-sitter + `libclang`) for instant project-wide search.
- [ ] AI assistant panel. **IMP-003** ships in 0.0.6 with the ask/auto/full
      access switch (IMP-013). The design allows an agent to use its own tools;
      other providers are architecturally possible but not scheduled.
- [ ] Plugin SDK with a WASM sandbox and explicit capabilities.
- [x] Themes. **IMP-002** and **IMP-007** delivered six themes plus `auto`
      in 0.0.2: Anvil Dark, Light, High Contrast, Monokai, Dracula, and Nord,
      each with a Monaco variant and AA contrast.
- [x] Settings UI. Shipped in 0.0.1 as a modal with editor, C/C++, and
      security sections; 0.0.2 adds Appearance (language, theme, fonts).
- [ ] Auto-updater through APT, with explicit user consent.
- [x] Localization. **IMP-001** delivered English/Russian switching in 0.0.2
      with typed dictionaries, pluralization, and `<html lang>`. The structure
      supports more languages; none are scheduled yet.
- [ ] Secret storage through libsecret/D-Bus. **IMP-014** makes this a
      prerequisite for network Git in 0.0.4. Nothing in 0.0.2 stores secrets.
- [x] Security audit log with redaction (shipped early in 0.0.1).
- [ ] Dependency auditing in CI (`npm audit` is manual today; C++ and Rust
      dependency audits are not wired into a pipeline).
- [x] Font selection (**IMP-004**, owner request, not in the master prompt):
      delivered in 0.0.2 for UI and editor families, sizes, ligatures, and line
      height, with fontconfig enumeration in the shell.
- [x] Automatic dependency/include resolution (**IMP-006**, owner request):
      delivered in 0.0.2. Compile databases are merged, safe include roots are
      mounted read-only automatically, and unresolved roots get a one-click
      approval banner.

### 7.6. Release 0.0.2 scope — shipped 2026-12-04

Theme: **“Make it yours, make it resolve your dependencies, keep your history.”**

| ID | Item | Status | Exit criterion |
|---|---|---|---|
| IMP-001 | Russian UI localization | DONE (0.0.2) | Language switch works without restart; all UI strings translated |
| IMP-002 | Theme selection in Settings | DONE (0.0.2) | Theme switches live and persists, AA contrast |
| IMP-004 | Font selection (UI + editor) | DONE (0.0.2) | Fonts switch live, persist, fallback safe |
| IMP-006 | Automatic dependency/include resolution | DONE (0.0.2) | C/C++ projects resolve dependencies with no manual includePath |
| IMP-007 | Additional themes (Monokai, Dracula, Nord) | DONE (0.0.2) | Six themes + automatic; AA contrast on each |
| IMP-008 | Font picker with per-family preview | DONE (0.0.2) | Dropdown renders each family name in its own font |
| IMP-009 | Git panel (stage, unstage, commit, diff) | DONE (0.0.2) | Hooks and repository filters cannot execute |
| IMP-010 | VS Code benchmark comparison | DONE (0.0.2) | Reproducible script and honest methodology |
| IMP-003 | Codewhale agent in the AI panel (tools + access modes) | PLANNED (0.0.6) | Agent may use tools; ask/auto/full switch; needs an ADR |

**0.0.2 exit criteria — final state:**

- [x] IMP-001, IMP-002, IMP-004, IMP-006, IMP-007, IMP-008, IMP-009, IMP-010
      meet their acceptance criteria in §9.
- [x] `./scripts/test.sh` passes (79/79).
- [x] `npm run typecheck && npm run build` passes.
- [x] UI gates pass: `npm run check:contrast` (six themes, AA) and
      `npm run check:i18n`.
- [x] Screenshots in `en` and `ru` exist under `docs/screenshots/0.0.2/`.
- [x] `./scripts/build-deb.sh` and `./scripts/verify-deb.sh` pass for
      `anvil_0.0.2-1_amd64.deb`.
- [x] Startup and idle memory measured against VS Code
      (`docs/benchmarks-vscode.md`); Anvil is 3.6× lighter in memory and
      24× smaller on disk, but 2.2× slower to interactive.
- [x] `PROJECT.md` statuses and §11 changelog are updated.
- [x] `docs/security/threat-model.md` covers the Git process profile and
      compile-database handling.
- [x] No invariant from §2 is weakened by the delivered changes.

**Owner re-scope during 0.0.2:** Git write operations were moved *into* 0.0.2
(status, stage, unstage, commit, diff) at the owner's request, replacing the
agent for this release. The agent (IMP-003) moves to the end of the roadmap.

**Still out of 0.0.2:** build execution, debugger, terminal, plugin sandbox,
auto-update, Rust/Python servers, Git branch switching and merge/rebase.

### 7.7. Cross-cutting workstreams

These are not tied to a phase and can be scheduled in any release.

- [ ] CI pipeline: build, tests, typecheck, package verification on every
      push (GitHub Actions or equivalent).
- [ ] `lintian` clean run and a clean-Ubuntu `apt install` / `remove` /
      `purge` verification before any public release (L-04, L-05).
- [ ] Production GPG signing key for the APT repository and a published,
      HTTPS-served repository (L-06).
- [ ] Startup and memory debt L-01…L-03: lazy Monaco, custom URI scheme,
      clangd background-index tuning.
- [~] SBOM generation. Shipped per release; not yet published as a separate
      release asset.
- [ ] Wayland verification and a screen-reader/accessibility audit.
- [ ] ARM64 packaging.
- [ ] Opt-in crash reporting (never on by default, never with source content).
- [ ] Documentation localization (the handbook stays English; the master
      prompt is Russian).

### 7.8. Recorded deviations and decisions

1. **Tauri replaced by a native C++ WebKitGTK shell.** The owner instructed
   C++ for the implementation and the reference environment has no Rust
   toolchain. Rationale and consequences: `docs/adr/0001-native-cpp-shell.md`.
   The core and IPC contract are unaffected; the shell is replaceable.
2. **Phase 4 items pulled into 0.0.2.** The owner requested localization,
   themes, fonts, Git, and a Codewhale connector. Localization, themes, fonts,
   and Git shipped; the agent moved to 0.0.6. Remaining Phase 4 items stay in
   §7.5.
3. **References, signature help, formatting, and the settings UI shipped in
   0.0.1**, although the master prompt listed references in Phase 2 and
   settings in Phase 4.
4. **No `execve` deny in the seccomp profile.** bubblewrap installs the filter
   immediately before exec'ing the payload, so an exec-deny rule would prevent
   clangd from starting. Isolation relies on namespaces, `no_new_privs`, a
   read-only workspace, and network denial. Documented in the threat model.
5. **Bundled classic UI script instead of lazy ES-module chunks.** `file://`
   cannot reliably load lazy module chunks; a custom URI scheme is the planned
   fix (L-03).
6. **Git runs without filesystem namespaces (0.0.2).** Git must write
   `.git/index` and read the worktree, so it is spawned directly with argv,
   `no_new_privs`, a fixed minimal environment, and audited. Hooks, fsmonitor,
   external diff, textconv, pager, commit signing, clean/smudge filters are
   disabled; a repository that defines a process filter is refused. This is a
   documented deviation from the "defined sandbox profile" wording of §2.1.9;
   residual risk and the future path (bubblewrap with a writable `.git`) are in
   `docs/security/threat-model.md`.
7. **ROS is not a product target (owner decision, 2026-12-04).** Anvil is a
   general-purpose C/C++ IDE. IMP-005 (ROS 2 environment profiles) is rejected
   and must not be reintroduced; dependency resolution is handled generically
   by IMP-006 from compile databases and include roots. Do not frame features
   or documentation around ROS, colcon, or ament. Multi-package build layouts
   are supported because they are ordinary CMake layouts, not because of ROS.

### 7.9. Milestones and the definition of 1.0

| Milestone | Meaning |
|---|---|
| 0.0.1 | Phase 1: a working C++ editor with clangd and a sandbox |
| 0.0.2 | Personalization, automatic dependency resolution, Git panel, benchmarks |
| 0.0.3 | Ubuntu 20.04 – 26.04 support |
| 0.0.4 | Complete Git client including remotes, plus code navigation |
| 0.0.4.1 | Stabilization: the owner's ten daily-use defects and UX gaps before 0.0.5 |
| 0.0.5 | Speed (L-01…L-03) and additional languages through LSP |
| 0.0.6 | Codewhale agent with access modes, and an interface refresh |
| 0.1.0 (tentative) | Phase 3: build, run, debug, terminal |
| 1.0.0 (tentative) | Phase 4 essentials + production release criteria |

**1.0.0 is not “all phases done”.** It means:

- [ ] A real CMake C++ project can be built, run, and debugged inside Anvil.
- [ ] At least one non-C++ language works end-to-end through LSP.
- [ ] Startup and idle memory meet the targets in §5.5, or the targets are
      formally revised by the owner with measurements.
- [ ] Package installs and purges cleanly on a clean Ubuntu 24.04 VM.
- [ ] `lintian` is clean; the APT repository uses a production signing key.
- [ ] Threat model reviewed against the shipped feature set.
- [ ] No known P0 or P1 bugs open.

When a release starts, generate `prompts/masterprompt_<version>.md` from §7.6
and §9 for that release. `PROJECT.md` stays the living status file; the
masterprompt is the frozen assignment for that version.

---

### 7.10. Release priorities 0.0.3 – 0.0.6

The owner fixed this order on 2026-12-04: distribution support comes first
because development will happen on Ubuntu 26.04 as well. Everything planned
earlier shifts by exactly one release. Each release has one theme; work from a
later release does not start early unless the owner re-scopes.

#### 0.0.3 — run on Ubuntu 20.04, 22.04, 24.04, and 26.04 (shipped 2026-12-07)

Theme: **“One project, every LTS release.”**

Today the `.deb` is built on Ubuntu 24.04 and therefore requires glibc 2.38,
`libgtk-3-0t64`, and `libspdlog1.12-fmt9`. It cannot install on 20.04 or 22.04,
and its suite is hardcoded to `noble`. IMP-016 fixes that.

Scope:

1. **Build floor on the oldest release.** Build the release artifacts inside an
   Ubuntu 20.04 container so the glibc symbol floor is 2.31 and the binaries run
   on 20.04 through 26.04 (glibc is forward-compatible, never backward).
2. **Toolchain on 20.04.** 20.04 ships CMake 3.16 and GCC 9; the project needs
   CMake ≥ 3.20 and C++20. Use a newer GCC from `ubuntu-toolchain-r/test` plus
   `-static-libstdc++ -static-libgcc` for the 20.04 variant, so users do not
   need a newer libstdc++ than their release provides. This is documented, not
   hidden, and costs roughly 1.5 MB in the package.
3. **WebKit duality.** 20.04 provides `webkit2gtk-4.0`; 22.04+ provides
   `webkit2gtk-4.1`. The shell uses the WebKit2 C API that exists in both, so
   the build takes `-DANVIL_WEBKIT=4.0|4.1` and selects the pkg-config module.
   Two artifacts come from one source tree.
4. **Per-release packaging.** Build one `.deb` per Ubuntu release in a container,
   so `dpkg-shlibdeps` emits that release's real dependency names
   (`libgtk-3-0` vs `libgtk-3-0t64`, `libspdlog1.10` vs `1.12-fmt9`).
   `scripts/build-deb.sh` stops hardcoding `noble`; the suite comes from the
   build environment.
5. **AppArmor only where it applies.** The bwrap profile is needed where
   unprivileged user namespaces are restricted (Ubuntu 23.10+). Install it
   conditionally; do not ship a dead file on 20.04 and 22.04.
6. **Smoke test in every container.** `--smoke-test` under Xvfb inside each
   image, plus `anvil-core --self-test` and an install/remove cycle. If
   bubblewrap cannot create a user namespace in that container, the release
   must fail closed with a clear message, not a crash.
7. **Non-Ubuntu fallback.** Produce a plain `tar.gz` with the binaries and UI
   assets, so Debian/Fedora/Arch users can run Anvil without a distro package.
   This is a fallback, not a supported matrix.

**Added after the owner review (2026-12-06): Astra Linux 2.12 (Orel) is a
supported target.** Its public userland is Debian 9-based (glibc 2.24, GCC 6.3,
WebKitGTK 2.18), so it cannot build the tree; the package is assembled from
portable binaries built on Ubuntu 20.04, and the UI is downlevelled at build
time for its engine. See `scripts/build-astra.sh` and BUG-004.

**Out of scope for 0.0.3:** non-x86_64 architectures, Flatpak/snap/AppImage,
Windows, macOS.

Exit criteria:

- `anvil_0.0.3-1_*.deb` installs and starts on Ubuntu 20.04, 22.04, 24.04,
  26.04 **and Astra Linux 1.7 and 2.12**, verified by a scripted smoke test in
  the target userland for each.
- `anvil --version`, `anvil-core --self-test`, and a GUI smoke pass on every
  target.
- The dependency list on each release resolves with `apt-get install -s`.
- No `GLIBC_*` symbol newer than the target release; checked by a script.
- The `tar.gz` fallback runs on Debian 12.

**Known risks (documented, not hidden):**

- Ubuntu 20.04 left standard support in April 2025 and is ESM-only; WebKitGTK
  4.0 there is older than 4.1. If a WebKit feature is missing, the UI must
  degrade gracefully rather than crash. Owner explicitly asked for 20.04.
- Ubuntu 26.04 is new; GCC, CMake, and glibc move again. The `-Werror` build may
  surface new warnings; budget time for that.
- Static libstdc++ on the 20.04 variant enlarges the package and is a deliberate
  trade-off.

#### 0.0.4 — complete Git + code navigation (shipped 2026-12-08)

Theme: **“Work in the editor, not around it.”**

1. **A fully working Git client (IMP-011).**
   - Branch switching and creation, detached HEAD handling.
   - Hunk- and line-level staging and unstaging in a proper diff editor.
   - Side-by-side diff editor driven by Monaco `createDiffEditor`.
   - History: log, per-file history, and blame annotations.
   - Stash: save, list, apply, drop.
   - Merge and rebase with explicit confirmation, conflict list, and
     "open conflicted file".
   - Status refresh driven by the file watcher; status must never go stale.
   - **Network operations: clone, fetch, pull, push, and remote management.**
     Explicit, foreground, user-confirmed. Credentials via IMP-014. No
     background fetch, polling, or auto-retry.
   - Hooks and repository filters stay neutralised on every path.
2. **Code navigation (IMP-012).**
   - Symbol outline panel from `lsp/documentSymbols`.
   - Go to Symbol in File (`Ctrl+Shift+O`) and Workspace (`Ctrl+T`).
   - Rename-symbol UI for the implemented `lsp/rename`, applied atomically with
     a preview.
   - Project-wide reference search grouped by file.

Exit criteria:

- Switch branches, stage hunks, commit, view history and blame, stash, resolve a
  merge conflict, and fetch/pull/push against a remote without leaving Anvil.
- Outline, both Go to Symbol commands, and rename work on a real C++ project.
- No new P0/P1 bug; tests, UI gates, E2E, and `.deb` verification pass on every
  supported Ubuntu release from 0.0.3.

> **0.0.4-1 is withdrawn (BUG-016).** It shipped an AppArmor profile attached
> to `/usr/bin/bwrap`, which displaced the distribution's profile and broke
> every GTK application on the machine. The first usable package is
> **0.0.4-2**; see §8 BUG-016 before installing anything from this branch.

Status on 2026-12-07 (commit `5de059b` and later): implemented and verified
locally, and the full matrix is green. `build-distro-matrix.sh` built all six
targets; each Ubuntu release ran 102/102 tests in its own userland, `PASS` from
`verify-deb.sh` and `smoke-deb.sh` (dependencies resolve, `dpkg -i`,
`--version`, `--self-test`, GUI `SMOKE_OK`, `dpkg -r`). Both Astra userlands
reached `SMOKE_OK` and were installed, run and removed cleanly. The `tar.gz`
fallback passes its gate. `test-clangd.sh`, `test-nav-clangd.sh` and
`test-git-network.sh` all pass against real clangd and a real authenticated
HTTPS remote.

Remaining before a release decision: the CI matrix on the merged commit and
the human checks in `docs/RELEASE-READINESS.md` §3.

#### 0.0.4.1 — stability and daily-use fixes (in preparation)

Theme: **“Make 0.0.4 dependable every day.”**

This is an intermediate release between 0.0.4 and 0.0.5. The owner fixed the
scope on 2026-12-08: exactly the ten reported defects and usability gaps below.
Performance work (L-01…L-03) and new languages remain in 0.0.5; do not pull
those forward.

| ID | Owner request | Type | Area |
|---|---|---|---|
| BUG-023 | clangd misses Eigen and standard headers even with `compile_commands.json` | Bug | lsp |
| BUG-024 | a workspace with several Git repositories shows none | Bug | git, explorer |
| BUG-025 | no Git change markers in the editor; a changed file cannot be opened as a diff by clicking it | Bug | editor, git |
| BUG-026 | `anvil .` keeps the terminal occupied until the IDE exits | Bug | shell |
| IMP-017 | reference documentation for every shortcut and navigation command | Improvement | docs, ui |
| IMP-018 | user-confirmed bug reports as GitHub issues with redacted logs | Improvement | core, shell, ui, security |
| IMP-019 | resizable sidebar and right panel with persisted widths | Improvement | ui |
| IMP-020 | Git panel redesigned in the VS Code style, with branches at the bottom | Improvement | git, ui |
| IMP-021 | no OS title bar; fullscreen or borderless-maximized application window | Improvement | shell, ui |
| IMP-022 | a readable, tree-like Structure/Outline panel | Improvement | ui, lsp |

**Release rules**

1. Every item is closed with its acceptance criteria in §8/§9 or explicitly
   deferred by the owner. A silent drop is not allowed.
2. The clangd regression (BUG-023) is a release blocker: it must be reproduced
   and fixed against real clangd, not only a fake server.
3. The bug-report flow (IMP-018) is opt-in, previewed, redacted, and never
   automatic. It needs an ADR, a threat-model update, and a security review
   before implementation; it must not become telemetry.
4. The Git panel redesign (IMP-020) is an explicit owner-requested UI change,
   so it does not violate §2.2.4. It must reuse the design tokens and keep all
   six themes at WCAG AA.
5. No invariant in §2 is weakened. In particular, BUG-024 must stay inside the
   workspace jail, and IMP-018 must not add background network access.

**Exit criteria**

- All ten items meet their acceptance criteria; BUG-023, BUG-024, BUG-025 and
  BUG-026 have regression tests or a scripted reproduction.
- `./scripts/test.sh`, the real-clangd gates, the Git network gate, the UI
  gates (`typecheck`, `build`, `check:contrast`, `check:i18n`, `check:compat`),
  E2E, and `.deb` verification pass on every supported target from 0.0.3.
- `docs/KEYBINDINGS.md` exists and is checked against the command registry.
- `PROJECT.md` statuses, the changelog, and `docs/releases/v0.0.4.1.md` are
  updated; the release notes state what was verified and what was not.
- No new P0/P1 bug is open at the release decision.

#### 0.0.5 — speed and languages

Theme: **“Fast, and no longer C++-only.”**

1. **Performance debt L-01…L-03.** Lazy Monaco loading, a custom `anvil://` URI
   scheme so ES modules can be split, and clangd background-index tuning.
   Targets: interactive under 500 ms on the reference VM; full C++ stack under
   300 MiB. Re-measure and record in `docs/benchmarks.md`.
2. **More languages.** `rust-analyzer` and `pylsp`/`pyright` through the same
   sandboxed manager, starting with one language end-to-end. LSP providers must
   register per language, not `cpp` only.

Exit criteria:

- Startup and idle memory meet the targets, or the owner formally revises them
  with measurements.
- At least one non-C++ language works end-to-end through LSP with no C++
  regressions.

#### 0.0.6 — agent and interface refresh

Theme: **“An assistant, and a sharper workshop.”**

1. **Codewhale agent (IMP-003)** with the access-mode switch (IMP-013).
   Transport: `codewhale exec --output-format stream-json` behind an
   `AgentProvider` interface so other agents can follow; MCP is a later
   transport. The agent may use its own tools under `ask / auto / full access`,
   with the workspace jail, secret denylist, and audit log always enforced.
   Requires an ADR, a security review, and a fake-transport test.
2. **Interface refresh (IMP-015).** One icon set, consistent labels and wording
   in English and Russian, spacing against the 8 px baseline, consistent empty
   states and dialogs. No layout or design-language change; all six themes keep
   WCAG AA.

Exit criteria:

- The agent works end-to-end with each access mode demonstrably different.
- No inconsistent or untranslated visible string; icons form one set; all themes
  pass the contrast gate.
- Tests, UI gates, E2E, and `.deb` verification pass on every supported release.

## 8. Bugs

<!-- BEGIN OWNER BUGS -->
<!-- Add one block per bug. Keep IDs stable. Do not delete fixed bugs. -->
<!-- END OWNER BUGS -->

**Status vocabulary:** `NEW`, `TRIAGED`, `IN_PROGRESS`, `FIXED (version)`,
`CANNOT_REPRODUCE`, `WONTFIX`, `DEFERRED (target)`.

**Severity:**
- `P0` — data loss, security bypass, crash on startup.
- `P1` — core workflow broken (open/save/intelligence), no workaround.
- `P2` — broken with a workaround, visual/UX defect.
- `P3` — minor polish.

### 8.1. Bug template (copy this block)

```
### BUG-000 — Short title

- Status: NEW
- Severity: P1
- Area: editor | explorer | lsp | fs | settings | packaging | shell | ui
- Found in: 0.0.1
- Environment: Ubuntu 24.04, clangd 18, X11/Wayland

**Steps to reproduce**
1.
2.
3.

**Expected**

**Actual**

**Evidence**
- Logs / screenshot / file sample (no secrets, no private code).

**Notes**
- Suspected cause, related files, workaround.
```

### BUG-001 — every project include reported as "file not found"

- Status: FIXED (0.0.2~pre3)
- Severity: P1
- Area: lsp
- Found in: 0.0.2~pre1, 0.0.2~pre2
- Environment: Ubuntu 24.04, clangd 18, multi-package CMake workspace built
  with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`

**Steps to reproduce**
1. Build a CMake workspace with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` so a
   `build/<target>/compile_commands.json` exists.
2. Open the workspace (or a package) in Anvil and a `.cpp` file.
3. Observe `'header' file not found` for every project include, not just one.

**Expected**
clangd receives the compile database and resolves project includes.

**Actual**
clangd started with no `--compile-commands-dir` and used a fallback command
without any `-I` flags.

**Evidence**
- `compile database: none` in the core log even though
  `build/pkg/compile_commands.json` existed and was 14.85 MiB.
- Reproduced with a 14.85 MiB database: 2 diagnostics before, 0 after the fix.

**Notes**
Three independent causes were fixed:
1. `environment::load_compile_commands` rejected databases above 8 MiB, so a
   a real multi-package database yielded zero entries and the merge produced
   nothing.
2. A single database was passed through by path even when it lived outside the
   workspace/cache, where the sandbox cannot read it.
3. A parse/merge failure left clangd with no database instead of falling back.

The fix raises the limit to 64 MiB / 200k entries, passes a single readable
database through untouched, merges multiple databases, falls back to the
largest readable original, and adds `lsp.compileCommandsPath` for build
directories outside the workspace. Regression tests cover oversized
databases, pass-through, external merges, and missing databases.

### BUG-004 — the Shell/UI could not run on Astra Linux 2.12's WebKitGTK 2.18

- Status: FIXED (0.0.3) — UI reaches ready on Astra; package ships
- Severity: P1 for the Astra target, no impact on the four Ubuntu releases
- Area: shell, ui, packaging
- Found in: 0.0.3
- Environment: Astra Linux 2.12 (Orel), public repository
  `dl.astralinux.ru/astra/stable/2.12_x86-64/repository`, WebKitGTK 2.18.6,
  glibc 2.24, GCC 6.3

**Steps to reproduce**
1. `scripts/build-astra.sh`
2. The script probes the target engine with
   `scripts/check-webview-floor.sh` and refuses to package.

**Expected**
The editor runs, or the platform is declared unsupported with evidence.

**Actual**
Two independent blockers were measured, not assumed:

1. **Build impossibility.** The public Astra 2.12 userland has GCC 6.3 and no
   `std::jthread`; the C++20 core cannot be compiled there. The package is
   therefore a repack of binaries built on Ubuntu 20.04.
2. **Engine floor.** `tests/e2e/webview-floor/` run inside an assembled Astra
   userland reports 7 of 12 checks failing, including the three constructs
   Monaco uses in its own regular expressions — Unicode property escapes
   (`\p{L}`), named capture groups (`(?<tag>)`) and the dotAll flag — plus
   lookbehind. These are syntax, not library functions, so they cannot be
   polyfilled, and one of them makes JavaScriptCore reject the whole bundle.

**Evidence**
- `scripts/check-webview-floor.sh --suite astra` output:
  `[FAIL] regex: unicode property escape \p{L}`,
  `[FAIL] regex: named capture group`,
  `[FAIL] regex: dotAll flag`, `[FAIL] regex: lookbehind`.
- The native stack does work: `anvil --version`, `anvil-core --version` and
  `anvil-core --self-test` pass inside the Astra userland, and the probe page
  reports its results **through the product's own bridge**, which proves the
  shell, the bridge and the core start on glibc 2.24 with WebKitGTK 2.18.
- `ldd -r` reports zero unresolved symbols for both binaries.

**Work done to get this far (kept, because it removes real portability debt)**
- The WebView bridge now serializes messages through the JavaScriptCore C API
  (`JSValueCreateJSONString`) instead of the JSCValue helpers that appeared in
  WebKitGTK 2.22. The entry points are resolved with `dlsym`, so the `-Werror`
  build stays clean and the binary runs on 2.18 through 2.52.
- `webkit_settings_set_enable_media` is called only when present (2.18 lacks it).
- `web-process-terminated` falls back to `web-process-crashed` (renamed in 2.20),
  with an adapter for the old two-argument signature.
- The UI bundle is built for ES2017 instead of ES2020, and `src/lib/compat.ts`
  installs the ES2019–ES2021 library functions the bundle uses.
- The portable build compiles spdlog in and supplies `pthread_cond_clockwait`,
  so the binaries require glibc 2.17 rather than 2.30.

**Resolution (0.0.3)**
The engine floor turned out to be reachable without dropping Monaco, because
the blockers are all in code we ship, not in the platform:

1. **Regular expressions.** `apps/desktop/scripts/downlevel-regex.mjs` parses
   the built bundle with acorn and rewrites only the expressions the old engine
   rejects — regex literals and `new RegExp(...)` calls using Unicode property
   escapes or named groups — into `__anvilRe(pattern, flags)`. That helper
   tries the original first (unchanged behaviour on 2.38–2.52) and only on
   failure falls back to explicit ranges, emulating `.groups` for named
   captures. Everything else in Monaco that uses the property escapes goes
   through its own `ym` wrapper, which already swallows the error and disables
   the affected command.
2. **Runtime APIs.** `apps/desktop/src/lib/compat.ts` now also provides
   `ResizeObserver`, `queueMicrotask`, `requestIdleCallback`,
   `Promise.prototype.finally`, `AbortController`/`AbortSignal` and the modern
   `MediaQueryList` listeners on top of the legacy `addListener` pair.
3. **Packaging.** Packages are built with `-Zxz`, because Astra's dpkg 1.18
   cannot read zstd members.

Verified end to end inside an Astra 2.12 userland assembled from the public
`orel` repository: `check-ui-runs.sh` reports `SMOKE_OK`, and
`smoke-deb.sh` installs the package, runs `--version`, `--self-test`, the GUI
handshake, and removes it.

**Options that were considered and not taken**
1. Targeting a newer Astra release — none is public as of this build.
2. A reduced UI without Monaco — no longer necessary.
3. An `anvil-core`-only package — no longer necessary.

---

### BUG-003 — the AppArmor profile is not validated on 24.04/26.04

- Status: FIXED (0.0.3)
- Severity: P3
- Area: packaging
- Found in: 0.0.3
- Environment: Ubuntu 24.04 / 26.04 packages

**Steps to reproduce**
1. Build the noble or resolute package in a userland without `apparmor_parser`.
2. `scripts/verify-deb.sh` passes and the package ships
   `/etc/apparmor.d/anvil-bwrap`.

**Expected**
The profile's syntax is validated whenever the package ships it.

**Actual**
`verify-deb.sh` validates the profile only when `apparmor_parser` happens to be
installed; otherwise it checks the file's presence and the `userns,` rule but
not that the profile parses. The 0.0.3 rootfs used for the matrix does not
install `apparmor`, so the parse check did not run for noble and resolute.

**Evidence**
- `command -v apparmor_parser` is absent in `build/matrix/noble/rootfs`.
- The profile content is unchanged from 0.0.2, which was validated on 24.04
  with `apparmor_parser -Q -T`.

**Notes**
Low risk: the profile text is small and unchanged, and loading it is
best-effort in `postinst` (`|| true`).

**Resolution (0.0.3)**
`apparmor` is in the matrix rootfs and CI package lists, so
`apparmor_parser -Q -T` runs on 24.04 and 26.04, and a missing parser is fatal
under `ANVIL_STRICT_VERIFY=1` (the default for `build-deb.sh` and CI).
Verified: the noble package validates with the real parser inside its own
userland, strict mode, no skipped capability.

---

### BUG-006 — the Astra 1.7 package aborted in GTK initialisation

- Status: FIXED (0.0.3)
- Severity: P1 for the Astra target
- Area: build, packaging
- Found in: 0.0.3
- Environment: Astra Linux 1.7 (Smolensk), WebKitGTK 2.36, portable binaries

**Steps to reproduce**
1. `scripts/build-astra.sh --target astra_1_7`
2. The UI gate starts the shell in the Astra userland and it aborts.

**Expected**
`SMOKE_OK`, as on 2.12.

**Actual**
```
terminate called after throwing an instance of 'std::bad_alloc'
  what():  std::bad_alloc
```

**Root cause**
The Ubuntu 20.04 build links libstdc++ statically (`-static-libstdc++`) so the
package does not demand a newer runtime than the target provides. A static
libstdc++ exports its symbols from the executable by default. WebKitGTK is a
C++ shared library, so the loader bound WebKit's own internal libstdc++ calls
to the older static copy embedded in `anvil`, and GTK init threw.

Astra 2.12 did not show this because its WebKitGTK 2.18 was built against a
compatible ABI; 1.7's 2.36 was not.

**Fix**
`-Wl,--exclude-libs,ALL` for static-libstdc++ builds, so the executable exports
nothing from the static archive. Verified: the UI gate reports `SMOKE_OK` on
Astra 1.7 and the install/run/remove smoke test passes.

---

### BUG-005 — clangd older than 12 could not start

- Status: FIXED (0.0.3)
- Severity: P1 on Ubuntu 20.04 with the distro clangd
- Area: lsp
- Found in: 0.0.3
- Environment: Ubuntu 20.04, `clangd 10.0.0-4ubuntu1` (Ubuntu 20.04's `clangd`
  package; the package Recommends `clangd-18 | clangd`)

**Steps to reproduce**
1. Install Ubuntu 20.04's `clangd` (version 10).
2. Open a C++ project and a `.cpp` file.
3. `lsp/ensure` fails with `Language server exited`.

**Expected**
C/C++ intelligence works with any clangd the package recommends.

**Actual**
clangd exited during argument parsing. The core passed `--enable-config=false`,
which clangd 10 does not know:

```
clangd: Unknown command line argument '--enable-config=false'.
clangd: Did you mean '--enable-matrix=false'?
```

**Evidence**
- Running `clangd --enable-config=false` inside the focal userland reproduces
  the exact message above.
- `scripts/test-clangd.sh` against focal's clangd failed with
  `[FAIL] Language server exited` before the fix and passes after it.

**Notes**
Found by the new real-clangd test, which is why that test is now part of the
definition of done. The fix asks the server what it supports (`clangd --help`)
and only passes optional flags it recognises; when `--enable-config` is absent
and `lsp.enableProjectConfig` is off, a warning says that `.clangd` files will
still be read rather than pretending the setting was honoured.

---

### BUG-002 — the fallback build never reports ready on Debian 12's WebKitGTK

- Status: FIXED (0.0.3)
- Severity: P2
- Area: shell
- Found in: 0.0.3
- Environment: Debian 12.15 (bookworm), WebKitGTK 4.0 **2.50.6**, GTK 3.24.38,
  `anvil-0.0.3-focal-x86_64.tar.gz` run under Xvfb inside an unprivileged
  bwrap namespace

**Steps to reproduce**
1. Unpack the `tar.gz` fallback on Debian 12.
2. Run `bin/anvil --smoke-test --dev` under Xvfb.
3. Observe the 30-second startup watchdog: `SMOKE_TIMEOUT`, no `SMOKE_OK`.

**Expected**
The UI reaches `shell/ready` and the shell prints `SMOKE_OK`, as it does on
all four Ubuntu releases.

**Actual**
The page loads and `WebKitWebProcess`, `WebKitNetworkProcess` and
`anvil-core --stdio` are all running, but the UI never sends `shell/ready`;
the watchdog fires. No JavaScript console error is logged in `--dev` mode,
so the bundle is not throwing at parse or execution time as far as the shell
can see.

**Evidence**
- `bin/anvil --version`, `bin/anvil-core --version` and
  `bin/anvil-core --self-test` pass on the same userland.
- Process list at t+12 s: `anvil`, `anvil-core --stdio`, `WebKitWebProcess`,
  `WebKitNetworkProcess`.
- The `.deb` for every Ubuntu release passes the same GUI smoke test, so the
  bridge code path itself works.

**Resolution (0.0.3)**
The shell used to flush queued events on `WEBKIT_LOAD_FINISHED`, which fires
before a module bundle has finished executing on newer engines; events then
arrived before `window.__anvilReceive` existed. Delivery is now released by the
page's first message (see `forward_to_core`). The portable build also supplies
`pthread_cond_clockwait` and compiles spdlog in, and the UI is downlevelled,
so the same artifact runs on 2.24–2.52.

Verified: `SMOKE_OK` inside a Debian 12.15 userland with WebKitGTK 2.50, and on
Astra 2.12 with WebKitGTK 2.18.

---

### BUG-007 — the Git status panel never refreshed after a file changed

- Status: FIXED (0.0.4)
- Severity: P2
- Area: ui (SCM panel), stores
- Found in: 0.0.3
- Environment: every supported system

**Steps to reproduce**
1. Open a Git repository with a clean tree.
2. Edit a tracked file in the editor and save it.
3. Look at the Source Control panel without pressing anything.

**Expected**
The file appears under Changes, as IMP-011 requires ("status within one
second of an external file change").

**Actual**
The panel still showed the tree as it was when the panel first mounted. The
`fs:changed` notification was delivered to the workspace and editor stores
only; the Git store refreshed once, on workspace open.

**Resolution (0.0.4)**
`useGitStore.noteFsActivity()` is called from the `fs:changed` bridge event and
coalesces a burst of events into one `git/status` read 250 ms later. A checkout
that touches hundreds of files therefore produces one status call, not
hundreds, and the panel reflects the change well inside the one-second bound.
Verified by the UI build, the typecheck gate and the GUI smoke test; the
timing itself is a property of the 250 ms debounce and was not measured
against a live inotify burst on every target.

---

### BUG-008 — an untracked file showed an empty diff

- Status: FIXED (0.0.4)
- Severity: P2
- Area: core (Git), ui
- Found in: 0.0.3
- Environment: every supported system, any Git version

**Steps to reproduce**
1. Create a new file in a clean repository.
2. Press "Show diff" on it in the Source Control panel.

**Expected**
A diff that shows the file as added.

**Actual**
"git diff -- <path>" prints nothing for a path with no index entry, so the diff
modal was empty and its empty-state text blamed a binary file.

**Resolution (0.0.4)**
`read_git_diff` falls back to `git diff --no-index --no-ext-diff -- /dev/null
<path>` when the plain diff is empty and the file exists. The structured diff
marks the file `untracked`, and the diff editor shows the whole file on the
right side and an empty left side. Regression test: `Git.UntrackedFileHasADiff`.

---

### BUG-009 — a workspace below the repository root was reported as "not a Git repository"

- Status: WONTFIX (documented limitation in 0.0.4)
- Severity: P3
- Area: core (Git), UI copy
- Found in: 0.0.4
- Environment: every supported system

**Steps to reproduce**
1. Open a subdirectory of a Git repository as the workspace.
2. The Source Control panel reports "no repository".

**Actual**
`run_git` requires `<workspace>/.git` to exist.

**Resolution (0.0.4)**
This is deliberate, not an oversight: the workspace is the path jail, and Git
operations on a parent repository would touch files outside it. Making the
workspace a repository root is a documented requirement in the panel's
no-repository message and in the README limitations. Revisiting it would
require an owner decision on a second jail root.

---

### BUG-010 — the tar.gz fallback did not link when built on Ubuntu 22.04 or newer

- Status: FIXED (0.0.4)
- Severity: P2 for the fallback artifact
- Area: build (CMake), packaging
- Found in: 0.0.4
- Environment: any host whose spdlog package builds against an external fmt
  (Ubuntu 22.04, 24.04, 26.04)

**Steps to reproduce**
1. On Ubuntu 26.04, run `./scripts/build-tarball.sh`.

**Expected**
A `tar.gz` with spdlog compiled in and no `libspdlog` dependency.

**Actual**
Link failure: undefined references to `fmt::v10::detail::vformat_to<char>`. The
header-only branch took spdlog's headers and `SPDLOG_HEADER_ONLY`, but the
.pc file on newer releases also defines `SPDLOG_FMT_EXTERNAL`, so spdlog's
headers called into a fmt library that nothing linked. The 0.0.3 release never
hit this because the fallback was only ever built inside the 20.04 userland,
where spdlog 1.5 bundles fmt.

**Resolution (0.0.4)**
`core/CMakeLists.txt` links `libfmt` through pkg-config only when the spdlog
`.pc` file actually defines `SPDLOG_FMT_EXTERNAL`, so the 20.04 path is
unchanged. Verified by building the fallback on 26.04 (links, `PASS`) and by a
header-only release build inside the 20.04 userland.

---

### BUG-011 — the Astra packages could ship binaries from an older commit

- Status: FIXED (0.0.4)
- Severity: P1 for the Astra artifacts (a stale package built from code that is
  not the release), no impact on the four Ubuntu targets
- Area: build (`scripts/build-astra.sh`)
- Found in: 0.0.4
- Environment: every build after the first, when `build/repack/ubuntu_20_04`
  already exists

**Steps to reproduce**
1. Build the Astra packages once.
2. Change `core/` and rebuild the matrix.

**Expected**
The Astra packages are assembled from binaries built at the current commit.

**Actual**
`build-astra.sh` only built the portable binaries when they were *missing*.
On every later run it reused the cached ones, so the Astra `.deb` files
contained code from an earlier commit. Caught by comparing the shipped
`anvil-core` against the source: it did not contain a string added in the
latest commit.

**Resolution (0.0.4)**
The script now rebuilds when any file under `core/`, `shell/` or the top-level
`CMakeLists.txt` is newer than the cached `anvil-core`, and
`ANVIL_REPACK_NO_REBUILD=1` is the explicit opt-in for accepting a cache that
was verified by hand. Verified by rebuilding both Astra packages and confirming
the shipped binaries match the current sources.

---

### BUG-012 — `git.credentialMode` could not be changed over IPC

- Status: FIXED (0.0.4)
- Severity: P1 for IMP-014 (the feature was unreachable from the UI)
- Area: core (IPC validation), settings
- Found in: 0.0.4
- Environment: every supported system

**Steps to reproduce**
1. `settings/set` with `{"key": "git.credentialMode", "value": "libsecret"}`.

**Expected**
The setting is stored and the next network operation uses the keyring.

**Actual**
`InvalidParams: Unknown setting: git.credentialMode`. The key existed in
`Settings` (defaults, `is_known_key`, `validate_assignment`) but not in the
allow-list inside `ipc::validate::parse_settings_set`, whose final `else`
rejects anything it does not recognise. A test that asserted the round trip —
mode set, then read back through `git/credentialStatus` — caught it; the unit
tests did not, because they exercise `Settings` directly and never go through
the IPC validator.

**Resolution (0.0.4)**
The validator accepts `helper | libsecret | prompt` and rejects anything else
with a message naming the three values. This is exactly the third-place rule in
§3.7 (defaults in `settings.cpp`, IPC validation in `validate.cpp`, typed UI
store): a setting added to only two of the three places is inert.

---

### BUG-013 — the credential helper could not reach the keyring

- Status: FIXED (0.0.4)
- Severity: P1 for IMP-014 on every desktop
- Area: core (Git spawn environment)
- Found in: 0.0.4
- Environment: any system where the Secret Service is reached through the
  session bus (that is, every normal desktop)

**Steps to reproduce**
1. Set `git.credentialMode = libsecret` and store a token.
2. Push to an HTTPS remote that requires authentication.

**Expected**
Git authenticates through `anvil-git-credential`.

**Actual**
`git push` failed with `remote: authentication required`. The core spawns Git
with a private, explicit environment, and that list did not include
`DBUS_SESSION_BUS_ADDRESS`. Git's credential helper is a grandchild of the core
(core -> git -> helper) and inherits only that environment, so libsecret found
no bus, the helper exited 1, Git fell through to `/bin/true` as its askpass and
sent an empty credential.

**Resolution (0.0.4)**
Network spawns now pass `DBUS_SESSION_BUS_ADDRESS`, and only in its private
unix form (`unix:path=/...`), so the address cannot redirect credentials to a
bus on another machine. It is an address, not a secret, so the "no inherited
environment" rule stands: the value is copied deliberately, not leaked. Verified
by `scripts/test-git-network.sh`, which asserts that the helper reads the token
under exactly the environment the core constructs for Git.

---

### BUG-014 — the credential status claimed a keyring it could not reach

- Status: FIXED (0.0.4)
- Severity: P2
- Area: core (secrets), UI (settings)
- Found in: 0.0.4
- Environment: Astra Linux 1.7 and 2.12 userlands, minimal servers

**Steps to reproduce**
1. On a system with `libsecret-1.so.0` installed but no running Secret Service,
   open Settings and choose a keyring credential mode.

**Expected**
The UI says the keyring is unavailable.

**Actual**
`git/credentialStatus` reported `libsecretAvailable: true`, because it only
checked that the library loaded.

**Resolution (0.0.4)**
`secrets::service_reachable()` performs one probe lookup and reports a `GError`
as unreachable. The status now carries `libsecretLibrary` (the library loaded)
and `libsecretAvailable` (a service answered), and the settings dialog explains
which of the two is missing.

---

### BUG-015 — the clangd gate regenerated the fixture inside a read-only tree

- Status: FIXED (0.0.4)
- Severity: P1 for the release matrix (every target after the first failed)
- Area: scripts (`scripts/test-clangd.sh`)
- Found in: 0.0.4
- Environment: `scripts/build-distro-matrix.sh`, whose rootfs driver mounts the
  repository read-only

**Steps to reproduce**
1. Run `./scripts/test-clangd.sh` on the host once (it writes
   `tests/fixtures/sample_cpp/build/compile_commands.json` with host paths).
2. Run `./scripts/build-distro-matrix.sh`.

**Expected**
Every target builds and passes its clangd gate.

**Actual**
Inside the rootfs the script saw a compile database pointing at the host path,
decided it had to regenerate it, and ran `prepare-fixtures.sh`, which does
`rm -rf` on the fixture build tree. The repository is mounted read-only there,
so `rm` failed with "Read-only file system" and `set -e` aborted the target
after `ubuntu_20_04`.

**Resolution (0.0.4)**
The gate no longer touches the repository at all: it copies `src/`, `include/`
and `CMakeLists.txt` into its temporary work directory and writes a compile
database that points at the copy. That is also more correct on its own terms —
a checked-in database records the machine that generated it — and it removes a
hidden dependency on fixture state left by an earlier run.

---

### BUG-016 — the package replaced the system AppArmor profile for bwrap and broke the desktop

- Status: FIXED (0.0.4-2)
- Severity: **P0, Critical.** Installed system-wide damage, not a crash in Anvil
  alone: every GTK application on the machine could abort.
- Area: packaging (AppArmor profile), maintainer scripts, shell window icon
- Found in: 0.0.4-1, by the owner on Ubuntu 26.04
- Environment: Ubuntu 24.04 and 26.04 (the releases where the profile was
  shipped); the installation itself is the damage, so the runtime failure
  follows on any desktop using sandboxed image loaders

**Steps to reproduce**
1. `sudo apt install ./anvil_0.0.4-1_ubuntu_26_04_amd64.deb`
2. Start Anvil, or any GTK application that draws an image or a window control.

**Expected**
Anvil runs; nothing else on the system changes.

**Actual**
```
Gtk-WARNING: Could not load a pixbuf from icon theme.
Gtk:ERROR:gtkiconhelper.c:495:ensure_surface_for_gicon: assertion failed
  (error == NULL): Failed to load /usr/share/icons/Yaru/16x16/status/image-missing.png:
  Loader process exited early with status '1'
Command: "bwrap" "--unshare-all" ... "/usr/libexec/glycin-loaders/2+/glycin-image-rs"
Bail out! ... Аварийный останов (core dumped) anvil .
```
The owner had to reinstall the GNOME desktop.

**Root cause**
The package installed a **second** AppArmor profile attached to
`/usr/bin/bwrap` (`profile anvil-bwrap /usr/bin/bwrap`). AppArmor permits one
profile per executable, so loading it displaced the distribution's own profile
— `bwrap-userns-restrict` on 26.04, which defines `bwrap` *and* `unpriv_bwrap`
and the `pix /** -> &bwrap//&unpriv_bwrap` stacking rules that glycin's bwrap
sandbox depends on. With the system profile displaced, the sandboxed image
loader exited 1, GDK-Pixbuf had no PNG decoder for the fallback, and GTK treats
a failed `image-missing` lookup as fatal (`g_error`), aborting the process.
Because the profile attaches to a **system-wide** binary, this was never
Anvil-specific: it took down the desktop.

**Resolution (0.0.4-2)**
- The package attaches AppArmor policy **only to its own three binaries**
  (`/usr/bin/anvil`, `/usr/lib/anvil/anvil-core`,
  `/usr/lib/anvil/anvil-git-credential`), and only on 24.04/26.04 where
  unprivileged user namespaces are restricted. It never attaches to
  `/usr/bin/bwrap` or any other shared executable; `stage-deb.sh` and
  `verify-deb.sh` both parse the attachment stanzas and refuse a package that
  names a path the package does not install.
- `postinst` removes the profile left by 0.0.4-1 (`apparmor_parser -R`), deletes
  the file, and **reloads the distribution's own** `bwrap-userns-restrict` /
  `bwrap` profile so `/usr/bin/bwrap` is governed by system policy again.
- `prerm` unloads Anvil's own profile on remove and upgrade, so a removed Anvil
  leaves no kernel policy behind; the conffile stays until purge, as Debian
  expects. `postrm` removes it on purge for an install that was never upgraded.
- The shell no longer resolves its window icon by name
  (`gtk_window_set_icon_name`), which is the one themed-icon lookup Anvil
  controlled; it loads a packaged PNG and continues if that fails. A binary
  gate in `verify-deb.sh` keeps the symbol from returning.
- `smoke-deb.sh` snapshots every system profile under `/etc/apparmor.d` and the
  loaded `aa-status` entries before installing, and fails if the package
  changed or dropped any of them.
- CI's "allow bwrap user namespaces" step is now explicitly a **runner** fix:
  it reloads the distribution profile, or writes the canonical minimal one, and
  never installs a file from this repository.
- Fail-closed is unchanged: where unprivileged user namespaces are restricted
  and no policy grants them, Anvil refuses to start clangd and explains why.

**Lesson recorded as an invariant:** a package may adjust its own installation,
never the security policy of a binary it does not own. AppArmor attachments are
global, and a second profile is not additive.

---

### BUG-017 — a stale CMake cache made every build look like a broken tree

- Status: FIXED (0.0.4)
- Severity: P2 (developer and CI ergonomics, no shipped artifact affected)
- Area: build scripts
- Found in: 0.0.4
- Environment: any machine where the CMake generator path recorded in an
  existing build tree stops existing

**Steps to reproduce**
1. Configure `build/tests` while `ninja` resolves to a path under `/tmp` (a
   sysroot, a temporary package tree, a symlink in `~/.local/bin`).
2. Remove that path, then run `./scripts/test.sh`.
3. Run `./scripts/build-tarball.sh` on the same machine.

**Expected**
The tree configures with the ninja that is installed now.

**Actual**
```
CMake Error at CMakeLists.txt:13 (project):
  Running '/home/<user>/.local/bin/ninja' '--version' failed: no such file or directory
```
The failure names `project()` and points at `CMakeLists.txt`, so it reads like a
broken build file. The cache's `CMAKE_MAKE_PROGRAM` was the real problem, and
because `scripts/build-tarball.sh` reuses the same cache, the fallback artifact
failed too.

**Resolution (0.0.4)**
`anvil_cmake_generator_args` in `scripts/lib/distro.sh` resolves ninja now and
passes `-DCMAKE_MAKE_PROGRAM` on every configure, so a dead cached path is
replaced instead of reused. `scripts/test.sh` and `scripts/build.sh` use it.
`build-distro-matrix.sh` was unaffected because it configures fresh trees per
target.

---

### BUG-018 — every standard header showed "file not found" in the editor

- Status: FIXED (0.0.4-3)
- Severity: P1. The IDE looked broken on a fresh install: `std::size_t`,
  `std::chrono`, `std::string`, `<iostream>`, `<string>` were all errors, on
  every file, while hover and go-to-definition kept working.
- Area: core (compile-database handling, clangd arguments)
- Found in: 0.0.4-2, by the owner on Ubuntu 26.04 while editing this repository
- Environment: Ubuntu 26.04 (GCC 15, clangd 18). Every Debian/Ubuntu system
  was affected in principle; the failure only becomes visible when the
  installed GCC is newer than the clangd release.

**Steps to reproduce**
1. Open a CMake project with `compile_commands.json` and no `lsp.queryDriver`.
2. Look at any file that includes `<string>` or uses `std::`.

**Actual**
`'string' file not found` on the include, `No type named 'size_t' in namespace
'std'`, `No member named 'chrono' in namespace 'std'`, and the same for every
other standard header. Project headers (`anvil/git.hpp`) resolved fine.

**Root cause**
clangd discovers GCC's C++ headers by executing the compiler named in the
compile command, and it only does that for drivers matching `--query-driver`.
Anvil intended to pass that flag automatically, extracting the compiler path
from the compile database, and two defects stopped it:

1. `/usr/bin/c++` is a symlink. Canonicalising it yields
   `/usr/bin/x86_64-linux-gnu-g++-15`, and `is_compiler_name()` only accepted
   `g++[-version]`, so the triplet-prefixed name was rejected and **no driver
   was passed at all**. A compile database naming `c++` without a path was
   dropped for a different reason: only absolute paths were considered.
2. Even once a driver is passed, clangd compares `--query-driver` against the
   driver **as clangd resolves it through PATH**, without following symlinks.
   Passing the canonicalised target does not match, so the driver is never
   queried.

With no system include paths, clangd falls back to its built-in heuristics.
clangd 18 predates GCC 15 and does not recognise its installation, so
libstdc++ was never added to the search path.

**Resolution (0.0.4-3)**
- `is_compiler_name()` accepts an optional target triplet before the compiler
  and version (`x86_64-linux-gnu-g++-15`, `aarch64-linux-gnu-gcc`,
  `x86_64-w64-mingw32-g++`).
- A bare compiler name in the database (`c++`, `cc`) is resolved through the
  core's fixed PATH; a relative path with a directory component never is,
  because that is project-controlled.
- The pattern handed to clangd is the PATH-resolved textual path, which is what
  clangd matches; validation (compiler-name check, executable bit) follows
  symlinks to the real target.
- Automatically extracted drivers must resolve into a system directory
  (`/bin`, `/usr/bin`, `/usr/local/bin`, `/usr/lib`). The database is project
  content and clangd executes what it names, so a project cannot point Anvil at
  an arbitrary executable. A compiler elsewhere is still usable through the
  explicit `lsp.queryDriver` setting.
- The clangd end-to-end gate now asserts that a standard header resolves and
  fails on any `file not found` diagnostic. It also collects diagnostics until
  a non-empty set arrives, because clangd publishes an empty set on `didOpen`
  and the old gate could assert on that.

**Verification:** with the reporter's workspace (`~/ide_ws/Anvil-IDE`, 125
merged compile-database entries) diagnostics for `core/src/git.cpp` drop from
dozens of `std::` errors to one legitimate "included header is not used"
warning. The clangd gate now proves the same thing positively — hover over
`std::vector` in a standard-library-only probe file must return the type — and
it passed on **every** Ubuntu target with that target's own clangd: 10 on 20.04,
14 on 22.04, 18 on 24.04, 21 on 26.04. 102/102 unit tests, including the triplet
names, the bare-name resolution and the trusted-directory rule. Both Astra
userlands still reach `SMOKE_OK`; they ship no clangd, and an older one installed
by hand is protected from an unsupported `--query-driver` by the capability
probe. The shipped Astra cores (spdlog compiled in, so they run anywhere) also
pass the standard-library probe directly, and the shipped Ubuntu 26.04 core
passes it against clangd 18 — the exact reporter configuration.

---

### BUG-019 — "WebKitWebProcess crashed" after closing the window

- Status: FIXED (0.0.4-4)
- Severity: P1 for the user experience (a system crash dialog after every
  close on some drivers), P2 in impact (nothing is lost; the editor closes)
- Area: packaging (AppArmor scope), shell (shutdown ordering)
- Found in: 0.0.4-3, by the owner on Ubuntu 26.04 with an NVIDIA GPU
- Environment: Ubuntu 26.04, WebKitGTK 2.52, NVIDIA driver 595.112.07,
  Wayland session

**Steps to reproduce (owner's report)**
1. Install 0.0.4-3, open a project, use the editor for a while.
2. Close the window.
3. GNOME shows "Извините, приложение WebKitWebProcess внезапно завершилось".

**Evidence**
The apport report in `/var/crash` records `Signal: 11` (SIGSEGV) in
`WebKitWebProcess`, with the backtrace:

```
#0 unlink_chunk (...) at ./malloc/malloc.c:1600
#4 ??? () at /usr/lib/x86_64-linux-gnu/libEGL.so.1
#5 _dl_call_fini (...)
#6 _dl_fini (...)
#7 __run_exit_handlers (status=0, ...)
#8 __exit (status=0)
```

So the web process exited **normally** (status 0) and crashed inside a graphics
driver destructor while the heap was already being torn down. The report also
records `ProcAttrCurrent: anvil (unconfined)` and maps `libEGL_nvidia.so` and
`libEGL_mesa.so`.

**Root cause — two defects that compound**

1. **The AppArmor profile confined the shell.** It was written to grant
   `userns` to `anvil-core` so clangd can start under bubblewrap, but it
   attached to `/usr/bin/anvil` as well. AppArmor passes the label to every
   child, so the entire WebKit process tree — including WebKitWebProcess — ran
   under `anvil` instead of its own bwrap stacking. A one-line permission for
   one helper ended up wrapping the whole GUI stack.
2. **The shell quit before WebKit tore down.** `g_application_quit()` was
   called from inside the window's `destroy` handler, which runs *before* GTK
   finalizes the window's children. The WebKitWebView was never finalized and
   the web process was left to notice a dead IPC channel and run its own
   `exit()` — which is exactly the path that crashed in the driver's
   destructor. The smoke/screenshot paths did the same.

**Resolution (0.0.4-4)**
- The profile attaches to `/usr/lib/anvil/anvil-core` and nothing else. The
  shell stays unconfined like any other desktop application; executing the core
  from an unconfined parent attaches the profile to the one process that needs
  `userns`. `stage-deb.sh`, `verify-deb.sh` and `smoke-deb.sh` now reject a
  package whose profile attaches to any other path.
- `postinst` and `prerm` remove the stale `anvil` and `anvil-git-credential`
  profiles that 0.0.4-3 loaded (a loaded profile outlives the file that
  defined it), then load the narrowed one.
- Shutdown destroys the WebKitWebView explicitly, terminates its web process
  through `webkit_web_view_terminate_web_process` (resolved with `dlsym`,
  because WebKitGTK 2.18 may not export it), and leaves the main loop on a
  300 ms timer instead of quitting inside the destroy handler. The web process
  is gone before the UI process exits; measured with `/proc/<pid>/exe`
  polling.
- `--e2e-quit-after MS` was added so the real close path can be exercised by
  a test.

**What is verified and what is not.** The ordering fix is verified: after it,
the WebKitWebProcess disappears before the shell process exits, and the crash
path (process exit inside the driver destructor) is no longer reachable through
our shutdown. The AppArmor scope fix is verified structurally — the profile
parses, attaches only to `anvil-core`, and the gates reject anything else — but
the SIGSEGV itself could not be reproduced in this environment (headless, no
Wayland compositor with a real NVIDIA scanout), so the claim that confining the
shell caused it rests on the crash report's `ProcAttrCurrent: anvil` plus the
correlation that the crash stopped once the profile was unloaded. A confirmation
from the owner on the real desktop is the remaining evidence.

---

### BUG-020 — rename accepted a name that is not an identifier

- Status: FIXED (0.0.4)
- Severity: P2 (the user gets an uncompilable tree instead of a refusal)
- Area: core (LSP rename)
- Found in: 0.0.4, by `scripts/test-nav-clangd.sh` running against clangd 11 on
  Astra Linux 1.7
- Environment: Astra Linux 1.7 ships clangd 11; newer versions were already
  covered by clangd's own validation

**Steps to reproduce**
1. Put the caret on `Engine` in a C++ file.
2. Rename to `1not-an-identifier`.

**Actual**
On clangd 18 the server refuses and nothing changes. On clangd 11 the rename is
accepted and applied, leaving files that no longer compile.

**Root cause**
Identifier validation of the new name was delegated entirely to the language
server. clangd gained that check in a later release; the version shipped on
Astra 1.7 does not have it.

**Resolution (0.0.4)**
`Manager::rename` validates the target itself — an identifier starts with a
letter, an underscore or a non-ASCII byte, and continues with those plus digits.
The check runs for both `lsp/rename` and `lsp/renamePreview`, so the behaviour is
identical on every supported system and the message says what is wrong instead
of the tree silently breaking.

---

### BUG-021 — the watcher test could deadlock and stall a CI job for six hours

- Status: FIXED (0.0.4)
- Severity: P1 for CI (the release matrix never finished), no product impact
- Area: tests
- Found in: 0.0.4, on the first CI run against `main`
- Environment: Ubuntu 20.04 job, inotify, any machine where a second event
  arrives during the assertion

**Symptom**
Run `47925390909`: seven of eight jobs green, `Ubuntu 20.04` still running
after six hours and then cancelled by GitHub. The log stops inside
`Watcher.ReportsCreatedFile`, after 101 of 102 tests passed.

**Root cause**
The test took its `std::mutex` and held it while calling `watcher.stop()`,
after checking the captured event. `Watcher::stop()` joins the watch thread,
and that thread's sink takes the same mutex. If a second inotify event (a
close-write, an attribute change) arrived in that window, the sink blocked on
the mutex the test was holding while waiting for the thread to join — a
classic deadlock. It was timing-dependent, which is why it passed locally and
on the other four targets.

**Resolution**
The lock now covers only the assertions and is released before `stop()`.
Independently, `gtest_discover_tests` gives every test a hard `TIMEOUT` of
`ANVIL_TEST_TIMEOUT` seconds (120 by default), verified by building with
`-DANVIL_TEST_TIMEOUT=1` and watching a slow test fail as `(Timeout)` instead
of hanging. A hang now costs two minutes, not a job.

---

### BUG-022 — the startup watchdog could end a user's session

- Status: FIXED (0.0.4)
- Severity: P1 on slow hardware (the window closes by itself), P2 overall
- Area: shell (startup watchdog)
- Found in: 0.0.4, by the CI run on the release commit
- Environment: Astra Linux 1.7 job on a shared CI runner; in principle any
  machine slower than 30 s to first paint (WebKitGTK 2.18 on Astra 2.12, cold
  disk, loaded CPU)

**Symptom**
Run `48004450041`: `Astra Linux 1.7` failed at the UI gate with `SMOKE_TIMEOUT`
— "the page loaded but never reported ready". The same gate had passed on the
previous commit, so it is timing, not a regression.

**Root cause**
The 30-second startup watchdog was armed on **every** launch, including a
normal one. It exists so a broken UI fails a test instead of hanging it, but a
plain `anvil ~/project` on a slow machine would print `SMOKE_TIMEOUT` and exit
with code 1 — the IDE closing itself while the user waited.

**Resolution**
- The budget is configurable: `ANVIL_STARTUP_TIMEOUT_SECONDS`, default 30, and
  is reported in the message.
- In a normal launch the watchdog now warns on stderr and disarms instead of
  quitting. Only the test modes (smoke, e2e, screenshot) fail on timeout,
  because there the handshake is exactly what is being measured.
- `scripts/check-ui-runs.sh` sets the budget to 180 s and bounds the step at
  240 s, so a cold CI runner is measured rather than mistaken for a defect.

---

### BUG-023 — clangd still reports Eigen and standard headers as not found

- Status: NEW
- Severity: P1
- Area: lsp
- Found in: 0.0.4 (owner report, 2026-12-08)
- Environment: owner desktop; a CMake project configured with
  `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`; Eigen and the C++ standard library are
  installed on the system

**Steps to reproduce**
1. Configure a C++ project with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`.
2. Open the workspace (or the project directory) in Anvil and open a file that
   contains `#include <Eigen/Dense>`.
3. Use a standard-library name such as
   `std::numeric_limits<double>::quiet_NaN()`.

**Expected**
clangd receives a usable compile database, resolves `Eigen/Dense`, and resolves
standard-library names such as `std::numeric_limits` without editor errors.

**Actual**
The owner reports unresolved includes and unresolved standard symbols “all
over”, including `Eigen/Dense` and `std::numeric_limits<double>::quiet_NaN()`,
despite the exported compile database. The owner describes this as a recurrence
of previously fixed include-resolution bugs.

**Evidence**
- Owner report, 2026-12-08. Not yet reproduced by an AI session.
- Needed from the affected machine: `~/.config/anvil/logs/anvil-core.log` lines
  around `compile database`, the resolved `compile_commands.json` path and size,
  `clangd --check` output for one affected file, the effective
  `lsp.queryDriver`, and whether the project or its dependencies live under a
  path the sandbox can mount read-only.

**Notes**
- Related: BUG-001 (database merge, size limit, pass-through) and BUG-018
  (standard headers). A regression here is a release blocker for 0.0.4.1.
- Suspects: compile-database discovery after the 0.0.4 workspace changes; a
  `query-driver` that points at a compiler the sandbox cannot execute; include
  roots that are not mounted; a stale `compile_commands.json` with absolute
  paths from another machine; or the Eigen include root outside the automatic
  safe prefixes.
- Acceptance: a regression test in `scripts/test-clangd.sh` proves that
  `Eigen/Dense` and a standard-library symbol resolve in a project with an
  exported compile database, on a supported target, without weakening §2.1.4.

---

### BUG-024 — a workspace containing several Git repositories shows none

- Status: NEW
- Severity: P2 (core Git workflow broken; workaround: open each repository root)
- Area: git, explorer
- Found in: 0.0.4 (owner report, 2026-12-08)
- Environment: owner desktop; a directory such as `/src` contains two
  independent Git repositories as direct children

**Steps to reproduce**
1. Run `anvil /src`, where `/src/repo-a/.git` and `/src/repo-b/.git` exist.
2. Open the Git panel and the explorer.

**Expected**
Anvil discovers every Git repository inside the opened workspace (bounded scan),
shows them as separate repositories, and reports status for the files of each.

**Actual**
No repository is detected; the panel behaves as if `/src` contains no Git
repository.

**Evidence**
- Owner report, 2026-12-08.
- Code evidence: `core/src/git.cpp` only checks `<workspace>/.git` and never
  discovers nested repositories.
- The 0.0.4 release notes documented this as a limitation (“the workspace must
  be the repository root”); the owner now promotes it to a required fix.

**Notes**
- Design constraints: scan only inside the workspace jail; bound depth and
  count; skip symlinks and `.git` internals; map a UI path to its owning
  repository; keep `git/status` per repository; invalidate only the affected
  repository on watcher events; never run Git outside the jail.
- Define a policy for a repository nested inside another repository (Git sees
  it as an embedded repository). List it separately or reject it explicitly;
  do not silently fold it into the parent.
- Acceptance: with `/src` containing two repositories, the panel lists both and
  stage/commit/history work per repository; tests cover zero, one, two, nested,
  and symlinked cases; the scan is bounded and does not follow symlinks.

---

### BUG-025 — no Git change markers in the editor, and a changed file cannot be opened as a diff by clicking it

- Status: NEW
- Severity: P2 (the owner cannot review changes from the editor; a separate diff action exists but is not discoverable)
- Area: editor, git
- Found in: 0.0.4 (owner report, 2026-12-08)
- Environment: owner desktop; a tracked C++ project with unstaged modifications

**Steps to reproduce**
1. Open a tracked file and add, delete, and modify lines.
2. Look at the gutter, the overview ruler, and the line backgrounds.
3. Open the Git panel and click a changed file.

**Expected**
- Added, modified, and deleted lines are marked in the open editor (gutter and
  overview ruler, plus a readable line background that works in all six
  themes).
- Clicking a changed file in the Git panel opens a real diff against the index
  or `HEAD`; hunk- and line-level staging and discarding remain available from
  that view.

**Actual**
- The editor shows no Git change indicators at all.
- The main row click opens the file in the editor; the diff is hidden behind a
  separate, non-obvious action icon.

**Evidence**
- Owner report, 2026-12-08.
- Code evidence: `apps/desktop/src/features/MonacoEditor.tsx` has no Git
  decoration wiring; `ScmPanel.tsx` wires `onOpen` to open the file and
  `onDiff` to a secondary action. The core already exposes `git/fileDiff` and
  `git/fileContent`.

**Notes**
- The diff must refresh on save, on watcher events, and after stage/unstage/
  commit/discard; do not spawn Git per keystroke (debounce and reuse status).
- Large files and generated files need a bound; show an honest message instead
  of blocking the editor.
- Acceptance: a UI test on modified, added, deleted, and renamed files shows
  correct markers and a correct diff; clicking a changed file opens the diff;
  markers clear after commit or discard; all six themes pass the contrast gate
  with the new decorations.

---

### BUG-026 — `anvil .` keeps the terminal occupied until the IDE exits

- Status: NEW
- Severity: P2 (daily-use friction; workaround: append `&` manually)
- Area: shell
- Found in: 0.0.4 (owner report, 2026-12-08)
- Environment: owner desktop; launched from an interactive terminal

**Steps to reproduce**
1. Run `anvil .` in a terminal.
2. Try to type the next command while the IDE is open.

**Expected**
The launcher returns the prompt immediately, the IDE keeps running detached,
and `anvil --foreground .` is available for debugging and for the smoke/E2E
modes.

**Actual**
The shell process stays in the foreground and owns the terminal until the IDE
exits.

**Evidence**
- Owner report, 2026-12-08.
- The installed `anvil` binary is the GTK shell itself; there is no launcher or
  detach step.

**Notes**
- Implementation options: detach inside the C++ shell with `setsid`/double fork
  and redirect stdio to the application log, or install a fixed-argv launcher
  script that starts the real binary and returns. A script must not use shell
  interpolation or user-controlled arguments in a command string.
- Preserve `--version`, `--help`, `--self-test`, smoke, E2E, and screenshot
  semantics. Those modes must stay in the foreground so CI can observe exit
  codes and logs.
- A detached process must not inherit the terminal; closing the terminal must
  not kill the IDE. Report a startup failure before detaching with a non-zero
  exit code.
- Acceptance: `time anvil .` returns in under one second while the IDE stays
  alive; `anvil --foreground .` blocks; no zombie process; closing the terminal
  does not terminate the IDE; the smoke/E2E gates are unchanged.

---

## 9. Improvements

<!-- BEGIN OWNER IMPROVEMENTS -->
<!-- Add one block per improvement. Keep IDs stable. Owner may write in Russian. -->
<!-- END OWNER IMPROVEMENTS -->

**Status vocabulary:** `NEW`, `TRIAGED`, `PLANNED (version)`, `IN_PROGRESS`,
`DONE (version)`, `DEFERRED (version)`, `REJECTED`.

Every improvement must state: goal, in-scope, out-of-scope, UX, technical
approach, security constraints, acceptance criteria, verification.

---

### IMP-001 — Russian UI localization

- **Status:** DONE (0.0.2)
- **Priority:** high
- **Area:** UI + shell + settings
- **Why:** the owner and a significant part of the target audience work in
  Russian; English-only UI slows daily use.

- **Entry points:** `core/src/settings.cpp` (`is_known_key`, `reset_defaults`,
  `validate_assignment`), `core/src/ipc/validate.cpp` (`parse_settings_set`),
  `shell/src/main.cpp` (`Json boot`, `handle_shell_message`, argument parsing),
  `apps/desktop/src/bootstrap.ts` (`BootInfo`),
  `apps/desktop/src/stores/settings.ts` (`Settings`, `defaultSettings`), new
  `apps/desktop/src/i18n/`, and every component under
  `apps/desktop/src/layout/` and `apps/desktop/src/features/`, plus
  `apps/desktop/src/commands.ts` and `apps/desktop/src/actions.ts`.

**Goal:** a fully translated Russian interface with a language switcher and
persisted choice, without translating technical diagnostics.

**In scope**
- Typed message dictionaries (`en`, `ru`) bundled into the UI; no runtime
  downloads and no project-provided translations.
- A `t(key, params)` helper and a React hook/context for the current locale.
- Settings → Appearance → Display language: `Automatic (system)`, `English`,
  `Русский`. Persist as `ui.language` ∈ `auto | en | ru`.
- System locale detection: the shell passes the normalized `LC_ALL` /
  `LC_MESSAGES` / `LANG` value in `window.__ANVIL_BOOT__`; `auto` resolves to
  `ru` for `ru*`, otherwise `en`.
- Switching applies immediately without restart; update `<html lang>`.
- Translate all UI chrome: menus, activity bar, explorer, search, SCM, AI
  panel, welcome, tabs context, panels, status bar, palette, quick open,
  settings, about, security, run configuration, references, prompts, confirms,
  toasts, error mapping, empty states, phase notices.
- Pluralization for counts (files, references, problems) and locale-aware
  date/time via `Intl`.
- Keep keyboard shortcut labels and product/CLI names unchanged.

**Out of scope**
- Translating clangd/compiler diagnostics, log files, `--help`, or developer
  documentation. Technical output stays in the tool's language.
- Native GTK dialog button labels: they follow the system locale, not the app
  setting. Document this.
- Additional languages beyond `en` and `ru` (structure must allow them).
- Translating the master prompt.

**Technical approach**
- Create `apps/desktop/src/i18n/` with `en.ts`, `ru.ts`, and `index.ts`
  (typed keys; compile-time completeness check by
  `satisfies Record<MessageKey, string>`).
- `useI18n()` reads `ui.language` from the settings store and boot locale.
- Replace hardcoded strings component by component; add a test/lint that fails
  on obvious untranslated JSX text in `layout/` and `features/` (allowlist for
  product names and shortcuts).
- Core: add `ui.language` to `Settings` and to `parse_settings_set` validation
  (`auto|en|ru`). Shell: add `--lang` and `ANVIL_LANG` override for tests,
  pass `locale` in boot info.
- Accessibility: set `document.documentElement.lang`; verify screen-reader
  labels are translated.

**Security constraints**
- Dictionaries are compiled into the bundle; no filesystem or network loading.
- No translated string may be inserted via `innerHTML`; React text nodes only.
- Locale values are validated before persistence and before use.

**Acceptance criteria**
1. Switching `en → ru → auto` changes every visible string without restart.
2. Choice persists in `settings.json` and survives restart.
3. `auto` follows the system locale (`ru_RU.UTF-8` → Russian).
4. No untranslated UI string remains (manual sweep + automated check).
5. Long Russian strings do not clip or overlap at 1280×800 and 1920×1080.
6. Diagnostics and logs remain in their original language.
7. `npm run typecheck`, `npm run build`, core tests pass.
8. E2E screenshots: welcome, editor, problems, settings in both languages.

**Verification**
`npm run typecheck && npm run build`; `./scripts/test.sh`; E2E screenshots;
manual sweep of every panel with the language set to Russian.

**Delivered evidence (0.0.2):**
- `apps/desktop/src/i18n/{en,ru,index}.tsx`: typed dictionaries,
  `satisfies Record<MessageKey, string>`, pluralization, `Intl` dates.
- `ui.language` is validated in `core/src/settings.cpp` and
  `core/src/ipc/validate.cpp` (tests in `test_settings.cpp` /
  `test_validate.cpp`); the shell passes normalized `LC_ALL`/`LC_MESSAGES`/
  `LANG` plus `--lang`/`ANVIL_LANG` overrides in boot info.
- `npm run check:i18n` finds no literal untranslated JSX text or attributes;
  screenshots: `docs/screenshots/0.0.2/{ru-light-editor,ru-light-settings,
  en-dark-settings,ru-light-large-font,ru-auto-dark-editor}.png`; the last one
  verifies `ui.language: auto` with `ANVIL_LANG=ru_RU.UTF-8`.
- `./scripts/test.sh`: 71/71; `npm run typecheck && npm run build`: pass.

**Open questions**
- Should `auto` also consult `LANGUAGE`? (Proposal: yes, after `LC_ALL`.)
- Should the language switcher also appear in the command palette?
  (Proposal: yes, two commands.)

---

### IMP-002 — Theme selection in Settings

- **Status:** DONE (0.0.2)
- **Priority:** high
- **Area:** UI (appearance), settings
- **Why:** the dark-only palette is a blocker for users in bright environments
  and for accessibility needs.

- **Entry points:** `apps/desktop/src/styles.css` (`:root` tokens),
  `apps/desktop/src/editor/theme.ts` (`ensureTheme`, `editorOptions`,
  `applyEditorOptions`), new `apps/desktop/src/theme/apply.ts`,
  `apps/desktop/src/stores/settings.ts`,
  `apps/desktop/src/layout/Modals.tsx` (Settings sections),
  `core/src/settings.cpp` and `core/src/ipc/validate.cpp` for `ui.theme`.

**Goal:** a Settings → Appearance tab with a theme picker, live switching, and
persistence.

**In scope**
- Themes: **Anvil Dark** (current, default), **Anvil Light**, **Anvil High
  Contrast** (dark background, stronger borders, AA+).
- `ui.theme` ∈ `auto | dark | light | high-contrast`; `auto` follows
  `prefers-color-scheme`.
- All existing CSS tokens become theme-scoped (`:root[data-theme="light"]`,
  etc.); no component-level hardcoded colors.
- Monaco theme variants registered for each app theme; switching updates the
  editor without recreating models.
- Apply the persisted theme before first paint (boot info or an inline
  pre-render script) to avoid a flash.
- Preview cards in Settings with a small swatch of background/foreground/accent.

**Out of scope**
- User-defined theme files, per-language themes, marketplace themes.
- Light theme for embedded terminals (no terminal yet).

**Technical approach**
- Extend `Settings` with `ui.theme` and validation.
- `theme/apply.ts`: sets `data-theme` on `<html>`, updates Monaco theme, updates
  `color-scheme`.
- Keep the existing Anvil dark palette values unchanged for the dark theme.
- Add a contrast checker script/test for token pairs used for text.

**Security constraints**
- Theme ID is an allowlisted enum; never interpolate CSS from user input.
- No remote fonts or images in themes.

**Acceptance criteria**
1. Each theme applies instantly across shell chrome, panels, modals, palette,
   editor, and status bar.
2. Choice persists and is restored before the first frame.
3. Text/background pairs meet WCAG AA in every theme.
4. Monaco decorations, diagnostics, selections, and suggest widget remain
   legible in light mode.
5. Screenshots for all three themes at 1920×1080.

**Verification**
Typecheck/build, E2E screenshots per theme, manual contrast check.

**Delivered evidence (0.0.2):**
- `ui.theme` (`auto|dark|light|high-contrast`) validated in core + IPC;
  `theme/apply.ts` resolves `auto`, sets `data-theme` and `color-scheme`;
  boot info applies the persisted theme before the first frame.
- CSS tokens are theme-scoped; Monaco registers `anvil-dark`, `anvil-light`,
  and `anvil-high-contrast`.
- `npm run check:contrast` passes 4.5:1 for the three themes shipped with
  IMP-002 (IMP-007 added three more, checked by the same gate); 1920×1080
  screenshots: `docs/screenshots/0.0.2/{ru-light-editor,
  ru-high-contrast-editor,en-dark-welcome}.png`.

---

### IMP-003 — Codewhale agent in the AI assistant

- **Status:** PLANNED (0.0.6)
- **Priority:** high — first item of 0.0.6
- **Area:** UI AI panel, core process management, security, settings
- **Why:** the owner uses Codewhale and wants in-IDE assistance. The owner
  delegated the transport choice and asked for a real agent, not a read-only
  chat box, with an explicit access switch.

**Goal:** a working Codewhale agent inside Anvil that can use its own tools,
with the user in control of how much autonomy it has.

**Transport decision (owner delegated, 2026-12-04):**
`codewhale exec --output-format stream-json` is the MVP (0.0.6). It uses fixed
argv, the workspace as cwd, a minimal environment, and streams parsed events
into the panel. It sits behind an `AgentProvider` interface so other agents can
be added later without changing the UI. `codewhale mcp-server` over stdio with
an approval bridge is the follow-up transport, not a 0.0.6 requirement.

**Access modes (IMP-013):** a visible switch in the panel and status bar.
- `ask` (default) — every tool call or file modification the agent proposes is
  shown with its exact argv/paths and must be approved. Approval can be
  one-shot or "for the rest of this session".
- `auto` — the agent runs its own tools without per-call prompts inside the
  workspace; destructive operations (delete, overwrite outside the current
  file, `git` writes, spawning shells) still require approval.
- `full access` — the agent runs its tools without prompts. Hard limits remain:
  the workspace path jail, no secret files, no writes to `~/.config/anvil`, no
  changes to Anvil settings, and every action is audited. Outside the workspace
  the agent cannot act at all.

The mode is a setting (`ai.accessMode`), validated in core, shown in the UI, and
never silently raised. Switching down takes effect immediately and cancels
pending approvals.

**In scope**
- AI panel: message list, streaming Markdown/code output, stop, clear, context
  chips (active file, selection, `@file`), and a total context size.
- One-time consent per workspace naming the executable, the workspace, the
  provider, and the fact that source excerpts and tool calls leave the machine.
- Process lifecycle, timeout, cancellation, stderr to the output panel, secret
  redaction, and one audit event per prompt and per tool call (metadata only).
- Error states: binary missing, not authenticated, unreachable provider,
  rate-limited, cancelled, tool denied.

**Out of scope (0.0.6)**
- Other providers (OpenAI/Anthropic/Ollama) and other agent binaries; the
  interface must allow them, the implementation does not include them.
- Repository-wide context crawling and telemetry.
- Automatic edits outside the workspace or to Anvil's own configuration.

**Security constraints**
- Codewhale owns its credentials; Anvil never reads, stores, or forwards API
  keys.
- The child runs with argv, `no_new_privs`, a defined sandbox profile, and a
  minimal environment; network only while the feature is enabled.
- Hard denylist regardless of access mode: `.env`, private keys, `~/.ssh`,
  `~/.gnupg`, keyrings, `~/.config/anvil`.
- Every prompt, tool call, approval, and denial is audited with metadata only.
- No automatic file writes without an explicit mode and a visible indicator.

**Acceptance criteria**
1. With `codewhale` installed and authenticated, the user enables the panel,
   attaches a selection, asks a question, and sees a streamed answer.
2. Stop cancels the child and leaves the panel usable.
3. The access switch changes behaviour: `ask` blocks on approvals, `auto` runs
   non-destructive tools, `full access` runs all tools; each mode is visible.
4. A denied tool call is reported to the user and to the audit log.
5. With the feature disabled (default), no child process and no network.
6. The `.deb` does not depend on Codewhale (Suggests only).

**Verification**
Fake Codewhale executable with a stream-json fixture in core tests; manual E2E
with the real binary; screenshots of consent, streaming, approval, and each
access mode.

**Open question for the owner (non-blocking):** should `full access` also allow
writes outside the workspace when the agent asks for a specific path? Current
design says no; the workspace jail is absolute.

### IMP-004 — Font selection

- **Status:** DONE (0.0.2)
- **Priority:** medium
- **Area:** UI (appearance), settings, shell
- **Why:** developers have strong font preferences; the current hardcoded stack
  ignores installed fonts such as JetBrains Mono or Fira Code.

- **Entry points:** `shell/src/main.cpp` (`handle_shell_message`, add the
  `shell/listFonts` method), `apps/desktop/src/styles.css` (`--font-ui`,
  `--font-code`), `apps/desktop/src/editor/theme.ts` (`editorOptions`),
  `apps/desktop/src/stores/settings.ts` and
  `apps/desktop/src/layout/Modals.tsx`,
  `core/src/settings.cpp` and `core/src/ipc/validate.cpp` for the new keys.

**Goal:** choose UI and editor fonts and sizes in Settings, with live preview,
persistence, and safe fallbacks.

**In scope**
- Settings → Appearance:
  - UI font family + size (11–18 px).
  - Editor font family + size (10–32 px, existing `editor.fontSize`).
  - Editor line height (compact/normal/relaxed) — optional.
  - Ligatures toggle (`editor.fontLigatures`).
- Font family picker lists installed fonts from fontconfig (`fc-list`), with a
  free-text field for a family name; monospace fonts are marked.
- Shell method `shell/listFonts` returns `{family, monospace}` entries from
  fontconfig; no network, no file access outside fontconfig.
- CSS variables `--font-ui`, `--font-code`; Monaco options updated live.
- Fallback chain always ends with a system font; missing font falls back
  silently with a toast.
- Persist `ui.fontFamily`, `ui.fontSize`, `editor.fontFamily`,
  `editor.fontLigatures`, `editor.lineHeight`.

**Out of scope**
- Bundling fonts (licensing/size), per-language fonts, font smoothing controls.

**Technical approach**
- Shell: enumerate fontconfig with `FcFontList` or `fc-list` via argv (prefer
  the library to avoid parsing). Bound the list (e.g., 300 families) and cache.
- UI: validated CSS custom properties; never build a style string from raw
  input. Validate family names against a conservative pattern and length.
- Monaco: `updateOptions({ fontFamily, fontSize, fontLigatures, lineHeight })`.
- Persist through `settings/set` (core validation) and restore on boot.

**Security constraints**
- Font family input is data, not CSS: reject `;`, `{`, `}`, `<`, `>`, quotes,
  newlines, and control characters; cap length at 128.
- No remote font loading; CSP already blocks it.
- `fc-list`/fontconfig is read-only.

**Acceptance criteria**
1. Selecting an installed font changes UI/editor immediately and persists.
2. Invalid or missing family falls back safely and shows a warning.
3. Sizes are clamped to their documented ranges.
4. Ligatures toggle affects the editor only.
5. Layout remains intact at 1280×800 with the largest allowed UI font.
6. No CSS injection is possible through the font field (unit tests).
7. Screenshots: default, JetBrains Mono/Fira Code if installed, large UI font.

**Verification**
Typecheck/build; unit tests for family validation; E2E screenshots; manual
font switch.

**Delivered evidence (0.0.2):**
- Settings → Appearance exposes UI/editor families, UI size (11–18), editor
  size, line height, and ligatures. `theme/fonts.ts` applies validated values
  through CSS variables; Monaco updates live.
- `shell/listFonts` enumerates fontconfig families (bounded at 300) and marks
  monospace fonts; no network or project access.
- Family validation is shared by `settings.cpp` and `validate.cpp` and covered
  in `test_settings.cpp` / `test_validate.cpp` (injection attempts rejected).
- Screenshot at UI font 18 px and 1280×800:
  `docs/screenshots/0.0.2/ru-light-large-font.png`; panel tabs wrap and the
  status bar caps chrome text so nothing clips.

---

### IMP-005 — Environment profiles from shell setup scripts

- **Status:** REJECTED (owner decision, 2026-12-04)
- **Priority:** dropped
- **Area:** —
- **Why it was proposed:** sourced `setup.bash` files add include and library
  paths that a compile database may not record.

**Decision:** rejected. Anvil is a general-purpose C/C++ IDE; it is not built
around any single ecosystem, and no ROS-specific work is in scope. Capturing an
arbitrary shell environment would mean executing project-adjacent scripts, which
adds attack surface for a case the generic compile-database resolution in
IMP-006 already covers.

**What replaces it:** IMP-006 resolves includes from `compile_commands.json`,
mounts safe include roots read-only, and accepts extra roots through
`lsp.includePaths`. A project that needs unusual paths records them in its
compile database or in that setting. If a future generic need for environment
capture appears, it must be proposed as a new improvement with its own threat
model, not as an ecosystem-specific one.

### IMP-006 — Automatic dependency and include resolution

- **Status:** DONE (0.0.2)
- **Priority:** highest (owner request: "be better than VS Code")
- **Area:** LSP manager, environment discovery, sandbox, settings, UI
- **Why:** clangd inside the sandbox only saw `/usr`, the workspace, and its
  private cache. A project whose dependencies live in `/opt`, `/usr/local`, or a
  user folder such as `~/deps` reported `'header' file not found` even though
  `compile_commands.json` named the include directory. VS Code requires manual
  `includePath` edits in this situation; Anvil must resolve it on its own.

**Goal:** a C/C++ project builds its intelligence without the user configuring
include paths by hand, while the sandbox keeps protecting secrets and the
workspace jail.

**In scope**
- Discover every `compile_commands.json` in the workspace root, `build/`,
  `out/`, `.build/`, `cmake-build-*`, `build-<name>`, and a
  `build/<package>/` layout used by multi-package builds; merge into one cache
  copy with absolute
  `directory`/`file` values; pass it via `--compile-commands-dir`.
- Extract include roots from `-I`, `-isystem`, `-iquote`, `-idirafter`, and
  `--include-directory` arguments, resolving relative paths against the entry's
  directory. Bound the list (32 roots, 8 MiB database, 20k entries).
- Mount roots read-only in the clangd sandbox automatically when they are under
  `/usr/local`, `/opt`, or a non-sensitive directory under `$HOME` (deps,
  SDKs, sibling checkouts, multi-package `install/` trees).
- Never mount or suggest sensitive paths: `.ssh`, `.gnupg`, `.aws`, `.azure`,
  `.kube`, `.config`, `.password-store`, `.pki`, browser profiles, `.docker`,
  `.npm`, `.netrc`, credential/keyring directories.
- Roots outside those prefixes (for example `/srv`, `/data`, a temporary build
  tree) produce a banner with one click to allow the exact directory; the
  choice is persisted in `lsp.includePaths`.
- `--query-driver` is passed for the compiler recorded in the compile database
  so clangd can extract GCC/Clang built-in include paths inside the sandbox.
- The merged database and clangd's background index live in the writable
  private cache, never in the read-only workspace.

**Out of scope**
- Running `cmake` or package managers to generate a compile database
  (Phase 3).
- Network or writable access for language servers.

**Security constraints**
- Include roots are read-only binds; writable paths never change.
- Project data cannot expose secrets: sensitive components are rejected in the
  discovery policy and re-validated in the sandbox.
- `/etc`, `/root`, `/proc`, `/sys`, `/dev`, `/run`, `/boot` are reserved trees
  and cannot be mounted even through explicit settings.
- Every mount decision is written to the audit log
  (`sandbox.include_roots`, `sandbox.include_root_denied`,
  `environment.sensitive_include_ignored`).

**Acceptance criteria**
1. A project with `-isystem $HOME/deps/include` in `compile_commands.json` gets
   hover, completion, and diagnostics with no settings change.
2. A project whose dependency lives in `/opt` resolves through the normal
   `/opt` mount; `/usr/local` behaves the same.
3. A dependency outside those prefixes shows a banner; one click mounts it and
   restarts clangd; the choice survives a restart.
4. `-i$HOME/.ssh/...` is never mounted, never suggested, and diagnostics stay
   unresolved; the audit log records the refusal.
5. Genuine C++ errors are still reported (include resolution does not mask
   them).
6. Relative `-I` paths are resolved against the compile command directory.
7. No background-index errors appear for a read-only workspace.
8. `./scripts/test.sh` covers discovery, classification, refusal, and mounts.

**Verification**
Unit tests (`test_environment.cpp`, `test_sandbox.cpp`), raw clangd
comparison, live JSON-RPC runs against the dev and packaged cores, and UI
screenshots.

**Delivered evidence (0.0.2)**
- `core/src/environment.cpp` + `core/include/anvil/environment.hpp`: database
  discovery/merge, include extraction, policy classification, query drivers.
- `core/src/security/sandbox.cpp`: read-only include binds validated by the
  shared policy; audit events.
- `core/src/lsp/manager.cpp`: merged database, `--query-driver`, include roots
  in `SandboxSpec`, `lsp:unresolvedIncludes` event.
- Settings and IPC validation for `lsp.includePaths` (≤16 absolute paths) and
  `lsp.queryDriver` (compiler executable).
- UI: one-click banner (`App.tsx`), C/C++ settings fields and the new strings in
  `en`/`ru`.
- Reliability follow-up in 0.0.2~pre3 (BUG-001): databases up to 64 MiB and
  200k entries, single readable database passed through untouched, merge
  fallback when parsing fails, and `lsp.compileCommandsPath` for build
  directories outside the workspace.
- Verified: `$HOME` dependency resolves with zero settings; `/tmp` dependency
  produces the banner and resolves after approval; `~/.ssh` stays refused even
  when configured; a 14.85 MiB database resolves with zero settings; a
  package opened without its build tree resolves through
  `lsp.compileCommandsPath`; packaged core behaves the same.
- Screenshots: `docs/screenshots/0.0.2/auto-deps-resolved.png`,
  `pending-include-banner.png`, `settings-ccpp.png`.

---

### IMP-007 — Additional themes

- **Status:** DONE (0.0.2)
- **Area:** UI (appearance), settings
- **Why:** three themes covered the basics, but developers expect a wider
  palette choice; the owner asked for more themes.

**In scope:** Monokai, Dracula, and Nord alongside Dark, Light, High Contrast,
and `auto`. Each theme defines the full semantic token set, a matching Monaco
theme, and a preview swatch. Theme ids are allowlisted in core and IPC.

**Acceptance:** switching is instant and persists; Monaco follows; every theme
passes the WCAG AA contrast gate; screenshots exist.

**Evidence:** `styles.css` theme blocks, `editor/theme.ts` Monaco definitions,
`npm run check:contrast` reports six themes at 4.5:1, screenshot
`docs/screenshots/0.0.2/themes-picker.png`.

---

### IMP-008 — Font picker with per-family preview

- **Status:** DONE (0.0.2)
- **Area:** UI (appearance), settings
- **Why:** a free-text font field forced users to know exact family names. The
  owner asked for a dropdown where every family name is rendered in that
  family, like a type specimen.

**In scope:** a custom listbox (`components/FontPicker.tsx`) with a search
field, keyboard navigation, a "system default" entry, monospace tags, and each
name plus an `Aa 0123` sample drawn in that family. Used for both UI and editor
fonts. The native `<select>` was rejected because WebKit cannot style
individual options portably.

**Security:** family names remain validated data; the picker only emits names
already accepted by the shared validator. Missing families fall back safely.

**Evidence:** `docs/screenshots/0.0.2/font-picker.png`; typecheck, i18n gate,
and build pass.

---

### IMP-009 — Git panel

- **Status:** DONE (0.0.2)
- **Area:** core process management, UI SCM panel, security
- **Why:** the owner asked for real Git support instead of an AI connector in
  this release.

**In scope:** status (branch, ahead/behind, staged/unstaged/untracked),
stage/unstage per file and all, commit with a message, and a unified diff
viewer. New IPC: `git/status`, `git/diff`, `git/stage`, `git/unstage`,
`git/commit`.

**Security:** argv-only spawn of `/usr/bin/git` with a fixed minimal
environment. Hooks (`core.hooksPath=/dev/null`), fsmonitor, external diff,
textconv, pager, and commit signing are disabled. Repository clean/smudge
filters are replaced with a pass-through before staging; a repository that
defines a process filter is refused. Paths are workspace-relative and
validated. Every spawn is audited. No network operations are exposed.

**Out of scope:** branch switching, merge/rebase, rebase UI, push/pull, and a
side-by-side diff editor (0.0.4).

**Evidence:** `core/tests/test_git.cpp` covers status/stage/unstage/commit,
hook neutralisation, external-diff neutralisation, clean-filter neutralisation,
process-filter refusal, invalid paths, and non-repositories. Screenshot
`docs/screenshots/0.0.2/git-panel.png`.

---

### IMP-010 — VS Code benchmark comparison

- **Status:** DONE (0.0.2)
- **Area:** documentation, benchmarking
- **Why:** the owner asked for a factual comparison with VS Code.

**In scope:** `scripts/bench-compare.sh` measures Anvil startup to interactive,
idle PSS with a project, and install size, then does the same for VS Code with
extensions disabled and a fresh profile. `scripts/bench_memory.py` sums PSS
over the process tree. Results and caveats: `docs/benchmarks-vscode.md`.

**Result:** Anvil is 3.6× lighter in memory (280 vs 1014 MiB) and about 24×
smaller on disk (1.4 MB `.deb`, 40 MiB installed vs 972 MiB), but 2.2× slower
to interactive (869 vs 400 ms). The startup milestones differ and the document
states that explicitly.

**Evidence:** script, document, and the interface screenshots under
`docs/screenshots/0.0.2/`.

---

### IMP-011 — Complete Git workflow

- **Status:** DONE (0.0.4, on `devel/0.0.4`; not yet released)
- **Area:** core Git service, UI SCM panel, diff editor, security
- **Why:** IMP-009 gave status, stage, unstage, commit, and a unified diff. The
  owner wants a fully working Git client, and scheduled it as the top priority
  for 0.0.4 (0.0.3 is distribution support).

**In scope**
- Branch list, switch, create, and delete (with confirmation); detached HEAD is
  shown honestly.
- Hunk- and line-level stage/unstage in a Monaco diff editor.
- Side-by-side diff via `monaco.editor.createDiffEditor`.
- History: log, per-file history, and blame annotations in the editor gutter.
- Stash: save, list, apply, pop, drop.
- Merge and rebase with explicit confirmation; conflict list; "open conflicted
  file" action.
- Status refresh on file-watcher events.
- **Remote operations:** clone (into a user-chosen directory through the native
  dialog), fetch, pull, push, and remote list/add/remove/rename. Every network
  action names the exact remote, refspec, and argv in a confirmation dialog
  before it runs.
- **Credentials:** delegated to Git's credential machinery or libsecret
  (IMP-014). Anvil never receives a password or token from the UI, never stores
  one in JSON, and never logs one.

**Out of scope:** submodules, Git LFS, force-push without an explicit
confirmation, and any automatic background fetch. Anvil does not poll remotes;
the status shows ahead/behind only after a fetch the user triggered.

**Security constraints**
- Every new subcommand goes through the existing hardened argv spawn: fixed
  environment, `core.hooksPath=/dev/null`, no fsmonitor, no external diff or
  textconv, no signing, clean/smudge filters neutralised, process filters
  refused.
- Destructive operations (branch delete, stash drop, reset, rebase, force-push)
  require a confirmation naming the exact command.
- Network operations are explicit and foreground-only: no background fetch, no
  polling, no silent retry. The confirmation names the remote, the refspec, and
  the direction.
- `GIT_TERMINAL_PROMPT=0` stays; interactive password prompts are impossible.
  Credentials come from the configured helper or libsecret. `GIT_ASKPASS` is
  pointed at an Anvil-owned helper only when the user opts into entering a
  token in Anvil's own dialog; that token goes to libsecret and is never logged.
- Transport security follows Git and the remote: `https://` or `ssh://`. Anvil
  does not downgrade, ignore TLS errors, or set `GIT_SSL_NO_VERIFY`.
- Paths and branch names are validated; output stays bounded; every spawn,
  including network operations, is audited with remote and refspec but never
  with credentials.

**Acceptance criteria**
1. Switch branch, stage a single hunk, commit, view history and blame, stash and
   restore, and resolve a conflict without leaving Anvil.
2. Clone a repository, fetch, pull, and push to a remote from inside Anvil, with
   the exact command confirmed first and the result reported.
3. A repository hook, external diff driver, or clean filter still cannot execute.
4. A `process` filter is still refused.
5. Status updates within one second of an external file change.
6. No password or token appears in settings, logs, the audit log, or the UI.
7. Tests cover each new subcommand's argv, validators, and failure path,
   including a fake remote served from a local bare repository.

---

### IMP-012 — Code navigation

- **Status:** DONE (0.0.4, on `devel/0.0.4`; not yet released)
- **Area:** UI outline/symbols, Monaco providers, core LSP methods
- **Why:** navigation is the second half of the 0.0.4 theme. `lsp/documentSymbols`
  and `lsp/rename` exist in core but have no UI.

**In scope**
- Symbol outline panel from `lsp/documentSymbols` with hierarchical symbols,
  click-to-navigate, and live refresh.
- Go to Symbol in File (`Ctrl+Shift+O`) and in Workspace (`Ctrl+T`).
- Rename-symbol UI: preview the `WorkspaceEdit`, apply atomically, report
  conflicts, and update open models.
- Project-wide reference search grouped by file, reusing the references dialog.

**Security constraints**
- Rename edits are workspace-relative, validated, size-bounded, and applied
  through the existing atomic write path with conflict detection.
- No new process is started.

**Acceptance criteria**
1. Outline lists symbols for a real C++ file and navigates on click.
2. Both Go to Symbol commands work and filter as you type.
3. Rename updates every file in the workspace edit, reports stale files, and
   never writes outside the workspace.
4. References open grouped by file with correct positions.

---

### IMP-013 — Agent access modes (ask / auto / full access)

- **Status:** PLANNED (0.0.6, with IMP-003)
- **Area:** settings, AI panel, core approval bridge, audit
- **Why:** the owner wants the agent to use its tools, controlled by an explicit
  access switch rather than a permanently limited agent.

**Modes**
- `ask` — every tool call is presented with exact argv/paths and approved.
  Session-wide approval is possible but explicit.
- `auto` — non-destructive tools run automatically; destructive tools still ask.
- `full access` — all tools run automatically inside the workspace jail.

**Hard limits in every mode:** workspace path jail, secret denylist, no writes
to `~/.config/anvil` or Anvil settings, no privilege escalation, audit for every
call. The mode is persisted as `ai.accessMode`, shown in the panel and status
bar, never raised silently, and lowering it cancels pending approvals.

**Acceptance criteria:** each mode behaves as described in a fake-agent test;
a denial is visible and audited; switching down cancels pending requests.

---

### IMP-014 — Git credentials and network policy

- **Status:** DONE (0.0.4, on `devel/0.0.4`; not yet released)
- **Area:** core, credential storage, settings, UI confirmation, threat model
- **Why:** network Git (clone/fetch/pull/push) needs credentials. PROJECT.md
  §2.1.6 requires libsecret via D-Bus and forbids secrets in JSON or logs, so
  this cannot be bolted on after the fact: it is a prerequisite for the network
  part of IMP-011.

**Goal:** network Git works with the user's existing credentials, and Anvil
never holds a secret it can leak.

**In scope**
- Credential discovery order:
  1. Git's configured credential helper (`credential.helper`), executed by Git
     itself with `GIT_TERMINAL_PROMPT=0`;
  2. libsecret through D-Bus (`org.freedesktop.secrets`) as the fallback store;
  3. an Anvil dialog for HTTPS tokens only, writing straight to libsecret, with
     "remember" unchecked by default and "store in plaintext" impossible.
- SSH uses the user's SSH agent and `~/.ssh` through Git; Anvil never reads key
  material. If the agent is unavailable the operation fails with Git's own
  message.
- A host-key prompt from SSH is surfaced, not auto-accepted.
- Settings: `git.credentialMode` ∈ `helper | libsecret | prompt`, default
  `helper`. Validated in core and IPC.
- Audit events: remote, refspec, direction, exit code. Never a credential,
  username/password pair, or token fragment.
- Redaction covers `Authorization`, `Password for`, tokens in URLs
  (`https://user:token@host/...`), and helper output.

**Out of scope**
- A password manager UI, multi-account profiles, OAuth device flows.
- Storing SSH keys, passphrases, or certificates.
- Credentials for anything other than Git.

**Security constraints**
- No secret enters the WebKit process. The UI sends only the token the user
  typed, once, over the existing bridge; the core writes it to libsecret and
  zeroes the buffer. It is never echoed back or included in `system/info`.
- No secret in `settings.json`, `recent.json`, workspace state, logs, the audit
  log, crash output, or the SBOM.
- URLs containing embedded credentials are rejected before spawn and redacted in
  any error text.
- Release builds fail the network operation if libsecret is unavailable and the
  user chose `libsecret`; they never fall back to plaintext.
- The Git child keeps its hardened profile; network access is the only addition.
  Confirmation dialogs name the remote and refspec.

**Acceptance criteria**
1. HTTPS push with a helper configured works without Anvil ever seeing the
   secret.
2. HTTPS push with `libsecret` stores the token in the keyring and reuses it
   across restarts.
3. SSH push uses the agent; Anvil never reads key files.
4. A wrong password returns a clear error and does not persist anything.
5. Grep of settings, logs, audit log, and crash output finds no token.
6. Cancelling the confirmation launches nothing.
7. Tests use a local bare repository and a fake credential helper.

**Verification**
Unit tests for redaction and validation; integration test with a local bare
repository as the "remote"; manual HTTPS and SSH push; audit-log inspection.

**Open question for the owner (non-blocking):** should Anvil offer to install
or configure a credential helper for the user, or only use what is already
configured? Proposed: only use what exists, plus the libsecret fallback.

---

### IMP-015 — Interface refresh

- **Status:** PLANNED (0.0.6)
- **Area:** UI (all layout, features, components), docs screenshots
- **Why:** the UI grew feature by feature through 0.0.2. Labels, icons, spacing,
  and empty states are individually reasonable but not yet a coherent whole.
  The owner asked for a deliberate pass in 0.0.5.

**In scope**
- One icon set: consistent stroke width, optical size, and metaphors; replace
  ad-hoc glyphs.
- Label and wording pass in English and Russian: no synonyms for the same
  action, no leftover phase jargon, consistent capitalization.
- Spacing and alignment audit against the 8 px baseline; panel headers, tab
  bar, status bar, dialogs, and the command palette.
- Empty states and phase notices: one visual pattern, honest, and translated.
- Settings dialog: grouping, section order, and control consistency.
- Accessibility: focus order, ARIA labels, visible focus in every theme.

**Out of scope**
- Changing the layout model, the design language, or the token palette.
- New features; this is a refinement pass.
- Light/dark/high-contrast coverage is a constraint, not a deliverable.

**Constraints**
- All six themes must keep WCAG AA.
- No hardcoded colors; tokens only.
- `npm run check:i18n` must stay clean; new strings go into both dictionaries.

**Acceptance criteria**
1. A visual sweep finds one icon style and one label per action.
2. All six themes pass the contrast gate; screenshots in English and Russian.
3. Every panel and dialog has a consistent header and empty state.
4. No layout regressions at 1280×800 or 1920×1080.

---

### IMP-016 — Ubuntu 20.04 – 26.04 distribution support

- **Status:** DONE (0.0.3) — one package per release, built in that release's userland
- **Area:** build system, packaging, CI, docs
- **Why:** the owner will develop on Ubuntu 26.04 and needs the IDE to run on
  other LTS releases too. Today the package is built only on 24.04 and cannot be
  installed on 20.04 or 22.04.

**Current blockers (verified against the shipped 0.0.2 `.deb` and binaries):**
1. `Depends: libc6 (>= 2.38)`; `objdump -T` shows a `GLIBC_2.38` symbol
   requirement. Ubuntu 22.04 (2.35) and 20.04 (2.31) cannot load the binary.
2. Time64 package names `libgtk-3-0t64` / `libglib2.0-0t64` exist only on
   24.04+; 20.04 and 22.04 use `libgtk-3-0` / `libglib2.0-0`.
3. `libspdlog1.12-fmt9` is a 24.04 name; 22.04 ships `libspdlog1.9`, 20.04 has
   no spdlog package at that version.
4. `shell/CMakeLists.txt` requires `webkit2gtk-4.1`; 20.04 only has 4.0.
5. `cmake_minimum_required(VERSION 3.20)` and C++20 clash with 20.04's
   CMake 3.16 / GCC 9.
6. The changelog suite and the APT repo path are hardcoded to `noble`.
7. The bwrap AppArmor profile is installed unconditionally, although the
   unprivileged-userns restriction only affects 23.10+.
8. There is no CI, so nothing catches a regression on another release.

**Approach**
- Build release artifacts inside an Ubuntu 20.04 container (glibc 2.31 floor),
  with a newer GCC from `ubuntu-toolchain-r/test` and
  `-static-libstdc++ -static-libgcc` for that variant.
- Add `-DANVIL_WEBKIT=4.0|4.1` to the shell build; both use the WebKit2 C API
  the shell already targets.
- Build one `.deb` per release in a container so `dpkg-shlibdeps` emits the
  correct dependency names; derive the suite from the environment instead of
  hardcoding `noble`.
- Install the AppArmor profile only on releases that need it.
- Add `scripts/build-distro-matrix.sh` driving `podman`/`docker` images for
  20.04, 22.04, 24.04, and 26.04: configure, build, package, install, smoke
  test, remove.
- Add a `tar.gz` artifact (binaries + UI assets) as a fallback for other
  distributions.
- Add a symbol-version check: fail if any binary requires a `GLIBC_*` newer than
  the target release.

**Out of scope:** aarch64/ARM, Flatpak, snap, AppImage, Windows, macOS.

**Security constraints**
- No invariant changes: the same sandbox, path jail, and argv-only spawning.
- The 20.04 variant must still fail closed when bubblewrap cannot create a user
  namespace; a clearer error message, not a weaker sandbox.
- Static libstdc++ is a packaging change only; it does not widen access.

**Acceptance criteria**
1. A `.deb` installs and starts on 20.04, 22.04, 24.04, and 26.04 (container
   smoke test per release).
2. `anvil --version`, `anvil-core --self-test`, and the GUI smoke pass on each.
3. `apt-get install -s ./anvil.deb` resolves on each release.
4. No `GLIBC_*` requirement newer than the target release (scripted check).
5. The `tar.gz` fallback runs on Debian 12.
6. `PROJECT.md`, `README.md`, and `docs/BUILD.md` document the matrix.

**Delivered in 0.0.3**
- `scripts/lib/distro.sh` holds the matrix table (codename, WebKit API, glibc
  floor, compiler, AppArmor need); no script hardcodes a codename.
- `scripts/build-deb.sh` takes the release from the userland it runs in,
  refuses to package for another release, writes `dist/<codename>/`, and fails
  instead of guessing if `dpkg-shlibdeps` returns nothing.
- `scripts/stage-deb.sh` ships the bwrap AppArmor profile only on 23.10+.
- `scripts/build-distro-matrix.sh` builds the UI once, then configures,
  compiles, tests, packages and smoke-tests inside each release. Drivers:
  `container` (podman/docker), `rootfs` (no root, no runtime), `host`.
- `scripts/lib/rootfs.sh` assembles a release userland from that release's
  packages and runs it under bubblewrap user namespaces, merged-/usr included.
- `scripts/smoke-deb.sh` checks dependency resolution against the release's own
  apt indexes, install/remove, version commands, self-test with the fail-closed
  assertion, and the GUI handshake under Xvfb.
- `scripts/check-glibc-symbols.sh` fails a package whose binaries require a
  newer `GLIBC_*` than the target release ships.
- `scripts/build-tarball.sh` produces the deterministic non-Debian fallback,
  built separately with spdlog compiled in so no distro soname decides whether
  it starts, and asserts that dependency is absent before packing.
- `.github/workflows/distro-matrix.yml` runs UI gates plus the four-release
  matrix on every push and pull request.

**Verification**
- Ubuntu 20.04 rootfs (CMake 3.16.3, GCC 10.5.0, WebKitGTK 2.38.6,
  nlohmann_json 3.7.3, spdlog 1.5.0, GTest 1.10.0): configure, release build
  with `-Werror`, 79/79 tests, `.deb`, install, `--version`, `--self-test`,
  GUI smoke, remove — all pass.
- The focal package resolves to `libc6 (>= 2.17)`, `libgtk-3-0`,
  `libspdlog1 (>= 1.5.0)`, `libwebkit2gtk-4.0-37`,
  `libjavascriptcoregtk-4.0-18` — the real 20.04 names, produced by
  `dpkg-shlibdeps` inside 20.04.
- `scripts/build-distro-matrix.sh` output and per-release logs are recorded in
  `docs/BUILD.md`. The full matrix was run end to end three times during the
  release; the final run built all four packages, and each passed
  `verify-deb.sh` and `smoke-deb.sh` including the GUI handshake.
- The `tar.gz` was checked on a Debian 12.15 userland: `anvil --version`,
  `anvil-core --version` and `anvil-core --self-test` pass, and the binaries
  carry no `libspdlog` dependency. The GUI was not verified on Debian 12; the
  environment used for the check cannot start WebKit's web process inside a
  nested user namespace.
- The shell workspace-allowlist test (`scripts/test-e2e.sh`) runs inside the
  matrix on every release: `/etc` is rejected with -32002 and the CLI workspace
  is accepted. It starts its own Xvfb and refuses to pass silently when it
  cannot run.

**Resolution of the open question:** all four releases are hard requirements.
20.04 is reported separately only where a WebKit 4.0 capability is genuinely
missing; it is not best-effort.

**Verification (per-release evidence)**
1. `anvil_0.0.3-1_amd64.deb` installs and starts on 20.04, 22.04, 24.04 and
   26.04, verified by a scripted smoke test per release — the full matrix run
   built, installed, ran, self-tested, GUI-smoke-tested and removed each
   package.
2. `anvil --version`, `anvil-core --self-test` and the GUI handshake pass on
   all four.
3. Every dependency resolves: checked against each release's own apt indexes,
   and the `.deb` names were produced by `dpkg-shlibdeps` inside that release.
4. No `GLIBC_*` symbol newer than the target release: `check-glibc-symbols.sh`
   runs inside `build-deb.sh`, inside `verify-deb.sh`, and on the unpacked
   tarball.
5. The `tar.gz` runs on Debian 12.15 (`--version`, `--self-test`); its GUI is
   not verified there (BUG-002).
6. `PROJECT.md`, `README.md`, `docs/BUILD.md` and `docs/releases/v0.0.3.md`
   document the matrix.

**Open question for the owner (non-blocking):** should 20.04 be best-effort
(it is ESM-only since April 2025, and its WebKitGTK 4.0 is older) while 22.04
and 24.04 are hard requirements? Proposed: all four are required, but 20.04 is
reported separately if a WebKit feature is missing.

---

### IMP-017 — Keyboard shortcut and code-navigation reference

- **Status:** PLANNED (0.0.4.1)
- **Priority:** medium
- **Area:** docs, UI
- **Why:** the command registry has more than thirty shortcuts, but there is no
  single place that lists them or explains how to navigate code. Users cannot
  discover the navigation model from the UI alone.
- **Entry points:** `apps/desktop/src/commands.ts` (the registry and
  `keybinding` fields), `apps/desktop/src/layout/CommandPalette.tsx`,
  `apps/desktop/src/layout/QuickOpen.tsx`, `apps/desktop/src/features/` and
  `docs/`.

**Goal:** one canonical, checked reference for every shortcut and every code
navigation action, available both as a document and from the Help menu.

**In scope**
- `docs/KEYBINDINGS.md` with sections for files, editing, navigation, panels,
  search, Git, view, and settings.
- A Help → Keyboard Shortcuts dialog or panel that renders the same data in the
  current UI language.
- A check that fails when a command with a `keybinding` is missing from the
  reference, or when the reference names a command that no longer exists.
- Navigation explanations: go to definition, references, document symbols,
  workspace symbols, quick open, command palette, outline, breadcrumbs, tab
  switching, and back/forward where implemented.

**Out of scope**
- Rebinding shortcuts and a full keymap editor.
- Translating the Markdown handbook; in-app labels follow `ui.language`.

**UX:** searchable list grouped by category, platform-appropriate modifier
names, an empty search state, and a direct “Keyboard Shortcuts” entry in Help.

**Technical approach:** generate or verify the Markdown table from the command
registry so duplication cannot drift; the in-app list reads the live registry
and the typed i18n dictionaries. No hardcoded English in the UI.

**Security constraints:** documentation only; no new process, path, or network
access.

**Acceptance criteria**
- Every command with a keybinding is documented, with its category and effect.
- The drift check passes in CI.
- The Help entry opens a searchable list in English and Russian.
- The document explains code navigation, not just key combinations.

**Verification:** `npm run check:keybindings` (new), `npm run typecheck`,
`npm run check:i18n`, and a manual pass against the Help menu.

---

### IMP-018 — User-confirmed bug reports as GitHub issues with redacted logs

- **Status:** PLANNED (0.0.4.1); requires an ADR and a security review first
- **Priority:** high
- **Area:** core, shell, UI, security
- **Why:** the owner wants to catch any bug and offer the user a one-step way to
  report it, with enough context to reproduce, without turning Anvil into a
  telemetry client.
- **Entry points:** UI error boundary and global handlers in
  `apps/desktop/src/`; core crash/exit and JSON-RPC failures in
  `core/src/`; shell process supervision in `shell/src/main.cpp`; logging and
  redaction in `core/src/util/`; settings schema and IPC validation.

**Goal:** detect unexpected failures, ask the user whether to report one, show
an exact preview of what would be sent, and create a GitHub issue only after an
explicit confirmation.

**In scope**
- A size-bounded local error collector for UI exceptions, unhandled promise
  rejections, core crashes or unexpected exits, and failed IPC calls that
  indicate a defect rather than a user error.
- A non-blocking prompt with `Report`, `Later`, and `Never for this error`.
- A preview with title, user-editable description and steps, app version, OS,
  session state, and a redacted log excerpt.
- Redaction of home paths, usernames, hostnames, e-mail addresses, tokens,
  credentials, environment variables, and source text; source content is not
  included by default.
- Deduplication by crash signature and a local per-session rate limit.

**Out of scope**
- Automatic or background upload; telemetry; analytics; crash reporting that is
  on by default.
- Reading project source or attaching arbitrary user files.

**UX:** the prompt names the failure and says exactly what will be shared. The
preview is the final authority; cancel sends nothing. A setting disables the
feature entirely.

**Technical approach:** the recommended transport is a local report bundle plus
a pre-filled `https://github.com/saintscaletto/Anvil-IDE/issues/new` URL opened
through `xdg-open` with fixed argv after confirmation. This adds no network
code to Anvil and needs no token. A one-click GitHub API path with a
user-supplied token stored in libsecret is an alternative only if the owner
accepts the extra credential and network surface; it needs its own ADR.

**Security constraints**
- No background network access. The only outbound action is the user-confirmed
  browser open (or the explicitly chosen API path).
- No secrets, tokens, credentials, environment dumps, or source content in the
  report. Redaction is tested with a corpus of synthetic secrets.
- Opening a browser is a new process: argv only, `no_new_privs`, minimal
  environment, audited.
- The feature must not weaken §2.1.5 or §2.1.6; if it cannot meet them, it does
  not ship.

**Acceptance criteria**
- An injected UI exception and an injected core failure each produce a prompt.
- The preview matches the generated bundle byte for byte.
- Cancel sends nothing and writes no network request.
- Confirm opens a pre-filled issue (or writes the bundle when offline).
- A scan proves no token, credential, home path, username, or source line is in
  the bundle; the feature is off when disabled in settings.

**Verification:** redaction unit tests, fake-error injection tests, an E2E run
with a stub `xdg-open`, a threat-model update, and a manual scan of a real
report bundle.

---

### IMP-019 — Resizable sidebar and right panel

- **Status:** PLANNED (0.0.4.1)
- **Priority:** high
- **Area:** UI
- **Why:** long file names do not fit in the fixed 260 px sidebar, and the owner
  cannot widen it.
- **Entry points:** `apps/desktop/src/styles.css` (`--sidebar-width`,
  `--panel-width`), `apps/desktop/src/layout/Sidebar.tsx`,
  `apps/desktop/src/layout/RightPanel.tsx`, `apps/desktop/src/layout/EditorArea.tsx`,
  and the workspace/UI stores.

**Goal:** the user can resize the sidebar and the right panel by dragging a
visible divider, with the width persisted across restarts.

**In scope**
- A drag handle between the activity bar/sidebar, the editor, and the right
  panel; pointer capture; a clear hover and focus state.
- Clamped widths (for example 160–600 px for the sidebar and 240–800 px for the
  right panel), never wider than the available window.
- Persisted widths in validated settings or workspace state; double-click
  resets to the design default; keyboard arrows resize when the handle is
  focused.
- File and folder rows show a tooltip with the full path when truncated.

**Out of scope**
- Floating or dockable panels; drag-and-drop panel rearrangement; a new layout.

**UX:** VS Code-like dividers, no layout jump while dragging, collapse buttons
keep working, and the editor keeps a usable minimum width.

**Technical approach:** keep CSS grid and the existing variables; set the
variables from React state; persist through the existing state path; add bounds
and validation in the core if a new setting is introduced. New settings follow
§3.7 (defaults, IPC validation, typed UI).

**Security constraints:** widths are non-secret bounded numbers; no path or
process access.

**Acceptance criteria**
- Both panels resize smoothly; long names become readable.
- Widths survive a restart and a workspace switch; reset works.
- Keyboard and pointer both work; focus is visible.
- No overlap or negative editor width at the minimum window size; all themes
  pass contrast.

**Verification:** typecheck, build, contrast gate, an E2E resize-and-restart
check, and a manual pass at 1024×768 and on a HiDPI display.

---

### IMP-020 — Git panel redesigned in the VS Code style

- **Status:** PLANNED (0.0.4.1)
- **Priority:** high
- **Area:** git, UI
- **Why:** the owner finds the current panel non-obvious and wants the familiar
  VS Code model: a clear commit box, staged and changes groups, and branches at
  the bottom with switching, creation, rebase, and merge.
- **Entry points:** `apps/desktop/src/features/ScmPanel.tsx`,
  `apps/desktop/src/features/GitDiffView.tsx`,
  `apps/desktop/src/stores/git.ts`, the Git IPC wrappers, and
  `core/src/git.cpp`.

**Goal:** one coherent Git panel whose structure is immediately legible and
whose branch operations are reachable without hunting.

**In scope**
- Commit message box, commit button, and a clear staged/changes split.
- Per-file actions with labels and context menus; click opens the diff (BUG-025).
- A bottom section with repositories (when BUG-024 lands), the current branch,
  ahead/behind counts, and a local/remote branch tree.
- Branch actions: create, switch, rename, delete, merge, rebase, abort, and
  continue, using the existing core methods; destructive actions confirm.
- History, blame, stash, and remotes reachable from the same panel.
- Empty states that explain what to do when the workspace is not a repository.

**Out of scope**
- A full commit graph renderer if `git/log` cannot supply the needed topology in
  this release; ship a readable history list and document the graph as later.
- New Git operations that the core does not already validate.
- A new UI kit or a change to the design language.

**UX:** VS Code-like density, keyboard navigation, visible focus, consistent
icons, English and Russian labels, and no destructive action without a
confirmation that names the branch or commit.

**Technical approach:** reorganize the existing React component and store;
reuse the typed IPC wrappers and core methods; no Git command from the UI. The
branch tree is state derived from `git/branches` and `git/status`; refresh on
`git:changed` and watcher events.

**Security constraints:** every Git process keeps the 0.0.2/0.0.4 profile
(argv, `no_new_privs`, minimal environment, hooks and filters neutralised,
audited). Network actions remain explicit, foreground, and confirmed. No new
network path.

**Acceptance criteria**
- All Git actions available in 0.0.4 remain available, plus create/switch/
  delete/merge/rebase from the panel.
- Clicking a changed file opens the diff; staging and unstaging still work.
- The branch section is visible at the bottom and usable with the keyboard.
- All six themes pass contrast; English and Russian strings are complete.
- No Git command runs on a timer or in the background.

**Verification:** store/action tests, the existing `test-git-network.sh` and
`test-git-refresh.sh` gates, UI gates, and an E2E pass over stage, commit,
branch switch, merge, and rebase.

---

### IMP-021 — Fullscreen or borderless-maximized main window

- **Status:** PLANNED (0.0.4.1)
- **Priority:** medium
- **Area:** shell, UI
- **Why:** the owner sees the Ubuntu title bar (“measurement.cpp — marlin —
  Anvil IDE”) above the app and wants the IDE to feel like a fullscreen
  application rather than a window.
- **Entry points:** `shell/src/main.cpp` (window creation, title, decorations),
  `apps/desktop/src/layout/TitleBar.tsx`, and the settings schema.

**Goal:** remove the OS title bar while keeping the window controllable and
recoverable.

**In scope**
- A window mode setting: `windowed`, `borderless-maximized` (recommended
  default for this request), and `fullscreen`.
- `F11` toggles fullscreen; `Esc` leaves fullscreen; the choice persists.
- An in-app drag region and window controls (minimize, maximize/restore, close)
  when decorations are off, so the user is never trapped.
- The in-app title bar continues to show the project name and menus.

**Out of scope**
- A custom window manager, tabs in the title bar, or a global-menu integration.
- Changing the native dialog behaviour.

**UX:** no duplicate title text; the window can still be moved, resized,
minimized, and closed; multi-monitor and tiling window managers behave sanely;
the mode is visible in Settings → Appearance.

**Technical approach:** GTK3 `gtk_window_set_decorated(false)` plus
`gtk_window_maximize()` for borderless-maximized, or
`gtk_window_fullscreen()` for true fullscreen; add a header-bar drag region and
in-app controls. Keep the native title for the taskbar. Do not force exclusive
fullscreen on first launch without a visible way out.

**Security constraints:** window state is non-secret; no new process or path.

**Acceptance criteria**
- The app starts without the OS title bar in the selected mode.
- `F11` toggles and `Esc` restores; the mode persists.
- Close, minimize, maximize, move, and resize all work; no trap state.
- Smoke and E2E modes still run under Xvfb; native dialogs still appear.

**Verification:** shell smoke/E2E under Xvfb, a manual multi-monitor pass, and a
screenshot of both modes.

---

### IMP-022 — A readable, tree-like Structure/Outline panel

- **Status:** PLANNED (0.0.4.1)
- **Priority:** medium
- **Area:** UI, lsp
- **Why:** the owner says the current Structure tab reads like a column of words
  and is hard to understand.
- **Entry points:** `apps/desktop/src/features/OutlinePanel.tsx`,
  `apps/desktop/src/stores/navigation.ts`, and the
  `lsp/documentSymbols` normalisation in the core.

**Goal:** a symbol tree that communicates containment, kind, and location at a
glance.

**In scope**
- Collapsible nodes for namespaces, classes, structs, enums, functions, methods,
  fields, and variables, using the depth the core already returns.
- Distinct, consistent icons per kind; a type or signature line where the LSP
  provides it; no invented data.
- Current-symbol highlighting that follows the cursor, source-order sorting,
  filter with match highlighting, keyboard navigation, and click-to-navigate.
- A clear empty state and a count of symbols.

**Out of scope**
- A full project-wide symbol index or a class diagram.
- Tree-sitter; the outline stays LSP-driven.

**UX:** nested indentation with guide lines, readable spacing, hover titles with
file and line, collapse-all/expand-all, and no row that looks like plain text.

**Technical approach:** build a tree from `OutlineSymbol.depth` and kind;
preserve source order; keep the existing navigation action. If the core does not
return a signature, show only what exists; do not fabricate one.

**Security constraints:** symbols and paths are workspace data; no new process
or network access.

**Acceptance criteria**
- A real C++ file with nested classes and methods renders as a tree, not a flat
  list.
- Collapse, filter, keyboard navigation, and click-to-navigate work.
- The current symbol is visible and follows the cursor.
- English and Russian labels are complete; all themes pass contrast.

**Verification:** a UI test with a nested fixture, a real-clangd outline run,
the contrast and i18n gates, and a manual review against `docs/screenshots/`.

---

## 10. Working agreement for AI sessions

> Before any stable release, read `docs/RELEASE-READINESS.md`. It lists what the
> scripts prove and the seven things only a human can confirm (CI run, real
> desktop, interactive clangd, benchmarks, upgrade from the previous package,
> production signing key, Astra release scope).

### 10.1. Session protocol

1. Read this file only. Do not re-read the master prompt unless the owner asks.
2. Ask for or confirm the target release and the backlog IDs.
3. Inspect only the files relevant to those IDs; use `rg` to find call sites.
4. State the plan, the security impact, and the verification approach.
5. Implement the smallest coherent change; do not refactor unrelated code.
6. Run tests, typecheck, build, and E2E where applicable.
7. Update this file (statuses, changelog) and any affected docs.
8. Report: changed files, evidence, unverified items, and next steps.

### 10.2. Definition of done

**CI policy (owner decision, 2026-12-07).** The `distro-matrix` workflow runs
on a push to `main` (that is, at a merge), on a pull request against `main`, and
on demand. It does **not** run for every commit on a devel or feature branch:
that is a six-target matrix with real installs, and its cost belongs to
integration points. Branch work is verified locally with
`scripts/build-distro-matrix.sh` (rootfs driver, no container runtime needed)
and `scripts/ci-status.sh` for runs triggered by hand.

**Platform policy (owner decision, 2026-12-06).** Every release ships for every
platform the project supports: Ubuntu 20.04, 22.04, 24.04, 26.04, Astra Linux
1.7 and Astra Linux 2.12 as packages, plus the `tar.gz` fallback. A release is not done until
`scripts/build-distro-matrix.sh` has produced an artifact for each of them and
each artifact passed its gate (tests, `verify-deb.sh`, install/run/remove, GUI
handshake, workspace-allowlist E2E). Support is never dropped silently: if a
target cannot be built, that is a release blocker, not a footnote.

- [ ] Code compiles with `-Wall -Wextra -Wpedantic -Werror`.
- [ ] Tests pass (`./scripts/test.sh`), including new security-relevant tests.
- [ ] C/C++ intelligence verified against **real clangd**
      (`./scripts/test-clangd.sh`): hover, go-to-definition into a project
      header, completion, **and a standard header that actually resolves** —
      `'string' file not found` on every file is a release blocker, not a
      cosmetic issue (BUG-018). The fake-server unit test alone does not
      satisfy this.
- [ ] Code navigation verified against **real clangd**
      (`./scripts/test-nav-clangd.sh`): document symbols, references across
      files, a rename preview that reaches disk, the stale-payload conflict,
      and clangd's own rejection of an invalid name. Needed from 0.0.4.
- [ ] Network Git and credentials verified against a **real authenticated
      remote** (`./scripts/test-git-network.sh`): an HTTPS push that the remote
      accepts only with the stored token, a wrong token that fails cleanly, and
      a scan proving the token is absent from config, cache and logs. Needed
      from 0.0.4; it needs a session bus with a Secret Service, and exits 2
      (not "pass") when there is none.
- [ ] **Git status reflects an external change in under a second**
      (`./scripts/test-git-refresh.sh`). It writes to a tracked file from
      another process and measures the time until `git/status` reports it,
      asserting the user-visible bound: the 250 ms UI debounce plus the
      measured core latency. Needed from 0.0.4 (IMP-011 criterion 5).
- [ ] `npm run typecheck`, `npm run build`, `npm run check:contrast`, and
      `npm run check:i18n` pass for UI changes.
- [ ] E2E/screenshot evidence exists for UI changes (0.0.2 evidence:
      `docs/screenshots/0.0.2/`).
- [ ] `./scripts/build-deb.sh` succeeds and `verify-deb.sh` passes for
      release changes.
- [ ] No invariant in §2 is weakened.
- [ ] `PROJECT.md` status updated; changelog line added.
- [ ] Threat model updated if the change touches processes, paths, network,
      secrets, or new IPC.
- [ ] Startup/memory numbers re-measured if the change affects the UI bundle or
      the LSP path.

### 10.3. Security review triggers

A change needs an explicit security note in the PR/summary and tests when it:

- starts a new process or changes a spawn profile;
- accepts a new path from the UI;
- adds network access;
- reads or stores a secret;
- writes outside the workspace/cache/config directories;
- adds an IPC method or event;
- widens file access for a sandboxed process;
- executes project or system scripts.

### 10.4. What not to do

- Do not switch away from Monaco, WebKitGTK, C++ core, Zustand, or the current
  design language without an owner decision and an ADR.
- Do not introduce Electron, Qt widgets, QtWebEngine, Tailwind, or a UI kit.
- Do not add `system()`, `popen()`, or string-built shell commands.
- Do not run build/setup scripts automatically or silently retry them.
- Do not ship fake UI content for unimplemented features.
- Do not add telemetry, analytics, remote assets, or auto-update in 0.0.2.
- Do not frame the product, backlog, or documentation around a specific
  ecosystem (ROS, colcon, ament, or any similar framework). Anvil is a
  general-purpose C/C++ IDE; features must be justified generically.
- Do not push, rewrite history, or change git remotes.

### 10.5. Git conventions

- Branches: `feat/`, `fix/`, `refactor/`, `docs/`, `chore/`, `security/`.
- Commits: imperative, ≤ 72 characters, optional body explaining why.
- Never commit `build/`, `.sysroot/`, `dist/`, `node_modules/`, or signing keys.
- `PROJECT.md` is committed; it must contain no absolute local paths, no
  secrets, and no machine-specific identifiers.

### 10.6. How to update this file

- **Bugs:** append a new `BUG-xxx` block; never reuse an ID. Move `Status` to
  `FIXED (version)` and add a one-line resolution. Keep the reproduction.
- **Improvements:** append `IMP-xxx`; set `Status` and target release. When
  done, mark `DONE (version)` and add the verification evidence line.
- **Roadmap:** only the owner changes priorities and release scope. Agents may
  add technical notes and dependency links.
- **Release history:** add a row per release with date, theme, IDs delivered,
  and artifact name.
- **Metadata:** bump `File version`, update `Last updated` and `Applies to`.
- **New release:** create `prompts/masterprompt_<version>.md` from §7.6 + §9,
  keep this file as the live tracker, and add a release-history row when the
  release ships.

---

## 11. Release history and changelog

| Version | Date | Theme | Delivered | Artifact |
|---|---|---|---|---|
| 0.0.1 | 2026-11-13 | Phase 1 MVP | C++ editing, clangd intelligence, sandbox, `.deb`, tests, threat model | `anvil_0.0.1-1_amd64.deb` |
| 0.0.2~pre1 | 2026-11-16 | Personalization + localization pre-release | IMP-001, IMP-002, IMP-004; version single-sourcing | `anvil_0.0.2~pre1-1_amd64.deb` |
| 0.0.2~pre2 | 2026-11-17 | Dependency intelligence pre-release | IMP-006 automatic include resolution; 68 tests | `anvil_0.0.2~pre2-1_amd64.deb` |
| 0.0.2~pre3 | 2026-12-04 | Compile-database reliability pre-release | BUG-001 fix: large databases, pass-through, external DB path; 71 tests | `anvil_0.0.2~pre3-1_amd64.deb` |
| 0.0.2 | 2026-12-04 | Personalization + dependency intelligence + Git | IMP-001/002/004/006/007/008/009/010; six themes; Git panel; VS Code benchmarks | `anvil_0.0.2-1_amd64.deb` |
| 0.0.3 | 2026-12-07 | Distribution support: six systems (Ubuntu 20.04–26.04, Astra 1.7 and 2.12) | IMP-016; one `.deb` per target built in its own userland; `tar.gz` fallback; glibc symbol gate; CI matrix | `dist/<target>/anvil_0.0.3-1_<target>_amd64.deb` |
| 0.0.4 | 2026-12-08 | Work in the editor, not around it | IMP-011 complete Git client (local + network), IMP-014 credentials via the keyring, IMP-012 code navigation; BUG-007…020 fixed | `dist/<target>/anvil_0.0.4-6_<target>_amd64.deb` |

### 0.0.4 — 2026-12-08 (released)

Theme: **“Work in the editor, not around it.”** Delivers IMP-011 (complete Git
client), IMP-014 (credentials and network policy) and IMP-012 (code
navigation). Released from `main` as **package revision 0.0.4-6**; the five
earlier revisions were withdrawn (§8 BUG-016, BUG-019, BUG-018, BUG-020).

Delivered in this release:

- **Local Git.** Branch list, switch, create and delete with confirmation;
  detached HEAD and an unborn branch reported honestly; an in-progress merge,
  rebase or cherry-pick is surfaced with Continue and Abort.
- **Hunk- and line-level staging.** `git/fileDiff` returns a structured diff
  with a stable id per line and an FNV-1a fingerprint of the patch;
  `git/applySelection` rebuilds a patch for exactly the selected lines and
  applies it with `git apply --cached`. A selection whose fingerprint no longer
  matches is refused with a conflict instead of being applied to the wrong
  text. The worktree is never rewritten.
- **Side-by-side diff editor.** Monaco `createDiffEditor` over the two real
  sides of the file (`HEAD`/index on the left, the working copy on the right),
  with a hunk list above it and per-hunk and all-hunk actions.
- **History and blame.** `git/log`, `git/show` for a commit patch, and
  `git/blame --line-porcelain` rendered as gutter annotations at the end of
  each changed block.
- **Stash.** Save, list, apply, pop and drop.
- **Merge and rebase** with explicit confirmation, a conflict list that opens
  the conflicted file, and abort/continue.
- **Network Git.** `git/fetch`, `git/pull`, `git/push` and `git/clone`, plus
  remote list/add/remove/rename. Every action names the exact command, remote
  and refspec in a confirmation dialog and runs in the foreground only; there
  is no background fetch, polling or retry. Force-push uses
  `--force-with-lease` and is a separate, explicit checkbox.
- **Credentials (IMP-014).** `git.credentialMode` is `helper` (Git's own
  configuration, the default), `libsecret` or `prompt`. The last two point
  `credential.helper` at `anvil-git-credential`, an installed binary that
  speaks the Git credential protocol and is the only process that touches the
  keyring. libsecret is loaded with `dlopen`, so the package keeps working on
  systems with no Secret Service, where the mode is refused rather than
  downgraded to plaintext. Remote URLs with embedded credentials are rejected
  before spawn; the audit log records remote, refspec, direction and exit code
  but never a credential.
- **Code navigation (IMP-012).** Outline panel from `lsp/documentSymbols`
  (flattened with a depth in core so the UI needs no LSP knowledge), Go to
  Symbol in File (`Ctrl+Shift+O`) and in Workspace (`Ctrl+T`), rename with a
  preview of every file and line it will change, and project-wide references
  grouped by file (the 0.0.2 dialog, now reachable from the outline).
  Rename renders every file in memory and checks every mtime before the first
  write, so a stale file aborts the whole rename instead of half-applying it.
- **Workspace symbol index.** `workspace/symbols` reads declarations lexically
  over a bounded walk (4000 files, 1 MiB each, build directories skipped). It
  needs no compiler, is identical on every supported system, and never
  executes project content; file-local navigation still uses clangd.
- **Bugs found and fixed:** BUG-007 (Git panel never refreshed on a file
  change), BUG-008 (untracked file had an empty diff). BUG-009 is recorded as
  a documented limitation, not a defect.
- **Git refresh measured, not assumed:** `scripts/test-git-refresh.sh` writes
  to a tracked file from another process and asserts the user-visible bound.
  Measured 275–286 ms end to end (250 ms UI debounce + 14–36 ms core) on
  Ubuntu 20.04, 22.04, 24.04 and 26.04, each inside its own userland.
- **Two real end-to-end gates added and green:** `scripts/test-nav-clangd.sh`
  (outline, references, rename to disk, stale-payload conflict, clangd rejecting
  an invalid name) and `scripts/test-git-network.sh` (HTTPS push through the
  keyring with Basic auth enforced by the server, wrong-token failure, retry,
  token-leak scan, erase). CI runs both in the `lsp-clangd` job.
- **Bugs found and fixed by those gates:** BUG-012 (`settings/set` rejected
  `git.credentialMode`, so the keyring mode was unreachable), BUG-013 (network
  spawns did not pass `DBUS_SESSION_BUS_ADDRESS`, so the helper could not read
  the keyring and every authenticated push failed), BUG-014 (credential status
  claimed a keyring from the library alone; `helperAvailable` was hard-coded).
- Tests: 102/102 on the development machine, including 13 new Git tests,
  5 workspace-edit tests, 3 symbol-index tests and the new validator cases.

### 0.0.1 — 2026-11-13

- Native C++20 core with a workspace jail, validated JSON-RPC, fs, watcher,
  settings, recent/workspace state, read-only Git branch.
- C++ WebKitGTK shell with a JS bridge, native dialogs, workspace allowlist,
  smoke/E2E/screenshot modes.
- React/Monaco UI: explorer, tabs, breadcrumbs, welcome, problems/output,
  palette, quick open, settings, security, about, status bar.
- clangd hover, completion, definition, references, signature help, formatting,
  diagnostics; bubblewrap + seccomp isolation; fail-closed release path.
- 51 tests; `.deb` with SBOM, threat model, AppStream, bwrap AppArmor profile,
  signed local APT repo.

### 0.0.3 — 2026-12-07 (released)

Packages: `dist/ubuntu_20_04/`, `dist/ubuntu_22_04/`, `dist/ubuntu_24_04/`,
`dist/ubuntu_26_04/`, `dist/astra_1_7/`, `dist/astra_2_12/`, each
with `anvil_0.0.3-1_amd64.deb`, `sbom.json`, a signed APT repository for that
suite and `SHA256SUMS`. Release notes: `docs/releases/v0.0.3.md`.

Delivered:

- **Astra Linux 1.7 (Smolensk) and 2.12 (Orel) support.** Two packages,
  assembled from portable
  binaries and gated on the UI actually opening in an Astra userland. Monaco
  needed build-time regex rewriting and six runtime shims for WebKitGTK 2.18.
- **IMP-016 Distribution support.** One `.deb` per Ubuntu LTS release, each
  configured, compiled, tested, packaged and smoke-tested inside its own
  userland, so `dpkg-shlibdeps` records that release's dependency names and no
  binary requires a newer glibc than the release ships.
- **Build floor lowered.** CMake 3.16, nlohmann_json 3.7, spdlog 1.5, GTest
  1.10; `_FORTIFY_SOURCE` level follows the compiler; `close_range(2)` falls
  back on glibc 2.31; the test target resolves the GTest imported name that the
  running CMake provides.
- **WebKit duality.** `-DANVIL_WEBKIT=4.0|4.1` selects the pkg-config module;
  the shell uses `webkit_web_view_run_javascript` below WebKitGTK 2.40.
- **UI compatibility.** Removed a regex lookbehind that made old JavaScriptCore
  reject the whole bundle, added `src/lib/compat.ts` for ES2021 built-ins, and
  added `npm run check:compat` so the failure cannot return unnoticed.
- **Packaging.** The bwrap AppArmor profile ships only on 23.10+; the package
  suite is derived from the build environment; the hardcoded dependency
  fallback is gone and a missing `dpkg-shlibdeps` result is a fatal error.
- **Verification tooling.** `build-distro-matrix.sh` (container or unprivileged
  rootfs), `smoke-deb.sh`, `check-glibc-symbols.sh`, `build-tarball.sh`, and
  the `distro-matrix` GitHub Actions workflow.
- **Bridge timing.** Queued events are released when the page first speaks,
  not on the page-load event, which can precede the module bundle on newer
  WebKitGTK.
- **Portable fallback.** The `tar.gz` compiles spdlog in, so it does not depend
  on a distro's `libspdlog` soname; verified on Debian 12.15.
- **Astra Linux 2.12 is a supported target (BUG-004, fixed).** The UI is
  downlevelled at build time (`downlevel-regex.mjs` + `src/lib/compat.ts`), the
  portable build supplies the glibc 2.30 symbol and compiles spdlog in, and
  `scripts/build-astra.sh` assembles and gates the package. `SMOKE_OK` and a
  full install/run/remove cycle verified in an Astra userland.
- **Previous note kept for history:** Astra was a measured non-target. The public 2.12 (Orel)
  userland has GCC 6.3 and WebKitGTK 2.18; the tree cannot be built there, and
  the engine cannot parse Monaco's own regular expressions. The native shell and
  core were made to run there anyway (JSC C API bridge, version-guarded
  settings, crash-signal fallback, glibc 2.17 floor), and
  `scripts/build-astra.sh` refuses to emit a package that would open a blank
  window. The probe that decides this is
  `scripts/check-webview-floor.sh` against real target userland.
- **Hardening audit (2026-12-06).** The spawn helper enumerates
  `/proc/self/fd` instead of guessing a descriptor range, with a regression test
  that was proven to fail when the close is disabled. `verify-deb.sh` now
  rejects setuid/setgid files, device nodes, world-writable files, symlinks that
  escape the package root, and maintainer scripts that delete user data; it
  requires `readelf`/`ldd`/`objdump` instead of passing when they are absent,
  and `ANVIL_STRICT_VERIFY=1` (used by CI) makes every skipped capability fatal.
  The rootfs driver mounts the repository read-only, with only `build/` and
  `dist/` writable. `os-release` is parsed rather than sourced; the apt mirror
  and the prerelease suffix are validated before they reach a file name or a
  `sources.list` line; `ANVIL_EXTRA_CMAKE_ARGS` accepts only `-D` flags and
  refuses hardening overrides.
- **C/C++ intelligence verified with real clangd.** `scripts/test-clangd.sh`
  drives `anvil-core` and asserts hover, go-to-definition into a project header
  (which also proves the compile-database include path) and completion. It runs
  in the matrix for every Ubuntu release and in a dedicated CI job.
- Tests: 79/79 on every supported release.
- Known issue: BUG-002 — the `tar.gz` GUI does not reach the ready handshake on
  Debian 12's WebKitGTK 2.50; the command line and core work there.

### 0.0.2 — 2026-12-04 (released)

Installable package: `dist/anvil_0.0.2-1_amd64.deb` (1.4 MB, `PASS` from
`scripts/verify-deb.sh`, including a GUI smoke test from the extracted
package). Release notes: `docs/releases/v0.0.2.md`.

Delivered:

- **IMP-001 Russian UI localization.** Live English/Russian switching,
  system-locale detection, typed dictionaries, pluralization, localized dates,
  `<html lang>`, and the `check:i18n` gate.
- **IMP-002 + IMP-007 Themes.** Six themes plus `auto`: Anvil Dark, Light,
  High Contrast, Monokai, Dracula, and Nord; theme-scoped CSS tokens, matching
  Monaco themes, pre-paint boot theme, WCAG AA contrast gate.
- **IMP-004 + IMP-008 Fonts.** UI/editor family and size, line height,
  ligatures, fontconfig enumeration, and a custom picker that renders every
  family name in its own typeface.
- **IMP-006 Automatic dependency resolution.** Merged compile databases,
  automatic read-only include mounts, one-click approval for unusual roots,
  `--query-driver`, secret-path denylist, index in the writable cache, and
  `lsp.compileCommandsPath` for external build trees (BUG-001).
- **IMP-009 Git panel.** Status, stage, unstage, commit, and unified diff, with
  hooks, fsmonitor, external diff, textconv, signing, and repository filters
  neutralised; process filters are refused.
- **IMP-010 Benchmarks.** Reproducible Anvil vs VS Code comparison: 3.6×
  lighter memory, 24× smaller install, 2.2× slower startup.
- **Version single-sourcing** from `core/include/anvil/version.hpp`, guarded
  by `scripts/check-version.sh`.
- Tests: 78/78.

### 0.0.2~pre3 — 2026-12-04 (pre-release package)

Installable pre-release: `dist/anvil_0.0.2~pre3-1_amd64.deb` (1.38 MiB, `PASS`
from `scripts/verify-deb.sh`, including a GUI smoke test from the extracted
package). Release notes: `docs/releases/v0.0.2-pre3.md`.

Fixed:

- **BUG-001 — every project include reported "file not found".** Root cause was
  not missing include detection but a rejected compile database:
  1. a `compile_commands.json` larger than 8 MiB (common for multi-package
     builds) was discarded, so no `--compile-commands-dir` reached clangd and
     it ran with no flags at all;
  2. a database outside the sandbox mount set was passed through by path and
     was unreadable by clangd;
  3. there was no fallback if parsing or merging failed.
  The limit is now 64 MiB / 200k entries; a single readable database is passed
  through untouched; multiple databases are merged; failures fall back to an
  original database clangd can read; `lsp.compileCommandsPath` covers custom
  build directories outside the workspace.
- A regression test covers each of those paths; suite is 71/71.

### 0.0.2~pre2 — 2026-11-17 (pre-release package)

Installable pre-release: `dist/anvil_0.0.2~pre3-1_amd64.deb` (1.37 MiB,
`PASS` from `scripts/verify-deb.sh`, including a GUI smoke test from the
extracted package). Release notes: `docs/releases/v0.0.2-pre2.md`.

Delivered:

- **IMP-006 Automatic dependency and include resolution.** Merged compile
  databases, automatic read-only include mounts for `/usr/local`, `/opt`, and
  safe `$HOME` dependency folders, one-click approval for other prefixes,
  `--query-driver`, secret-path denylist, background index moved to the
  writable cache.
- New settings `lsp.includePaths` and `lsp.queryDriver`; `lsp:unresolvedIncludes`
  event; C/C++ settings UI and bilingual strings.
- Tests: 68/68, including environment discovery, classification, secret
  refusal, and sandbox mount checks.
- Verified with the packaged core: an external `$HOME` dependency resolves
  with zero configuration.

### 0.0.2~pre1 — 2026-11-16 (pre-release package)

Installable pre-release: `dist/anvil_0.0.2~pre1-1_amd64.deb` (1.35 MiB,
`PASS` from `scripts/verify-deb.sh`, including a GUI smoke test from the
extracted package). Release notes: `docs/releases/v0.0.2-pre1.md`.
The extracted package was also exercised directly: `settings/set` persists for
theme/language/font size, and the shipped bundle renders the Russian light
theme (`docs/screenshots/0.0.2/packaged-ru-light-editor.png`).

Delivered:

- **IMP-001 Russian UI localization:** typed `en`/`ru` dictionaries, live
  switching via `ui.language`, system-locale detection, pluralization,
  localized dates, translated ARIA labels, `check:i18n` gate.
- **IMP-002 Theme selection:** Anvil Dark, Anvil Light, Anvil High Contrast,
  and `auto`; theme-scoped CSS tokens; Monaco variants; pre-paint boot theme;
  WCAG AA contrast gate; light theme darkens/adjusts semantic text tokens for
  AA while keeping the brand accent hue.
- **IMP-004 Font selection:** UI/editor font family, UI size 11–18, editor
  size, line height, ligatures; fontconfig-backed `shell/listFonts`; validated
  CSS variables and Monaco updates; large-font layout fixes.
- Core settings schema and IPC validation extended; 55 tests pass.
- Verification screenshots in `docs/screenshots/0.0.2/`; visual checks were run
  under Xvfb with the real WebKitGTK shell.
- Version single-sourcing: `core/include/anvil/version.hpp` is canonical;
  CMake, shell, Debian metadata, AppStream, UI manifest and SBOM derive from or
  are checked against it by `scripts/check-version.sh`.
- Debian pre-release versioning: `0.0.2~pre1-1` sorts before the future
  `0.0.2-1`, so `apt install` upgrades cleanly to the final release.
- Not started: IMP-016 (Ubuntu 20.04–26.04 support) for 0.0.3; IMP-011
  (complete Git, including remotes), IMP-014 (Git credentials), IMP-012
  (navigation) for 0.0.4; IMP-003/IMP-013 (agent) and IMP-015 (interface
  refresh) for 0.0.6.
- Rejected by the owner: IMP-005 (environment profiles from shell setup
  scripts). Dependency resolution is generic (IMP-006).

---

## 12. Reference documents

| Document | Use |
|---|---|
| `docs/ARCHITECTURE.md` | Detailed component map, IPC, data flows |
| `docs/security/threat-model.md` | Threat model, mitigations, residual risks |
| `docs/BUILD.md` | Full build, sysroot fallback, E2E, packaging |
| `docs/benchmarks.md` | Measured startup/memory/size and methodology |
| `docs/RELEASE-CHECKLIST.md` | Per-release checklist status for 0.0.1 |
| `docs/adr/0001-native-cpp-shell.md` | Why the shell is C++ WebKitGTK, not Tauri |
| `docs/releases/v0.0.1.md` | Release notes for 0.0.1 (also used on GitHub) |
| `docs/releases/v0.0.2-pre1.md` | Release notes for the 0.0.2~pre1 pre-release |
| `docs/releases/v0.0.2-pre2.md` | Release notes for the 0.0.2~pre2 pre-release |
| `docs/releases/v0.0.2-pre3.md` | Release notes for the 0.0.2~pre3 pre-release |
| `docs/releases/v0.0.2.md` | Release notes for 0.0.2 (also used on GitHub) |
| `docs/releases/v0.0.3.md` | Release notes for 0.0.3 (also used on GitHub) |
| `docs/releases/v0.0.4.md` | Release notes for 0.0.4 (also used on GitHub) |
| `docs/releases/v0.0.4.1.md` | Scope and acceptance plan for the 0.0.4.1 stabilization release |
| `docs/benchmarks-vscode.md` | Anvil vs VS Code measurements and caveats |
| `prompts/masterprompt_0.0.1.md` | Original product specification (historical) |

If a reference document and this file disagree about **current status, scope, or
priorities**, this file wins. If they disagree about **security rules**, the
threat model and §2 win; report the conflict instead of guessing.
