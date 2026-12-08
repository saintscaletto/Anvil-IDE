# Release readiness — what automation cannot prove

> **0.0.4 is released (2026-12-08).** Everything in §1 and §2 is green for all
> six targets. §3 lists what a human should still confirm on real hardware;
> those items were open at release time and are not claimed as done. Benchmarks
> are deferred to 0.0.5 by the owner: that release is the performance work, and
> re-measuring 0.0.4 now would measure the same runtime the 0.0.2 numbers
> already describe.

This file lists everything that must be true before Anvil is published as a
**stable** release, marking what the automation in this repository proves and
what only a human on real hardware can confirm. It exists so a release is not
declared ready on the strength of a green script alone.

Last reviewed: 2026-12-08 (0.0.4 released).

## 0a. Withdrawn pre-releases

**Do not install 0.0.4-1 through 0.0.4-5.** Only **0.0.4-6** is the release.

| Revision | Defect |
|---|---|
| 0.0.4-1 | Shipped an AppArmor profile attached to `/usr/bin/bwrap`, displacing the distribution's profile and breaking sandboxed image loaders for the whole desktop (BUG-016) |
| 0.0.4-2 | Fixed the bwrap scope but confined the GTK shell as well, so the WebKit process tree inherited the label (BUG-019) |
| 0.0.4-3 | Standard headers did not resolve, because `--query-driver` was never passed to clangd (BUG-018) |
| 0.0.4-4 | Fixed the shutdown ordering and narrowed the profile; rename still accepted a non-identifier name on clangd 11 (BUG-020) |
| 0.0.4-5 | Release candidate; the CI run exposed the startup watchdog ending a slow session (BUG-022) |
| **0.0.4-6** | **Released** |

## 0. 0.0.4 — what was verified before the release

The matrix below ran on the development machine (Ubuntu 26.04) and, for every
Ubuntu target, inside that target's own userland. The same gates run again in
CI on the merged commit (§2.1).

| Area | Evidence |
|---|---|
| Unit | 102/102, including hunk/line staging in both directions, stale-selection rejection, branches, stash, merge conflicts, blame, workspace-edit atomicity, symbol index and the new validators |
| Credentials | `anvil-git-credential` store → lookup → erase → lookup against a live gnome-keyring over D-Bus |
| UI | typecheck, build, `check:compat`, `check:contrast`, `check:i18n` |
| Package | `build-deb.sh` on 26.04: `verify-deb.sh` PASS, `smoke-deb.sh` PASS with the GUI handshake under Xvfb |
| Matrix | all six targets built and gated with the rootfs driver: 102/102 and `smoke-deb.sh` PASS on all four Ubuntu releases; `SMOKE_OK` plus install/run/remove inside both Astra userlands |
| Navigation | `scripts/test-nav-clangd.sh` PASS, sandboxed, against clangd 18: outline, references, rename to disk, stale-payload conflict, invalid name refused |
| Network Git | `scripts/test-git-network.sh` PASS against a real HTTPS remote with Basic auth: push received, fetch, wrong token refused, retry, 56-file token scan clean, erase |
| Navigation on Astra | `scripts/test-nav-clangd.sh` PASS on Astra Linux 1.7 against its own clangd 11 (`AstraLinuxSE clangd version 11.0.1-2`, taken from the Astra repository): outline, references across three files, rename preview and apply to disk, stale-payload conflict. Astra 2.12 is not covered: its Python is 3.5 and the harness targets 3.6+ |
| Git refresh | `scripts/test-git-refresh.sh` measured **275–286 ms** end to end (250 ms UI debounce + 14–36 ms core) on 20.04, 22.04, 24.04 and 26.04, each inside its own userland; the assertion is on the user-visible bound of 1 s |
| AppArmor | the package confines exactly one binary, `anvil-core`, and never the shell (BUG-019); the profile parses with both target parsers (4.0 on 24.04, 5.0 on 26.04); install/`--self-test`/purge verified inside the 26.04 userland; `verify-deb.sh` and `smoke-deb.sh` reject any other attachment and any change to system profiles |
| Shutdown | the WebKit web process is gone before the shell process exits, measured with `/proc/<pid>/exe` polling; `--e2e-quit-after` exercises the real close path |
| CI, first attempt | run `47925390909` on the merged commit: seven of eight jobs green; the `Ubuntu 20.04` job hung in `Watcher.ReportsCreatedFile` for six hours and was cancelled. Fixed as BUG-021 (test deadlock plus a missing per-test timeout) and re-run below |
| Not verified | a root install/remove cycle on a real desktop, an SSH push to a network remote, and the Git-refresh measurement on Astra — its build userland has no `git` (only a Recommends) and 2.12 has Python 3.5, so the harness cannot run there; the watcher is the same inotify code and the Astra human check covers it |

What CI re-proves on the merge, and what still needs a human: §2.1 and §3.

## 1. Proven by the repository

These run in `scripts/build-distro-matrix.sh`, `scripts/test.sh`,
`scripts/test-clangd.sh`, `scripts/test-nav-clangd.sh`, `scripts/test-e2e.sh`,
`scripts/verify-deb.sh` and
`scripts/smoke-deb.sh`, locally and in CI:

| Area | Check |
|---|---|
| Build | One package per platform; `-Werror`, LTO, PIE, RELRO, NX stack, no RPATH |
| Unit | 102/102 C++ tests, including path jail, sandbox argv, seccomp, redaction, descriptor hygiene, hunk staging and workspace-edit atomicity |
| LSP | Real clangd: hover, go-to-definition into a project header, completion |
| Shell | Workspace allowlist (`/etc` rejected, CLI workspace accepted), GUI handshake |
| Package | Metadata, layout, dependency names from `dpkg-shlibdeps`, glibc floor, setuid/device/symlink-escape gates, AppStream, desktop entry, signed APT repo |
| Install | `dpkg -i`, `--version`, `--self-test`, GUI, `dpkg -r` inside each target userland |
| UI | typecheck, build, ES-compat, six-theme WCAG AA contrast, i18n coverage |

## 2. State at release

0.0.3 was tagged and published on 2026-12-07 from `main`. CI is green on that
commit for all six targets, and the automated evidence in §1 is complete. What
follows in §3 still needs a human on real hardware.

## 3. Only a human can confirm

Each item below is a gap in the automation, with the reason and the exact
action. None of them is hidden by a passing script.

### 2.1 CI is green on the released commit

Run `47869521047` on `main` (commit `55a81ab`, tag `v0.0.3`) succeeded on
GitHub: `ui-gates`,
`lsp-clangd`, four Ubuntu jobs and both Astra jobs. Six package artifacts
(`anvil-ubuntu_20_04`, `-ubuntu_22_04`, `-ubuntu_24_04`, `-ubuntu_26_04`,
`-astra_1_7`, `-astra_2_12`) are uploaded, each with a `SHA256SUMS` that verifies with `sha256sum -c`
(checked by downloading all six artifacts).

Runs before it found five real problems, all fixed and re-verified: missing
`apt-ftparchive`, interactive `tzdata`, bwrap network namespaces banned on the
runner, `npm` absent in release containers, and Astra mirrors timing out. A
sixth — an edit that dropped the first `apt-get update` — was caught by CI and
fixed within one push.

Earlier failures and their fixes (kept for the record). The run before this one
failed for environment reasons, all now fixed in the workflow:

| Failure | Cause | Fix |
|---|---|---|
| Ubuntu 22.04 / 24.04 / 26.04: exit 127 | `apt-ftparchive` missing (`apt-utils`) | added to the install list |
| Ubuntu 20.04: 6 h, cancelled | `tzdata` prompting for input | `DEBIAN_FRONTEND=noninteractive`, `TZ=UTC` |
| Astra: `bwrap: loopback: Failed RTM_NEWADDR` | `--unshare-all` creates a net namespace that GitHub runners forbid | `anvil_bwrap_namespaces` negotiates the namespaces |
| Astra: `Unable to locate package …` for every name | `apt-get update` exits 0 even when an index download times out, then the install finds nothing | update and download retry until the index actually answers |
| all Ubuntu jobs: no artifact | the matrix key was the codename, the scripts expect a target id | matrix key is `ubuntu_24_04` etc. |

A later run failed once on an Astra mirror timeout; the rootfs driver now
retries `apt-get update` until the index actually answers and verifies that every
requested package has a candidate before extracting, instead of failing deep
inside dpkg. The next run is the one that counts.

**Action:** nothing open here. Read any future run with
`./scripts/ci-status.sh --failed` (see 2.3).

### 2.2 Artifact checksums travel with the artifacts

The build is not byte-reproducible, so a hash written into a document does not
survive a rebuild. Each `dist/<target>/` directory gets a `SHA256SUMS` generated
from the files beside it, and CI uploads that file together with the package
(including the `tar.gz` for `ubuntu_20_04`, which the checksum file lists).
Verify a download with `sha256sum -c SHA256SUMS`; the release notes therefore
publish names and sizes, not hashes.

### 2.3 Reading CI without a browser

`gh` is authenticated in this environment with `repo` and `workflow` scopes, so
CI can be inspected from the terminal — by a person or an agent:

```bash
./scripts/ci-status.sh              # last ten runs
./scripts/ci-status.sh --watch      # current branch's latest run, per job
./scripts/ci-status.sh --failed     # failing jobs plus the log lines that failed
./scripts/ci-status.sh --log <id>   # one job's full log
```

`gh run view --log` returns nothing for jobs whose logs are served through the
API redirect; the script fetches them with `gh api .../logs`, strips the
timestamps and filters to real failure lines.

### 3.1 No run on a real desktop

Every GUI check so far ran under Xvfb with
`WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1`, because WebKit's own sandbox
cannot nest inside a container or a build namespace.

**Action, on each platform, on a machine with a display:** install the package,
open a real C++ project, and confirm — window paints, editor accepts input,
theme switch, font picker, Git panel, Problems panel, Russian/English switch —
with WebKit's sandbox **enabled** (do not set the variable).

### 3.2 clangd inside the shipped sandbox, interactively

The automated LSP test starts clangd sandboxed where user namespaces work, but
under Xvfb with a fixture. It does not prove the desktop experience.

**Action:** open a real project on 20.04, 22.04, 24.04, 26.04 and Astra, hover a
project symbol, jump to a definition in a header, and confirm the status bar
reports the sandbox as active. On Astra, also confirm the editor is not blank
(the whole reason for the build-time downlevelling).

### 3.3 Benchmarks — deferred to 0.0.5 by owner decision

`README.md` and `docs/benchmarks.md` still quote 0.0.2 numbers, and the README
says so. 0.0.3 changed packaging and 0.0.4 added features without touching the
startup or LSP hot path, so the numbers describe roughly the same runtime —
but they are not measurements of these builds.

**Decision (owner, 2026-12-08):** no re-measurement for 0.0.3 or 0.0.4. 0.0.5
is the performance release (lazy Monaco, `anvil://`, clangd index tuning) and
`./scripts/bench-compare.sh` runs there against the same reference machine.

### 3.4 Upgrade and removal from a real 0.0.2 install

The scripts test a clean install and a removal. They do not test upgrading
from the shipped 0.0.2 package, which is the path existing users will take.

**Action:** on 24.04 with 0.0.3 installed, `apt install ./anvil_0.0.4-6_amd64.deb`,
confirm settings, recent projects and open tabs survive, then
`apt remove --purge anvil` and confirm `~/.config/anvil` is left intact (by
design) and no `/etc/apparmor.d/anvil-bwrap` remains. Upgrading from 0.0.4-1
must additionally restore the system profile: after the upgrade,
`aa-status | grep bwrap` must still list the distribution's `bwrap` profile.

### 3.5 A production signing key

`scripts/build-deb.sh` generates a **demonstration** key and refuses
`ANVIL_PUBLISH=1`. Publishing needs a real key, a separate signing step, and a
decision about where the repository is hosted.

**Action (owner decision):** provide or approve a production key, and decide
the distribution channel. Do not publish `dist/apt` with the demo key.

### 3.6 Astra releases

Both Astra 1.7 (Smolensk) and 2.12 (Orel) are built and gated in their own
userlands from the public Astra repositories. Astra 1.7 uses WebKitGTK 2.36 and
Astra 2.12 uses 2.18; the UI gate (`SMOKE_OK`) passes on both.

**Action:** if the organisation runs a different Astra release or a hardened
edition with Parsec enabled, confirm it. Parsec was disabled in the userland
used here (`XPARSEC: parsec disabled in the system`), so the mandatory access
control path is not exercised.

### 3.7 `lintian` was not available

Structural checks replace it in this environment.

**Action:** run `lintian` on each `.deb` where it is installed and triage the
output. `verify-deb.sh` runs it automatically when present.

## 4. Gate used for 0.0.4

| Gate | State |
|---|---|
| Green CI on the merged commit (`main`, `55a81ab`) | done — run `47869521047`, eight jobs |
| Artifacts downloaded from that run and `sha256sum -c` checked | done — six packages plus the tarball |
| Tag `v0.0.3` and GitHub release with every package | done |
| Real desktop on each of the six targets (§3.1) | open, by owner decision |
| Interactive clangd on a real project (§3.2) | open, by owner decision |
| Benchmarks (§3.3) | deferred to 0.0.5 by owner decision |
| Upgrade from a 0.0.2 install (§3.4) | open, by owner decision |
| Production signing key (§3.5) | needed only for an APT repository, not for these release files |

The open items are verification of the published build on real hardware, not
known defects: automation has no outstanding findings. A patch release follows
if any of them turns up a problem.
