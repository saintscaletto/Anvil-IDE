# Anvil 0.0.2 vs VS Code 1.142 — measured comparison

Measured: 2026-12-04, Ubuntu 24.04 LTS, x86_64, 16 vCPU, ext4, Xvfb
1600×1000 with software rendering. VS Code 1.142.0 (commit `6d62b1d5`),
extensions disabled and a fresh profile. Anvil 0.0.2 release build (LTO).

Reproduce with:

```bash
./scripts/build.sh release
./scripts/bench-compare.sh
```

The script is in `scripts/bench-compare.sh`; memory is summed PSS over the
process tree (`scripts/bench_memory.py`).

## Results

| Metric | Anvil 0.0.2 | VS Code 1.142 |
|---|---|---|
| Start to interactive | **869 ms** | **400 ms** (window visible) |
| Idle PSS with a project | **280 MiB** | **1014 MiB** |
| Distribution package | **1.4 MB `.deb`** | 972 MiB installed tree |
| Installed tree | **40 MiB** | 972 MiB |
| Renderer | system WebKitGTK | bundled Chromium (Electron) |
| Telemetry by default | none | product telemetry, can be disabled |

Anvil is **3.6× lighter in memory** and **~24× smaller on disk**. It is
**~2.2× slower to become interactive** in this headless setup.

## What the numbers mean — and what they do not

The startup milestones are not identical, and the difference favours VS Code:

- **Anvil:** process launch until the native shell reports the React/Monaco UI
  ready over the C++ bridge (`SMOKE_OK`). The window is already painted at that
  point, the core is connected, and the editor accepts input.
- **VS Code:** launch until an X11 window titled "Visual Studio Code" is
  visible. Electron maps its window before the extension host, language
  services, and settings are ready. With extensions disabled the gap is
  smaller, but the window is still earlier than "fully interactive".

Even with that advantage, VS Code is faster to first window. Anvil's 869 ms is
spent in WebKitGTK process startup and loading the single Monaco/React bundle
(3.6 MB). This is the known L-01 debt, targeted at 0.0.3 with a lazy bundle and
a custom URI scheme.

Memory is the more meaningful result: 280 MiB idle PSS for Anvil with a project
open versus 1014 MiB for VS Code with extensions disabled. Both include all
child processes (Anvil: shell, core, WebKit web process; VS Code: main,
renderer, GPU, utility processes).

Neither number includes clangd: Anvil starts clangd only when a C/C++ file is
opened. A full C++ session adds clangd's own memory on both sides (VS Code uses
the clangd extension in the same way).

## Disk

- Anvil `.deb`: 1.4 MB, 40 MiB installed (binaries, UI bundle, docs).
- VS Code: 972 MiB installed; the `.deb` itself is smaller than the installed
  tree, but Electron and the bundled Chromium dominate either way.
- Anvil ships no Chromium and no Node runtime; it uses the system WebKitGTK.

## Feature caveats

This is not a feature-parity claim. VS Code has an extension ecosystem, a
debugger UI, an integrated terminal, remote development, and a mature Git
client. Anvil 0.0.2 has C/C++ intelligence, themes, localization, font
selection, automatic include resolution, and a focused Git panel
(status/stage/unstage/commit/diff). Build, run, debug, and terminal are 0.0.4
work.

## Interface

Anvil 0.0.2 on the same workspace:

- `docs/screenshots/0.0.2/welcome.png` — welcome screen, dark theme
- `docs/screenshots/0.0.2/editor-dark.png` — editor, dark theme
- `docs/screenshots/0.0.2/editor-light.png` — editor, light theme
- `docs/screenshots/0.0.2/editor-high-contrast.png` — high-contrast theme
- `docs/screenshots/0.0.2/themes-picker.png` — six themes plus automatic
- `docs/screenshots/0.0.2/font-picker.png` — font names rendered in their own
  typeface
- `docs/screenshots/0.0.2/git-panel.png` — staged and changed files, commit box
- `docs/screenshots/0.0.2/ru-light-editor.png` — Russian UI

## Reproducibility notes

- Xvfb has no GPU, so both applications use software rendering. On a real
  desktop, WebKitGTK and Electron both improve, but the relative memory
  difference is driven by Chromium's process model and is expected to persist.
- Run the script on the target machine before quoting these numbers publicly.
- `docs/benchmarks.md` records the earlier Anvil-only measurements and
  methodology; this file is the direct comparison.
