# Release readiness — what automation cannot prove

This file lists everything that must be true before Anvil is published as a
**stable** release, marking what the automation in this repository proves and
what only a human on real hardware can confirm. It exists so a release is not
declared ready on the strength of a green script alone.

Last reviewed: 2026-12-06 (0.0.3).

## 1. Proven by the repository

These run in `scripts/build-distro-matrix.sh`, `scripts/test.sh`,
`scripts/test-clangd.sh`, `scripts/test-e2e.sh`, `scripts/verify-deb.sh` and
`scripts/smoke-deb.sh`, locally and in CI:

| Area | Check |
|---|---|
| Build | One package per platform; `-Werror`, LTO, PIE, RELRO, NX stack, no RPATH |
| Unit | 79/79 C++ tests, including path jail, sandbox argv, seccomp, redaction, descriptor hygiene |
| LSP | Real clangd: hover, go-to-definition into a project header, completion |
| Shell | Workspace allowlist (`/etc` rejected, CLI workspace accepted), GUI handshake |
| Package | Metadata, layout, dependency names from `dpkg-shlibdeps`, glibc floor, setuid/device/symlink-escape gates, AppStream, desktop entry, signed APT repo |
| Install | `dpkg -i`, `--version`, `--self-test`, GUI, `dpkg -r` inside each target userland |
| UI | typecheck, build, ES-compat, six-theme WCAG AA contrast, i18n coverage |

## 2. Only a human can confirm

Each item below is a gap in the automation, with the reason and the exact
action. None of them is hidden by a passing script.

### 2.1 CI has never run

The workflow is committed and syntactically valid, but no run has happened —
GitHub Actions is not reachable from the environment where 0.0.3 was built.

**Action:** push `devel/0.0.3`, open the Actions tab, run `distro-matrix`.
Expect five artifacts (`anvil-focal`, `-jammy`, `-noble`, `-resolute`,
`-astra`). Any failure there is real and must be fixed before publishing.

### 2.2 No run on a real desktop

Every GUI check so far ran under Xvfb with
`WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1`, because WebKit's own sandbox
cannot nest inside a container or a build namespace.

**Action, on each platform, on a machine with a display:** install the package,
open a real C++ project, and confirm — window paints, editor accepts input,
theme switch, font picker, Git panel, Problems panel, Russian/English switch —
with WebKit's sandbox **enabled** (do not set the variable).

### 2.3 clangd inside the shipped sandbox, interactively

The automated LSP test starts clangd sandboxed where user namespaces work, but
under Xvfb with a fixture. It does not prove the desktop experience.

**Action:** open a real project on 20.04, 22.04, 24.04, 26.04 and Astra, hover a
project symbol, jump to a definition in a header, and confirm the status bar
reports the sandbox as active. On Astra, also confirm the editor is not blank
(the whole reason for the build-time downlevelling).

### 2.4 Benchmarks for 0.0.3

`README.md` and `docs/benchmarks.md` still quote 0.0.2 numbers.

**Action:** run `./scripts/bench-compare.sh` on the reference machine for the
0.0.3 build and update both documents. Startup and memory are the two numbers
users compare against VS Code.

### 2.5 Upgrade and removal from a real 0.0.2 install

The scripts test a clean install and a removal. They do not test upgrading
from the shipped 0.0.2 package, which is the path existing users will take.

**Action:** on 24.04 with 0.0.2 installed, `apt install ./anvil_0.0.3-1_amd64.deb`,
confirm settings, recent projects and open tabs survive, then
`apt remove --purge anvil` and confirm `~/.config/anvil` is left intact
(by design) and the AppArmor profile is removed.

### 2.6 A production signing key

`scripts/build-deb.sh` generates a **demonstration** key and refuses
`ANVIL_PUBLISH=1`. Publishing needs a real key, a separate signing step, and a
decision about where the repository is hosted.

**Action (owner decision):** provide or approve a production key, and decide
the distribution channel. Do not publish `dist/apt` with the demo key.

### 2.7 Astra is validated against 2.12 only

The package runs on Astra 2.12 (Orel), verified in a userland assembled from
the public `orel` repository. Astra 1.7 (`smolensk`) was not tested and is not
claimed.

**Action:** confirm which Astra releases the organisation actually runs. If 1.7
matters, it needs its own userland and its own run of the matrix.

### 2.8 `lintian` was not available

Structural checks replace it in this environment.

**Action:** run `lintian` on each `.deb` where it is installed and triage the
output. `verify-deb.sh` runs it automatically when present.

## 3. Recommended gate before publishing

1. Green CI run on `devel/0.0.3`.
2. Section 2.2 and 2.3 signed off by a human on each of the five platforms.
3. Benchmarks updated (2.4).
4. Upgrade test (2.5) done on at least one platform.
5. Production key decided (2.6).
6. Only then: merge `devel/0.0.3` into `main`, tag `v0.0.3`, and publish.

Until items 1–3 are done, the honest label for this build is
**`0.0.3~beta1`**, not a stable release.
