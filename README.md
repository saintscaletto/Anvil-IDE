# Anvil IDE

### Forge C++ at full speed.

A C++-first desktop IDE with a native C++ core, clangd intelligence, and the
footprint of a lightweight editor. No Electron, no bundled Chromium, no
telemetry. **0.0.4 · Apache-2.0 · Ubuntu 20.04–26.04 · Astra Linux 1.7 and 2.12**

**Download:** [Anvil IDE 0.0.4 release](https://github.com/saintscaletto/Anvil-IDE/releases/tag/v0.0.4)
— one `.deb` per system, a `tar.gz` fallback, `SHA256SUMS`, and the source.

![Anvil IDE — welcome screen, dark theme](docs/screenshots/0.0.2/welcome.png)

---

## Why Anvil exists

Heavyweight C++ IDEs give you real intelligence and then charge you a gigabyte
of RAM for it. Lightweight editors start instantly and then ask you to hand-wire
`compile_commands.json`, `includePath`, and a dozen extensions before the first
squiggle makes sense.

Anvil takes a third path: **C++ intelligence is the product, not a plugin.**

- **A native C++20 core.** Workspace jail, file watching, LSP lifecycle,
  sandboxing, and security policy live in a separate native process behind a
  validated JSON-RPC contract — not in JavaScript.
- **Real clangd intelligence.** Completion, hover, definition, references,
  signature help, formatting, and diagnostics from the same engine that powers
  world-class C++ tooling.
- **A shell you can afford to run.** Monaco inside the system WebKitGTK view.
  Nothing bundled, nothing idling in the background.
- **Dependencies that resolve themselves.** Anvil reads your compile database
  and mounts your include directories read-only in the sandbox. No `includePath`
  busywork.
- **Security as architecture.** Untrusted project files, an argv-only process
  model, a workspace path jail, and clangd inside bubblewrap + seccomp with no
  network.

## The numbers

Measured on the same machine and display, VS Code 1.142 with extensions
disabled and a fresh profile. Full methodology and caveats:
[`docs/benchmarks-vscode.md`](docs/benchmarks-vscode.md). These are the 0.0.2
figures: 0.0.3 changed packaging and portability and 0.0.4 added features
without touching the editor/LSP hot path, but neither has been re-measured —
re-measurement is 0.0.5 work.

| | **Anvil 0.0.2** | VS Code 1.142 |
|---|---|---|
| Idle memory with a project (PSS) | **280 MiB** | 1014 MiB |
| Installed size | **40 MiB** | 972 MiB |
| Download | **1.4 MB `.deb`** | npm/Electron bundle |
| Renderer | **system WebKitGTK** | bundled Chromium |
| Start to interactive | 869 ms | **400 ms** (window visible) |
| Telemetry | **none** | opt-out |

Anvil is **3.6× lighter in memory** and **~24× smaller on disk**. Startup is
its known weak spot and the next performance milestone: the 869 ms is spent in
WebKitGTK process startup and loading the Monaco bundle, and the two startup
milestones are not identical (Anvil reports a ready bridge and editor; VS Code
reports a visible window). The roadmap says so plainly instead of hiding it.

## What it does today

### C++ intelligence, sandboxed

clangd runs in bubblewrap with a read-only workspace, a private cache, no
network, and a seccomp deny-list. Release builds fail closed if the sandbox is
unavailable — there is no silent unsandboxed fallback.

Hover, completion, go-to-definition, find-all-references, signature help,
formatting requests, and a Problems panel with click-to-navigate.

### Includes that just work

This is the difference users notice first. Build with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`, open the project, and dependency headers
resolve without a single setting:

- Every `compile_commands.json` in the tree is merged; a single database inside
  the workspace is handed to clangd untouched.
- Include roots under `/usr/local`, `/opt`, and safe `$HOME` folders are mounted
  read-only automatically.
- Unusual roots get a one-click banner that persists your choice.
- External build trees work through `lsp.compileCommandsPath`.
- `~/.ssh`, `~/.gnupg`, keyrings, and credential stores are never mounted and
  never suggested.

| Before | One click later |
|---|---|
| ![Unresolved headers banner](docs/screenshots/0.0.2/pending-include-banner.png) | ![Resolved](docs/screenshots/0.0.2/auto-deps-resolved.png) |

### A complete Git client in the sidebar

Branch list, switch, create and delete; staged, changed and conflicted files;
per-file and bulk stage/unstage; commit with a message; a side-by-side diff
editor with hunk- and line-level staging; history, per-file blame; stash; merge
and rebase with conflict handling — without leaving the editor.

![Git panel](docs/screenshots/0.0.2/git-panel.png)

Repository hooks, fsmonitor, external diff drivers, textconv, commit signing,
and clean/smudge filters cannot execute; a repository that defines a process
filter is refused.

### Git over the network, on your terms

Clone, fetch, pull, push and remote management. Every network action is
explicit: it names the exact command, remote and refspec in a confirmation
dialog, runs in the foreground, and never retries on its own. There is no
background fetch, no polling, no telemetry.

Credentials stay out of Anvil: Git uses its own configured credential helper, or
Anvil's helper writes the token to the system keyring through the Secret Service
and Anvil never sees it again. Remote URLs with embedded credentials are
refused.

### Navigation that keeps up

A symbol outline for the open file, Go to Symbol in File (`Ctrl+Shift+O`) and in
Workspace (`Ctrl+T`), rename with a preview of every line it will change, and
references grouped by file.

### Make it yours

Six themes — Anvil Dark, Light, High Contrast, Monokai, Dracula, Nord — plus
automatic system following. Every theme has a matching Monaco theme and meets
WCAG AA contrast for UI text.

![Theme picker](docs/screenshots/0.0.2/themes-picker.png)

UI and editor font family, size, line height, and ligatures. The picker renders
**every family name in its own typeface**, with a live sample and a search
field.

![Font picker](docs/screenshots/0.0.2/font-picker.png)

### English and Russian

Instant switching with `Automatic (system)`, English, and Русский. Typed
dictionaries, pluralization, localized dates, and `<html lang>`. Diagnostics
and logs stay in the language of the tool that produced them.

![Editor, Russian UI](docs/screenshots/0.0.2/ru-light-editor.png)

| Dark | Light |
|---|---|
| ![Editor, dark theme](docs/screenshots/0.0.2/editor-dark.png) | ![Editor, light theme](docs/screenshots/0.0.2/editor-light.png) |

![Editor, high contrast](docs/screenshots/0.0.2/editor-high-contrast.png)

### The rest of the workshop

Command palette (30+ commands), quick open by file name, breadcrumbs, tabs with
crash-safe state restore, atomic conflict-aware saves, external-change
detection, an output channel, security status, and a full settings modal.

## Install

One package per supported system, and every file name states which system it is
for:

```bash
sudo apt install ./anvil_0.0.4-6_ubuntu_20_04_amd64.deb   # Ubuntu 20.04
sudo apt install ./anvil_0.0.4-6_ubuntu_22_04_amd64.deb   # Ubuntu 22.04
sudo apt install ./anvil_0.0.4-6_ubuntu_24_04_amd64.deb   # Ubuntu 24.04
sudo apt install ./anvil_0.0.4-6_ubuntu_26_04_amd64.deb   # Ubuntu 26.04
sudo apt install ./anvil_0.0.4-6_astra_1_7_amd64.deb      # Astra Linux 1.7
sudo apt install ./anvil_0.0.4-6_astra_2_12_amd64.deb     # Astra Linux 2.12
anvil ~/src/my-project
```

Each `.deb` declares the library names its own system really has — `libgtk-3-0`
on 20.04 and 22.04, `libgtk-3-0t64` on 24.04 and 26.04, `libspdlog1` vs
`libspdlog1.12-fmt9` — because it is packaged inside that system by
`dpkg-shlibdeps`, not by a hardcoded list. x86_64.

Other distributions: untar the `anvil-0.0.4-ubuntu_20_04-x86_64.tar.gz` fallback
and run `bin/anvil`. It carries no `libspdlog` dependency (spdlog is compiled in)
and needs only glibc ≥ 2.31, GTK 3 and WebKitGTK 4.0 — which Debian 12, Fedora
and Arch provide. It is a fallback, not a supported matrix: the command line,
`--self-test` and the GUI are verified there.

**Astra Linux 1.7 (Smolensk) and 2.12 (Orel) are supported.** Neither ships a
C++20 compiler, so their packages are assembled from binaries built on Ubuntu
20.04. Astra 2.12's WebKitGTK 2.18 required the UI bundle to be rewritten at
build time (regular expressions) and shimmed at runtime (`ResizeObserver`,
`queueMicrotask`, `MediaQueryList` listeners, `AbortController`, …); 1.7 ships
WebKitGTK 2.36 and needs less of that.

apt pulls in the recommended runtime: `bubblewrap`, `clangd-18`, `gdb` or
`lldb`, `git`, `cmake`, `ninja-build`.

On 24.04 and 26.04 the package installs an AppArmor profile that grants
`userns` to **Anvil's own binaries only**, because those releases restrict
unprivileged user namespaces. It never touches `/usr/bin/bwrap` or any other
shared executable: an earlier 0.0.4 build did, replaced the distribution's own
profile, and broke the desktop, so that is now a hard packaging invariant. If
user namespaces are blocked entirely, the language server is refused rather
than run unsandboxed, and Security Status explains why.

Prefer to build it yourself? [`docs/BUILD.md`](docs/BUILD.md).

## How it is built

```
React + Monaco (WebKitGTK web process)
        │ window.webkit.messageHandlers.anvil
        ▼
C++ shell (GTK window, native dialogs, core supervisor)
        │ newline-delimited JSON-RPC over pipes
        ▼
C++ core (workspace jail, fs, watcher, LSP, Git, security)
        │ bubblewrap + seccomp
        ▼
clangd
```

- **Core** — C++20, no GUI dependency, testable through `anvil-core --stdio`.
- **Shell** — thin GTK3/WebKitGTK host; replaceable without touching the core.
- **UI** — React 18, TypeScript, Zustand, Monaco.
- **Contract** — every IPC method has a typed validator; every path is
  workspace-relative and canonicalised.

More: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) and
[ADR-0001](docs/adr/0001-native-cpp-shell.md) on the native shell decision.

## Security posture

- Workspace path jail with symlink-escape rejection; workspace roots are
  mediated by the native shell, never chosen by the UI.
- No `system()`, `popen()`, or `sh -c`: every process is started with an argv
  array and a minimal explicit environment.
- clangd under bubblewrap + seccomp: read-only workspace, private cache, no
  network.
- Git spawned with hooks, fsmonitor, external diff, textconv, signing, and
  repository filters neutralised; process filters refused.
- Strict CSP, packaged local assets, no remote content, no telemetry, no
  secrets in settings or logs.
- Audit log for every spawn and every include-root decision, with redaction.

Full threat model: [`docs/security/threat-model.md`](docs/security/threat-model.md).

## Roadmap

**0.0.2 — shipped 2026-12-04.** Six themes, font picker, Russian/English UI,
automatic include resolution, Git panel, benchmarks.

**0.0.3 — released 2026-12-07.** One project, six systems: a `.deb` per target
(Ubuntu 20.04–26.04, Astra Linux 1.7 and 2.12), each built and smoke-tested
inside its own userland, plus a `tar.gz` fallback and a CI matrix that builds
every target on every push.

**0.0.4 — released 2026-12-08.** Theme: *work in the editor, not around it*.
A complete Git client with network operations and credential handling, plus
code navigation:

- Local Git: branch switching, creation and deletion; hunk- and line-level
  staging and unstaging in a side-by-side diff editor; history and blame;
  stash; merge/rebase with explicit confirmation and conflict resolution;
  status refreshed from the file watcher.
- **Network Git:** clone, fetch, pull, push, and remote management. Every
  network action is explicit, foreground, and confirmed with its exact
  remote/refspec; there is no background fetch.
- **Credentials done properly:** Git's credential helper, or libsecret through
  D-Bus when it is present. Anvil never receives a password on the network
  path, never writes a token to JSON or logs, and refuses URLs with embedded
  credentials.
- Navigation: symbol outline, Go to Symbol in File and Workspace, rename with a
  preview, and reference search grouped by file.

**0.0.4.1 — in preparation.** A short stabilization release between 0.0.4 and
0.0.5, scoped to ten owner-reported defects and usability gaps:

- clangd include resolution for Eigen and the standard library;
- discovery of every Git repository inside the opened workspace;
- Git change markers in the editor and diff-on-click in the Git panel;
- `anvil .` returning the terminal prompt while the IDE stays open;
- resizable sidebar and right panel with persisted widths;
- a VS Code-style Git panel with branches at the bottom, switching, creation,
  merge, and rebase;
- a borderless/fullscreen window without the OS title bar;
- a readable, tree-like Structure/Outline panel;
- a documented and checked keyboard/navigation reference;
- opt-in, previewed, redacted bug reports that open a GitHub issue.

See [`docs/releases/v0.0.4.1.md`](docs/releases/v0.0.4.1.md) for the full scope,
acceptance criteria, and verification matrix.

**0.0.5 — speed and breadth.**

- Startup under 500 ms and a full C++ stack under 300 MiB: lazy Monaco, a
  custom `anvil://` URI scheme, and clangd index tuning.
- More languages through the same sandboxed LSP manager: Rust and Python first.

**0.0.6 — agent and interface refresh.**

- The Codewhale agent, with a provider interface for other agents later and an
  `ask / auto / full access` switch that is visible and never raised silently.
- A deliberate pass over the interface: one icon set, consistent labels in both
  languages, spacing, empty states, and dialogs — without changing the layout
  or the design language.

Later: build/run/debug, integrated terminal, plugin SDK. The living plan,
including the definition of 1.0, is [`PROJECT.md`](PROJECT.md).

## Troubleshooting

**`<string>` / `std::` shown as errors on every file.** The editor is telling
you clangd has no C++ standard-library paths. Anvil passes `--query-driver` from
`compile_commands.json` automatically, so this normally means the project has no
compile database (`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) or the compiler it names
lives outside the system directories. Point the setting at your compiler
(`/usr/bin/c++`) and reload:

```json
{ "lsp.queryDriver": "/usr/bin/c++" }
```

This is the one case where a clangd older than your GCC cannot find the
toolchain by itself (clangd 18 with GCC 15, for example).

**The window aborts on startup with a GTK `image-missing` assertion.** That was
0.0.4-1, which shipped an AppArmor profile for `/usr/bin/bwrap` and broke
sandboxed image loaders system-wide. Upgrade to 0.0.4-3; if a machine is stuck,
`sudo apparmor_parser -R /etc/apparmor.d/anvil-bwrap` and
`sudo rm -f /etc/apparmor.d/anvil-bwrap` restores it without reinstalling
GNOME.

**"WebKitWebProcess unexpectedly stopped" after closing Anvil.** That was
0.0.4-3: its AppArmor profile also confined the shell, so the whole WebKit
process tree inherited the label, and the shell exited before WebKit finished
tearing down. 0.0.4-4 confines only `anvil-core` and waits for the web process.
Upgrade; on a machine that cannot, unloading the old profiles is enough:

```bash
sudo apparmor_parser -R /etc/apparmor.d/anvil
sudo rm -f /etc/apparmor.d/anvil
```


## Known limitations

- Startup is above the 500 ms goal; memory is already below the 300 MiB target.
- No build/run, debugger, integrated terminal, plugin SDK, or AI yet. Those
  panels state their phase instead of pretending to work.
- Git requires the workspace to be the repository root; opening a subdirectory
  of a repository reports no repository instead of operating on files above the
  workspace.
- Anvil never fetches in the background, so ahead/behind counts change only
  after a fetch you triggered.
- 20.04 is ESM-only since April 2025: the package installs and runs, but
  Canonical no longer ships free security updates for that release.
- The 20.04 package links libstdc++ statically (about 1.5 MB) so it does not
  require a newer runtime than 20.04 provides.
- Native GTK file dialogs follow the system locale, not the in-app language.
- The APT repository in `dist/` uses a demonstration key; do not publish it.

## Build and test

```bash
./scripts/build-distro-matrix.sh   # every .deb, each in its own release
./scripts/test.sh                  # 102 core/security/integration tests
./scripts/test-clangd.sh           # real clangd: hover, definition, completion
./scripts/test-nav-clangd.sh       # real clangd: outline, references, rename
./scripts/test-git-network.sh      # HTTPS push via the keyring, no token leak
./scripts/test-git-refresh.sh      # status reflects an external change < 1 s
                                   #   (--isolated starts its own keyring)
./scripts/build.sh release         # release binaries + UI bundle
./scripts/build-deb.sh             # this release's .deb, SBOM, signed APT repo
./scripts/smoke-deb.sh dist/ubuntu_20_04/anvil_0.0.4-1_ubuntu_20_04_amd64.deb
./scripts/build-tarball.sh         # non-Debian fallback
./scripts/check-glibc-symbols.sh ubuntu_20_04 build/release/shell/anvil
./scripts/bench-compare.sh         # Anvil vs VS Code (needs Xvfb + code)
```

UI gates: `npm run typecheck`, `npm run build`, `npm run check:contrast`,
`npm run check:i18n`, `npm run check:compat` (the last one rejects syntax that
WebKitGTK 4.0's JavaScriptCore cannot parse).

The release artifacts come from `scripts/build-distro-matrix.sh`, not from the
developer's machine: the same command produces the 20.04, 22.04, 24.04 and
26.04 packages whether you run it on 26.04 or on 22.04.

## Project documents

| Document | Contents |
|---|---|
| [`PROJECT.md`](PROJECT.md) | Single source of truth: architecture, invariants, roadmap, bugs, improvements |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Components, IPC, data flows |
| [`docs/security/threat-model.md`](docs/security/threat-model.md) | Threats and mitigations |
| [`docs/BUILD.md`](docs/BUILD.md) | Build, sysroot fallback, packaging |
| [`docs/benchmarks.md`](docs/benchmarks.md) | Anvil's own measurements |
| [`docs/benchmarks-vscode.md`](docs/benchmarks-vscode.md) | Head-to-head with VS Code |
| [`docs/releases/v0.0.3.md`](docs/releases/v0.0.3.md) | 0.0.3 release notes |
| [`docs/RELEASE-READINESS.md`](docs/RELEASE-READINESS.md) | What automation proves, and what a human must still confirm |
| [`docs/releases/v0.0.2.md`](docs/releases/v0.0.2.md) | 0.0.2 release notes |

## License

Apache-2.0. See [LICENSE](LICENSE). Bundled Monaco, React, React DOM, and
Zustand are MIT-licensed; notices are in the package copyright file.
