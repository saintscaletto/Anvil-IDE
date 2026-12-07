# Building Anvil 0.0.4

## Supported platforms

Targets are named by system and version. Ubuntu codenames (`focal`, `noble`) and
Astra codenames (`smolensk`, `orel`) are accepted as input aliases on the command
line, but never appear in a path or a file name.

| System | Target | Package | WebKitGTK | glibc floor |
|---|---|---|---|---|
| Ubuntu 20.04 LTS | `ubuntu_20_04` | `dist/ubuntu_20_04/anvil_0.0.4-1_ubuntu_20_04_amd64.deb` | 4.0 | 2.31 |
| Ubuntu 22.04 LTS | `ubuntu_22_04` | `dist/ubuntu_22_04/anvil_0.0.4-1_ubuntu_22_04_amd64.deb` | 4.1 | 2.35 |
| Ubuntu 24.04 LTS | `ubuntu_24_04` | `dist/ubuntu_24_04/anvil_0.0.4-1_ubuntu_24_04_amd64.deb` | 4.1 | 2.39 |
| Ubuntu 26.04 LTS | `ubuntu_26_04` | `dist/ubuntu_26_04/anvil_0.0.4-1_ubuntu_26_04_amd64.deb` | 4.1 | 2.43 |
| Astra Linux 1.7 (Smolensk) | `astra_1_7` | `dist/astra_1_7/anvil_0.0.4-1_astra_1_7_amd64.deb` | 4.0 | 2.28 (repack) |
| Astra Linux 2.12 (Orel) | `astra_2_12` | `dist/astra_2_12/anvil_0.0.4-1_astra_2_12_amd64.deb` | 4.0 | 2.24 (repack) |
| Debian 12+, Fedora, Arch | — | `dist/ubuntu_20_04/anvil-0.0.4-ubuntu_20_04-x86_64.tar.gz` | 4.0 | 2.31 |
| Other architectures, Windows, macOS | — | not planned | | |

One source tree produces every package. Each is configured, compiled, tested,
packaged and smoke-tested **inside the userland it targets**, so
`dpkg-shlibdeps` records that system's real dependency names
(`libgtk-3-0` vs `libgtk-3-0t64`, `libspdlog1` vs `libspdlog1.12-fmt9`) and no
binary requires a `GLIBC_*` symbol newer than the system ships.

The two Astra releases cannot compile the tree (see the Astra section); their
packages are assembled from portable binaries built inside the Ubuntu 20.04
userland.

## The rule that keeps the matrix honest

**Your development machine's release must not decide what the release artifacts
contain.**

- `scripts/build.sh` and `scripts/build-deb.sh` detect the system they are
  running in and build for it; `build-deb.sh` refuses to package for a system
  other than the one it runs on.
- `scripts/build-distro-matrix.sh` is the only supported way to produce a
  release set. It builds every target, each in its own userland.
- `.github/workflows/distro-matrix.yml` runs the same thing on a push to
  `main` (a merge), on a pull request against `main`, and on demand. It does
  not run for every commit on a branch: verify branch work locally with
  `scripts/build-distro-matrix.sh --driver rootfs`, which needs only bubblewrap.

Developing on 26.04 is fine: run `scripts/build-distro-matrix.sh` and the
artifacts are built on 20.04-based, 22.04-based, and so on, regardless of the
host.

## Quick start: build every package

```bash
./scripts/build-distro-matrix.sh                        # every target
./scripts/build-distro-matrix.sh ubuntu_24_04 astra_1_7 # a subset
# aliases are accepted: 24.04, noble, focal, smolensk, orel, astra_1_7 …
```

The driver is picked automatically:

| Driver | Needs | Used when |
|---|---|---|
| `container` | `podman` or `docker` | preferred; CI uses this for Ubuntu |
| `rootfs` | `bubblewrap` (unprivileged user namespaces) | no container runtime available |
| `host` | a supported host | quick local check of one native target only |

Force one with `--driver rootfs` (or `ANVIL_DRIVER=rootfs`).

Outputs:

```
dist/ubuntu_20_04/anvil_0.0.4-1_ubuntu_20_04_amd64.deb
dist/ubuntu_20_04/sbom.json
dist/ubuntu_20_04/apt/          signed local APT repository for this target
dist/ubuntu_20_04/SHA256SUMS
dist/ubuntu_22_04/...  dist/ubuntu_24_04/...  dist/ubuntu_26_04/...
dist/astra_1_7/...     dist/astra_2_12/...
build/matrix/logs/<target>.log
```

`SHA256SUMS` is regenerated from the artifacts present in the directory; it is
never appended to.

### The rootfs driver

On a machine without root and without a container runtime, the rootfs driver
assembles the target userland from that system's own packages:

1. `apt-get` resolves the build dependency closure against the target's
   indexes;
2. the `.deb` payloads are unpacked and merged-/usr is recreated;
3. `dpkg` registers them inside a `bwrap` user namespace where uid 0 maps to
   the calling user;
4. the build, tests, packaging and smoke test run in that namespace.

Nothing is installed on the host and no root is required. The first run per
target downloads the closure (roughly 350–400 MB, mostly WebKitGTK development
packages) into `build/matrix/<target>/rootfs-work/archives`; later runs reuse
it. A marker recording a hash of the package list rebuilds the userland when
that list changes, so adding a package (clangd, apparmor) cannot be silently
ignored.

## Build one target by hand

Inside the system you are targeting:

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  nlohmann-json3-dev libspdlog-dev libgtest-dev \
  libwebkit2gtk-4.1-dev libgtk-3-dev libfontconfig1-dev \
  nodejs npm dpkg-dev

./scripts/build.sh release       # release binaries + UI bundle
./scripts/build-deb.sh           # package for this target only
./scripts/verify-deb.sh dist/ubuntu_24_04/anvil_0.0.4-1_ubuntu_24_04_amd64.deb
```

On Ubuntu 20.04 the compiler is `g++-10` (the default GCC 9 has no
`std::jthread`):

```bash
sudo apt install g++-10 gcc-10
CC=gcc-10 CXX=g++-10 ./scripts/build.sh release
```

`scripts/build.sh` already selects `gcc-10`/`g++-10` for `ubuntu_20_04`, and
links that build against a static libstdc++ so users do not need a newer runtime
than 20.04 provides. The static archive is linked with
`-Wl,--exclude-libs,ALL`: a statically linked libstdc++ must not export its
symbols, or WebKitGTK's internal C++ calls bind to the older embedded copy and
GTK aborts (BUG-006).

### Build-Depends and the UI toolchain

`packaging/debian/control` lists `nodejs (>= 18) | nodejs` and `npm` because
the Debian source path builds the UI. The release scripts build the UI **once**
on a host with Node 18+ (`npm run build`) and copy the result into every
package, so `ubuntu_20_04` — which ships Node 10 — can build the C++ tree and
package without a newer Node. The matrix does exactly that: it builds the UI on
the host, then runs each target with `ANVIL_SKIP_UI=1`.

## Unprivileged development sysroot

If you cannot use `sudo` and do not want to run the full matrix, the sysroot
helper still works for a *host-matching* build:

```bash
./scripts/setup-sysroot.sh
source .sysroot/env.sh
./scripts/build.sh release
```

It is a development convenience, not a replacement for the Debian
Build-Depends, and it cannot produce packages for a system other than the
host's.

## Run from the build tree

```bash
./scripts/run-dev.sh /path/to/project
```

For the E2E build with a locally extracted clangd, set a development config
(examples in `docs/benchmarks.md`):

```bash
export ANVIL_CONFIG_DIR=/tmp/anvil-dev-config
export ANVIL_CACHE_DIR=/tmp/anvil-dev-cache
export ANVIL_DEV_UNSAFE_LSP=1
export ANVIL_DEV_LD_LIBRARY_PATH=$PWD/.sysroot/root/usr/lib/x86_64-linux-gnu
./scripts/run-dev.sh /path/to/project
```

The unsafe override is compiled only when `ANVIL_DEV_MODE=ON`. It is never
available in a release `.deb`.

## Tests

```bash
./scripts/test.sh
```

This configures `build/tests` with GoogleTest and runs 79 tests, including:

- every IPC validator and JSON-RPC framing;
- path traversal and symlink escapes;
- atomic writes and optimistic concurrency;
- seccomp deny rules and sandbox argv construction;
- descriptor hygiene in the forked child (`Process.ChildInheritsNoExtraDescriptors`);
- LSP transport and a fake-server client handshake/hover/diagnostics test;
- a full `anvil-core` stdio lifecycle.

The suite is version-sensitive and is part of the matrix: it runs on
`ubuntu_20_04` with CMake 3.16, GCC 10, nlohmann_json 3.7, spdlog 1.5 and GTest
1.10, and on the newer targets with their own toolchains.

## C/C++ intelligence with a real clangd

```bash
sudo apt install clangd-18          # any clangd on PATH works
./scripts/test-clangd.sh
```

The unit suite runs the LSP client against a fake server. This script is the
end-to-end counterpart: it starts a **real clangd** through `anvil-core`'s own
JSON-RPC contract and asserts that

- `workspace/open` accepts the fixture;
- `lsp/ensure` starts clangd;
- `lsp/didOpen` synchronises the document;
- `lsp/hover` returns type information for a project symbol;
- `lsp/definition` resolves a symbol **inside `include/engine.h`**, which also
  proves the compile-database include path reached clangd (BUG-001);
- `lsp/completion` returns candidates.

The sandbox is used when it can start. Where it cannot (containers, nested
namespaces), the script falls back to the documented development override,
requires a dev-mode core, and prints `unsandboxed dev override` in the result.
The shipped package has no such path: it fails closed.

clangd's command-line flags are not stable across major versions, so the core
asks the server (`clangd --help`) which optional flags it understands instead of
assuming them (BUG-005: clangd 10 exited on `--enable-config`, which arrived in
12).

### System headers and the query driver

clangd gets GCC's C++ headers by executing the compiler named in
`compile_commands.json`, and only for drivers matching `--query-driver`. Anvil
derives that flag from the database:

- the compiler token is used as written; a bare `c++` or `cc` is resolved
  through the core's fixed `PATH`, a relative path with a directory component
  never is;
- the pattern passed to clangd is the PATH-resolved path, because that is what
  clangd matches (it does not follow the `/usr/bin/c++` symlink);
- the driver is only accepted if, after following symlinks, it lives in `/bin`,
  `/usr/bin`, `/usr/local/bin` or `/usr/lib`. The database is project content
  and clangd executes what it names.

A toolchain outside those directories — a cross compiler in `/opt`, say — is
still usable through `lsp.queryDriver`, which is an explicit user decision and
is validated the same way by name.

If a clangd is older than the installed GCC (clangd 18 with GCC 15, for
example), it cannot discover that toolchain on its own; the query driver is what
bridges the gap.

`scripts/test-clangd.sh` runs on every Ubuntu target in the matrix with that
target's own clangd (10, 14, 18 and 21 are in the set) and asserts two things
about system headers: no diagnostic may say `file not found`, and hovering
`std::vector` in a standard-library-only probe file must return the type. The
second check is the positive one — "clangd reported nothing" is not enough,
because clangd 10 publishes no diagnostics at all for a clean file.

`scripts/test-clangd.sh` is part of the release gate: the matrix runs it for
every Ubuntu target, CI has a dedicated `lsp-clangd` job, and `PROJECT.md` §10.2
lists it in the definition of done.

## Code navigation with a real clangd

```bash
./scripts/test-nav-clangd.sh
```

The 0.0.4 navigation features use clangd's `documentSymbol`, `references` and
`rename`, plus the core's own workspace-edit writer. The fake server cannot
prove that path, so this script drives it the same way the UI does:

- `lsp/documentSymbols` returns symbols with name, kind, depth and line, and the
  project's `Engine` class is among them;
- `lsp/references` resolves `Engine` across `include/engine.h`, `src/engine.cpp`
  and `src/main.cpp`;
- `lsp/renamePreview` lists every affected file with its edit count, current
  mtime and before/after lines;
- `lsp/renameApply` rewrites every listed file on disk;
- a second apply of the same payload is refused with a conflict (`-32008`),
  because the files changed since the preview;
- a rename clangd itself rejects (`1not-an-identifier`) returns a JSON-RPC
  error instead of being silently ignored.

The fixture is copied to a temporary directory and its compile database is
regenerated for the copy, because the checked-in one records the build
machine's absolute path.

CI runs this in the same `lsp-clangd` job as `test-clangd.sh`.

## Git status refresh latency

```bash
./scripts/test-git-refresh.sh
```

IMP-011 promises that the Source Control panel reflects an external file change
within a second. This script measures it instead of assuming it: it opens a real
repository through `anvil-core`, writes to a tracked file from a *different*
process, waits for the watcher event, and times how long `git/status` takes to
report the change.

The assertion is on the number a user experiences: the panel coalesces watcher
bursts for 250 ms before asking (`REFRESH_DEBOUNCE_MS` in
`apps/desktop/src/stores/git.ts`), so the bound is `250 ms + core latency`. The
measured total is printed for each trial.

Run on every Ubuntu target inside its own userland: 275–286 ms in total, with
14–36 ms spent in the core. CI runs it in the `lsp-clangd` job.

Astra is not covered by this script: its build userland ships no `git` (it is
only a Recommends) and Astra 2.12 has Python 3.5, which the harness does not
target. The watcher is the same inotify implementation on every supported
system; the Astra desktop check in `docs/RELEASE-READINESS.md` §3 covers the
panel there.

## Network Git and credentials

```bash
./scripts/test-git-network.sh --isolated   # private bus + fresh keyring
./scripts/test-git-network.sh              # use the desktop session as-is
```

`--isolated` starts a private session bus and an unlocked `gnome-keyring`
inside it, which is what CI does. Use it when the desktop keyring has locked
itself ("Cannot create an item in a locked collection"); that is normal in a
long-lived session and says nothing about the product.

This is the IMP-014 gate and it uses no fakes:

- a throwaway CA and an HTTPS server on `127.0.0.1` that refuses every request
  without the right HTTP Basic credential, fronting a real bare repository
  through `git http-backend`;
- the token is stored with the product's own `git/credentialStore`, so it goes
  to the system keyring exactly as it does on a desktop;
- Git, spawned by the core, invokes `anvil-git-credential`, which reads the
  keyring, and the push is accepted — the core never sees the token;
- a wrong token fails with a JSON-RPC error, and re-storing the right one makes
  the retry succeed;
- every file under the config dir, the cache, the client `.git`, the remote and
  the core's stderr is scanned for the token;
- `git/credentialErase` removes it from the keyring.

TLS is not weakened: the client trusts the throwaway CA through the
repository's own `http.sslCAInfo`, and `GIT_SSL_NO_VERIFY` is never set. The
core refuses plain `http://` URLs, so the remote is added by Git inside the
test repository, as an existing checkout already has it.

The script needs a session bus with a Secret Service. It exits 2 with an
explanation when there is none, because the gate cannot be honestly skipped.
CI runs it inside `dbus-run-session` with `gnome-keyring-daemon --unlock` — the
same thing `--isolated` does — and that path was verified locally too.

A failed keyring write is reported with libsecret's own reason
(`anvil-git-credential: Cannot create an item in a locked collection`) rather
than a bare exit code, so a locked keyring is distinguishable from a product
defect.

`ANVIL_TEST_BUILD_DIR` selects the debug build tree (default `build/tests`).

## UI checks

```bash
cd apps/desktop
npm ci
npm run typecheck
npm run build
npm run check:compat
npm run check:contrast
npm run check:i18n
```

The build uses Vite IIFE output plus a deferred classic script tag so that the
bundle works from `file://` inside WebKitGTK, targets ES2017, and then rewrites
the regular expressions an older engine cannot parse (see the Astra section).
`check:compat` fails the build if a construct survives that rewriting. Monaco is
loaded as a single bundle but the editor instance is created only when the first
file opens.

The UI bundle is platform-independent, so the matrix builds it once on the host
and copies it into each package. Pass `ANVIL_REBUILD_UI=1` to force a rebuild.

## Package smoke test

```bash
./scripts/smoke-deb.sh dist/ubuntu_20_04/anvil_0.0.4-1_ubuntu_20_04_amd64.deb \
    --suite ubuntu_20_04
```

Run it **inside the target system** (the matrix does this for you). It checks,
in order:

1. every dependency resolves in that system's own apt indexes;
2. `dpkg -i`, then `dpkg -r`, leaving no binary behind;
3. `anvil --version`, `anvil-core --version`, `anvil-core --self-test`;
4. the GUI starts under Xvfb, loads the packaged UI, and reaches the
   shell-ready handshake (`SMOKE_OK`).

**Fail-closed assertion.** When bubblewrap cannot create a user namespace —
which is true inside containers and build namespaces — the self-test must report
`sandboxAvailable: false` *with a reason*. The smoke test fails if the sandbox is
unavailable and unexplained, so "works because the sandbox was skipped" cannot
pass as success.

### Package content gate

`scripts/verify-deb.sh` refuses a package that contains any of:

- setuid or setgid files;
- device or FIFO nodes;
- world-writable regular files;
- symlinks whose target is absolute or resolves outside the package root;
- maintainer scripts that delete user data (the control member is extracted and
  read; the data member does not contain them).

Missing verification tools are fatal, not a silent pass: `readelf`, `ldd` and
`objdump` are required. `ANVIL_STRICT_VERIFY=1` additionally turns any skipped
capability into a failure, and it is the default for `build-deb.sh` and CI.
Informational results (AppStream warnings, an absent `lintian`, a skipped GUI
step) are printed as `[note]`, so a warning always means something was not
verified.

`WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1` is set for the GUI step only,
because WebKit's own bubblewrap sandbox cannot nest inside a container. It is a
test-environment variable, not a product setting, and nothing in the package
sets it.

## Astra Linux (1.7 Smolensk and 2.12 Orel)

Astra is a **repack target**. Neither release ships a C++20 compiler with
`std::jthread`, so the tree cannot be compiled there:

| | Astra 1.7 | Astra 2.12 |
|---|---|---|
| Base | Debian 10 | Debian 9 |
| glibc | 2.28 | 2.24 |
| GCC | 8.3 | 6.3 |
| WebKitGTK | 2.36 | 2.18 |
| apt source | `dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.2` (base + main + extended) | `dl.astralinux.ru/astra/stable/2.12_x86-64/repository` |

```bash
./scripts/build-astra.sh --target astra_1_7
./scripts/build-astra.sh --target astra_2_12
```

The script builds portable binaries once in the Ubuntu 20.04 userland
(`build/repack/ubuntu_20_04`: spdlog compiled in, `pthread_cond_clockwait`
supplied, static libstdc++ with hidden symbols), assembles the Astra userland
from Astra's own packages, runs the **UI gate** (`check-ui-runs.sh`, which
requires `SMOKE_OK`), then stages the package and takes the dependency list from
`dpkg-shlibdeps` inside Astra. Packages build with `-Zxz`, because Astra's dpkg
cannot read zstd members.

If the UI gate fails, no package is written.

### What WebKitGTK 2.18 required (2.12; 1.7 already has 2.36)

- **Regex syntax**: `apps/desktop/scripts/downlevel-regex.mjs` rewrites the
  Unicode property escapes, named groups and dotAll expressions Monaco uses into
  `__anvilRe(...)`, which tries the original first and only on failure falls back
  to explicit ranges (emulating `.groups` for named captures).
- **Runtime APIs**: `src/lib/compat.ts` provides `ResizeObserver`,
  `queueMicrotask`, `requestIdleCallback`, `Promise.prototype.finally`,
  `AbortController`, `Array.prototype.flat`/`flatMap`, `Object.fromEntries` and
  modern `MediaQueryList` listeners.
- **Shell**: the bridge uses the JavaScriptCore C API, calls
  `webkit_settings_set_enable_media` only when present, and falls back to the
  `web-process-crashed` signal.

`scripts/check-webview-floor.sh` reports the raw engine capabilities as a
diagnostic; the gate is `check-ui-runs.sh`.

## glibc symbol check

```bash
./scripts/check-glibc-symbols.sh ubuntu_20_04 ./build/release/shell/anvil
```

Fails when a binary requires a `GLIBC_*` symbol newer than the target system
ships. `build-deb.sh`, `verify-deb.sh`, `build-astra.sh` and `build-tarball.sh`
all run it, so a mistaken build on too new a host is caught before the package is
published. glibc is forward-compatible, never backward: an artifact built on
20.04 runs on 26.04, not the other way round.

## tar.gz fallback

```bash
./scripts/build-tarball.sh
```

Produces `dist/ubuntu_20_04/anvil-<version>-ubuntu_20_04-x86_64.tar.gz` with
`bin/anvil`, `bin/anvil-core`, `bin/anvil-git-credential`, `share/anvil/ui/` and
the documentation. The shell
finds the core next to its own binary and the UI two levels up, so the directory
can be unpacked anywhere. The archive is deterministic (`--sort=name`,
`--owner=0 --group=0`, fixed mtime) and is re-extracted and executed as part of
the script. spdlog is compiled in, so no distribution's `libspdlog` soname
decides whether it starts.

`anvil-git-credential` is Git's credential helper: Git invokes it directly, it
speaks the credential protocol on stdin/stdout, and it is the only component
that talks to the secret service. libsecret is resolved with `dlopen`, so the
archive runs on a system without it; the keyring credential mode then reports
that it is unavailable instead of falling back to a plaintext file.

## E2E and screenshots

The shell provides test hooks:

```bash
ANVIL_UI_DIR=$PWD/apps/desktop/dist \
ANVIL_CORE_PATH=$PWD/build/dev/core/anvil-core \
build/dev/shell/anvil --smoke-test --dev

ANVIL_UI_DIR=$PWD/apps/desktop/dist \
ANVIL_CORE_PATH=$PWD/build/dev/core/anvil-core \
build/dev/shell/anvil --e2e \
  --workspace $PWD/tests/fixtures/sample_cpp \
  --e2e-file src/main.cpp \
  --e2e-hover 7:8 \
  --screenshot /tmp/anvil-hover.png --screenshot-delay 8 --dev
```

The fixture's `compile_commands.json` is generated, not committed; run
`./scripts/prepare-fixtures.sh` once, then `./scripts/test-e2e.sh`. The E2E test
starts its own Xvfb, refuses to pass silently without a display, and proves
`/etc` is rejected as a workspace while the CLI workspace is accepted.

## Release metadata

The upstream version comes from `core/include/anvil/version.hpp`;
`scripts/check-version.sh` (run by `scripts/test.sh` and by CI) fails if the
CMake project, shell, UI manifest, Debian changelog or AppStream metadata drift
from it. `ANVIL_PRERELEASE=pre4` adds the Debian `~` suffix so apt sorts the
pre-release before the final package.

## AppArmor and user namespaces

Ubuntu 23.10 and later restrict unprivileged user namespaces through AppArmor.

**The package attaches AppArmor policy to exactly one binary: `anvil-core`.**
On 24.04 and 26.04 it installs `/etc/apparmor.d/anvil`, a conffile with a single
`flags=(unconfined)` stanza that grants `userns` to
`/usr/lib/anvil/anvil-core`. On 20.04, 22.04 and Astra nothing is installed:
there is no restriction to lift.

It deliberately does **not** cover `/usr/bin/anvil`. AppArmor passes a profile's
label to every child, so confining the shell put the whole WebKit process tree
under it, including WebKitWebProcess, which is meant to run under its own bwrap
stacking (BUG-019). The shell runs unconfined like any other desktop app;
executing the core from it attaches the profile to the one process that needs
the permission. `stage-deb.sh`, `verify-deb.sh` and `smoke-deb.sh` parse the
attachment stanzas and fail a package that names any other path.

This is deliberately strict, and 0.0.4-1 is the reason. It shipped
`/etc/apparmor.d/anvil-bwrap`, a second profile attached to `/usr/bin/bwrap`.
AppArmor allows one profile per executable, so it displaced the distribution's
`bwrap` profile (`bwrap-userns-restrict`, which also defines `unpriv_bwrap` and
the `pix` stacking rules glycin depends on), broke sandboxed image loaders, and
made every GTK application on the system abort on its first themed icon. A
second AppArmor profile is not additive; it replaces.

If user namespaces are blocked entirely (containers, some hardened kernels, a
distribution that grants nothing), the language server is refused rather than
run unsandboxed, and Security Status shows the exact reason from
`anvil-core --self-test`. Anvil's own profile is what grants it namespace creation; it is loaded by
`postinst` and unloaded by `prerm` on remove or upgrade, and the conffile is
deleted on purge. A hardened site can tighten it through
`/etc/apparmor.d/local/anvil`.

If bwrap is denied even with Anvil's profile loaded, the distribution's own
policy for `/usr/bin/bwrap` is what to check (26.04 ships
`bwrap-userns-restrict`; 24.04 ships none). Anvil does not install or reload
policy for a binary it does not own:

```bash
aa-status | grep -i bwrap
```

`scripts/smoke-deb.sh` snapshots `/etc/apparmor.d/*bwrap*` and the loaded
`aa-status` entries before installing the package and fails if either changes.

## Reading CI

```bash
./scripts/ci-status.sh              # last ten runs
./scripts/ci-status.sh --watch      # current branch's latest run, per job
./scripts/ci-status.sh --failed     # failing jobs plus the log lines that failed
./scripts/ci-status.sh --log <id>   # one job's full log
```

Needs `gh` authenticated with `repo` and `workflow` scopes. `gh run view --log`
returns nothing for jobs served through the API redirect, which is why the
script fetches logs with `gh api .../logs`.
