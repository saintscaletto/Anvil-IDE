# Building Anvil 0.0.3

## Supported platforms

| Release | Package | WebKitGTK | glibc floor |
|---|---|---|---|
| Ubuntu 20.04 LTS (focal), x86_64 | `dist/focal/anvil_0.0.3-1_amd64.deb` | 4.0 | 2.31 |
| Ubuntu 22.04 LTS (jammy), x86_64 | `dist/jammy/anvil_0.0.3-1_amd64.deb` | 4.1 | 2.35 |
| Ubuntu 24.04 LTS (noble), x86_64 | `dist/noble/anvil_0.0.3-1_amd64.deb` | 4.1 | 2.39 |
| Ubuntu 26.04 LTS (resolute), x86_64 | `dist/resolute/anvil_0.0.3-1_amd64.deb` | 4.1 | 2.43 |
| Astra Linux 2.12 (Orel), x86_64 | `dist/astra/anvil_0.0.3-1astra1_amd64.deb` | 4.0 | 2.24 (repack) |
| Debian 12+, Fedora, Arch via the `tar.gz` | `dist/focal/anvil-0.0.3-focal-x86_64.tar.gz` | 4.0 | 2.31 |
| Verification scope for the `tar.gz` | binaries + `--self-test` on Debian 12; GUI on Ubuntu only (BUG-002) | | |
| Other architectures, Windows, macOS | not planned | | |

One source tree produces all four packages. Each is configured, compiled,
tested, packaged and smoke-tested **inside the userland it targets**, so
`dpkg-shlibdeps` records that release's real dependency names
(`libgtk-3-0` vs `libgtk-3-0t64`, `libspdlog1` vs `libspdlog1.12-fmt9`) and no
binary requires a `GLIBC_*` symbol newer than the release ships.

## The rule that keeps the matrix honest

**Your development machine's Ubuntu release must not decide what the release
artifacts contain.**

- `scripts/build.sh` and `scripts/build-deb.sh` detect the release they are
  running in and build for it; `build-deb.sh` refuses to package for a release
  other than the one it runs on.
- `scripts/build-distro-matrix.sh` is the only supported way to produce a
  release set. It builds the four packages, one after another, each in its own
  userland.
- `.github/workflows/distro-matrix.yml` runs the same thing on every push, so a
  change that only works on 26.04 fails CI instead of shipping.

Developing on 26.04 is fine: run `scripts/build-distro-matrix.sh` (or a subset)
and the artifacts are 20.04-based, 22.04-based, and so on, regardless of the
host.

## Quick start: build all four packages

```bash
./scripts/build-distro-matrix.sh                       # every target
./scripts/build-distro-matrix.sh ubuntu_24_04 astra_1_7  # a subset
# aliases are accepted: 24.04, noble, focal, smolensk, orel, astra_1_7 …
```

The driver is picked automatically:

| Driver | Needs | Used when |
|---|---|---|
| `container` | `podman` or `docker` | preferred; CI uses this |
| `rootfs` | `bubblewrap` (unprivileged user namespaces) | no container runtime available |
| `host` | a supported Ubuntu host | quick local check of one release only |

Force one with `--driver rootfs` (or `ANVIL_DRIVER=rootfs`).

Outputs:

```
dist/ubuntu_20_04/anvil_0.0.3-1_ubuntu_20_04_amd64.deb
dist/ubuntu_20_04/sbom.json
dist/ubuntu_20_04/apt/          signed local APT repository for this target
dist/ubuntu_20_04/SHA256SUMS
dist/ubuntu_22_04/...  dist/ubuntu_24_04/...  dist/ubuntu_26_04/...
dist/astra_1_7/...     dist/astra_2_12/...
build/matrix/logs/<codename>.log
```

### The rootfs driver

On a machine without root and without a container runtime (a locked-down
workstation or a restricted CI runner), the rootfs driver assembles the target
userland from that release's own packages:

1. `apt-get` resolves the build dependency closure against the release's
   `main`/`universe` indexes;
2. the `.deb` payloads are unpacked and merged-/usr is recreated;
3. `dpkg` registers them inside a `bwrap` user namespace where uid 0 maps to
   the calling user, so maintainer scripts run with the correct paths;
4. the build, tests, packaging and smoke test run in that namespace.

Nothing is installed on the host and no root is required. The first run per
release downloads the closure (roughly 350 MB, mostly WebKitGTK development
packages) into `build/matrix/<codename>/rootfs-work/archives`; later runs reuse
it.

### The container driver

Uses `ubuntu:<release>` images and installs the same package list inside the
container. This is what CI runs. Containers restrict unprivileged user
namespaces, so inside them the product's own clangd sandbox cannot start; the
smoke test asserts the **fail-closed** path instead (see below).

## Build one release by hand

Inside the release you are targeting:

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  nlohmann-json3-dev libspdlog-dev libgtest-dev \
  libwebkit2gtk-4.1-dev libgtk-3-dev libfontconfig1-dev \
  nodejs npm dpkg-dev

./scripts/build.sh release       # release binaries + UI bundle
./scripts/build-deb.sh           # package for this release only
./scripts/verify-deb.sh dist/$(lsb_release -sc)/anvil_0.0.3-1_amd64.deb
```

On 20.04 the compiler is `g++-10` (the default GCC 9 has no `std::jthread`):

```bash
sudo apt install g++-10 gcc-10
CC=gcc-10 CXX=g++-10 ./scripts/build.sh release
```

`scripts/build.sh` already selects `gcc-10`/`g++-10` when the detected release
is focal, and links the focal package against a static libstdc++ so users do
not need a newer runtime than 20.04 provides. The cost is roughly 1.5 MB in
that package; the other three link dynamically.

## Unprivileged development sysroot

If you cannot use `sudo` and do not want to run the full matrix, the older
sysroot helper still works for a *host-matching* build:

```bash
./scripts/setup-sysroot.sh
source .sysroot/env.sh
./scripts/build.sh release
```

It is a development convenience, not a replacement for the Debian
Build-Depends, and it cannot produce packages for a release other than the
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
- LSP transport and a fake-server client handshake/hover/diagnostics test;
- a full `anvil-core` stdio lifecycle.

The suite is version-sensitive and is part of the matrix: it runs on 20.04 with
CMake 3.16, GCC 10, nlohmann_json 3.7, spdlog 1.5 and GTest 1.10, and on the
newer releases with their own toolchains. A change that needs a newer library
than focal provides fails there first.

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

`scripts/test-clangd.sh` is part of the release gate: the matrix runs it for
every Ubuntu release, CI has a dedicated `lsp-clangd` job, and
`PROJECT.md` §10.2 lists it in the definition of done.

`ANVIL_TEST_BUILD_DIR` selects the debug build tree (default `build/tests`).

## UI checks

```bash
cd apps/desktop
npm ci
npm run typecheck
npm run build
npm run check:contrast
npm run check:i18n
```

The build uses Vite IIFE output plus a deferred classic script tag so that the
bundle works from `file://` inside WebKitGTK. Monaco is loaded as a single
bundle but the editor instance is created only when the first file opens.

The UI bundle is platform-independent, so the matrix builds it once on the host
and copies it into each package. Pass `ANVIL_REBUILD_UI=1` to force a rebuild.

## Package smoke test

```bash
./scripts/smoke-deb.sh dist/ubuntu_20_04/anvil_0.0.3-1_ubuntu_20_04_amd64.deb \
    --suite ubuntu_20_04
```

Run it **inside the target release** (the matrix does this for you). It checks,
in order:

1. `apt-get -s install` resolves the package's dependency list;
2. `dpkg -i`, then `dpkg -r`, leaving no binary behind;
3. `anvil --version`, `anvil-core --version`, `anvil-core --self-test`;
4. the GUI starts under Xvfb, loads the packaged UI, and reaches the
   shell-ready handshake (`SMOKE_OK`).

**Fail-closed assertion.** When bubblewrap cannot create a user namespace —
which is true inside containers and build namespaces — the self-test must
report `sandboxAvailable: false` *with a reason*. The smoke test fails if the
sandbox is unavailable and unexplained, so "works because the sandbox was
skipped" cannot pass as success.

### Package content gate

`scripts/verify-deb.sh` refuses a package that contains any of:

- setuid or setgid files;
- device or FIFO nodes;
- world-writable regular files;
- symlinks whose target is absolute or resolves outside the package root;
- maintainer scripts that delete user data (the control member is extracted
  and read; the data member does not contain them).

Missing verification tools are fatal, not a silent pass: `readelf`, `ldd` and
`objdump` are required. `ANVIL_STRICT_VERIFY=1` additionally turns any skipped
capability into a failure and is what CI should use. Informational results
(AppStream warnings, an absent `lintian`, a skipped GUI step) are printed as
`[note]`, so a warning always means something was not verified.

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

The script builds portable binaries once in an Ubuntu 20.04 userland
(`build/repack/ubuntu_20_04`: spdlog compiled in, `pthread_cond_clockwait`
supplied, glibc floor 2.17), assembles the Astra userland from Astra's own
packages, runs the **UI gate** (`check-ui-runs.sh`, which requires `SMOKE_OK`),
then stages the package and takes the dependency list from `dpkg-shlibdeps`
inside Astra. Packages build with `-Zxz`, because Astra's dpkg cannot read zstd.

If the UI gate fails, no package is written.

### What WebKitGTK 2.18 required (2.12; 1.7 already has 2.36)

- **Regex syntax**: `apps/desktop/scripts/downlevel-regex.mjs` rewrites the
  Unicode property escapes, named groups and dotAll expressions Monaco uses
  into `__anvilRe(...)`, which tries the original first.
- **Runtime APIs**: `src/lib/compat.ts` provides `ResizeObserver`,
  `queueMicrotask`, `requestIdleCallback`, `Promise.prototype.finally`,
  `AbortController`, `Array.prototype.flat`/`flatMap`,
  `Object.fromEntries` and modern `MediaQueryList` listeners.
- **Shell**: the bridge uses the JavaScriptCore C API, calls
  `webkit_settings_set_enable_media` only when present, and falls back to the
  `web-process-crashed` signal.

`scripts/check-webview-floor.sh` reports the raw engine capabilities as a
diagnostic; the gate is `check-ui-runs.sh`.

## UI checks## UI checks

```bash
cd apps/desktop
npm ci
npm run typecheck
npm run build
npm run check:contrast
npm run check:i18n
```

The build uses Vite IIFE output plus a deferred classic script tag so that the
bundle works from `file://` inside WebKitGTK. Monaco is loaded as a single
bundle but the editor instance is created only when the first file opens.

The UI bundle is platform-independent, so the matrix builds it once on the host
and copies it into each package. Pass `ANVIL_REBUILD_UI=1` to force a rebuild.

## Package smoke test

```bash
./scripts/smoke-deb.sh dist/ubuntu_20_04/anvil_0.0.3-1_ubuntu_20_04_amd64.deb \
    --suite ubuntu_20_04
```

Run it **inside the target release** (the matrix does this for you). It checks,
in order:

1. `apt-get -s install` resolves the package's dependency list;
2. `dpkg -i`, then `dpkg -r`, leaving no binary behind;
3. `anvil --version`, `anvil-core --version`, `anvil-core --self-test`;
4. the GUI starts under Xvfb, loads the packaged UI, and reaches the
   shell-ready handshake (`SMOKE_OK`).

**Fail-closed assertion.** When bubblewrap cannot create a user namespace —
which is true inside containers and build namespaces — the self-test must
report `sandboxAvailable: false` *with a reason*. The smoke test fails if the
sandbox is unavailable and unexplained, so "works because the sandbox was
skipped" cannot pass as success.

### Package content gate

`scripts/verify-deb.sh` refuses a package that contains any of:

- setuid or setgid files;
- device or FIFO nodes;
- world-writable regular files;
- symlinks whose target is absolute or resolves outside the package root;
- maintainer scripts that delete user data (the control member is extracted
  and read; the data member does not contain them).

Missing verification tools are fatal, not a silent pass: `readelf`, `ldd` and
`objdump` are required. `ANVIL_STRICT_VERIFY=1` additionally turns any skipped
capability into a failure and is what CI should use. Informational results
(AppStream warnings, an absent `lintian`, a skipped GUI step) are printed as
`[note]`, so a warning always means something was not verified.

`WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1` is set for the GUI step only,
because WebKit's own bubblewrap sandbox cannot nest inside a container. It is a
test-environment variable, not a product setting, and nothing in the package
sets it.

## Astra Linux 2.12 (Orel)

Astra is a **repack target**: its public userland
(`dl.astralinux.ru/astra/stable/2.12_x86-64/repository`, codename `orel`) is
Debian 9-based — glibc 2.24, GCC 6.3 (no C++20, no `std::jthread`), WebKitGTK
2.18.6 — so the tree cannot be compiled there.

```bash
./scripts/build-astra.sh
```

The script:

1. builds portable binaries in an Ubuntu 20.04 userland
   (`build/repack/focal`: spdlog compiled in, `pthread_cond_clockwait` supplied,
   glibc floor 2.17);
2. assembles an Astra userland from Astra's own packages;
3. runs the **UI gate** — `scripts/check-ui-runs.sh` starts the shell with the
   packaged UI inside that userland and requires `SMOKE_OK`;
4. stages the package and takes the dependency list from `dpkg-shlibdeps`
   inside Astra;
5. builds with `-Zxz`, because Astra's dpkg 1.18 cannot read zstd members.

If the UI gate fails, no package is written.

### What WebKitGTK 2.18 required

Everything the old engine lacks was in our own shipped code, so it was fixed
rather than avoided:

- **Regex syntax** (Unicode property escapes `\p{L}`, named capture groups,
  dotAll). `apps/desktop/scripts/downlevel-regex.mjs` parses the built bundle
  with acorn and rewrites the affected literals and `new RegExp(...)` calls to
  `__anvilRe(pattern, flags)`, which tries the original first and falls back to
  explicit ranges only when the engine rejects it. Named groups keep working
  through an emulated `.groups`.
- **Runtime APIs.** `apps/desktop/src/lib/compat.ts` provides `ResizeObserver`,
  `queueMicrotask`, `requestIdleCallback`, `Promise.prototype.finally`,
  `AbortController`/`AbortSignal`, `Array.prototype.flat`/`flatMap`,
  `Object.fromEntries`, and modern `MediaQueryList` listeners over the legacy
  `addListener` pair.
- **Shell.** The bridge serializes through the JavaScriptCore C API, calls
  `webkit_settings_set_enable_media` only when present, and falls back to the
  `web-process-crashed` signal.

`scripts/check-webview-floor.sh` remains as a diagnostic that reports which raw
engine features are missing. It is not the gate: what matters is whether the
shipped artifact opens, and `check-ui-runs.sh` answers that.

Verified on Astra 2.12: `SMOKE_OK`, `dpkg -i`, `anvil --version`,
`anvil-core --self-test`, `dpkg -r`.

## glibc symbol check## glibc symbol check

```bash
./scripts/check-glibc-symbols.sh ubuntu_20_04 ./build/release/shell/anvil
```

Fails when a binary requires a `GLIBC_*` symbol newer than the target release
ships. `build-deb.sh`, `verify-deb.sh` and `build-tarball.sh` all run it, so a
mistaken build on too new a host is caught before the package is published.
glibc is forward-compatible, never backward: an artifact built on 20.04 runs
on 26.04, not the other way round.

## tar.gz fallback

```bash
./scripts/build-tarball.sh
```

Produces `dist/ubuntu_20_04/anvil-<version>-ubuntu_20_04-x86_64.tar.gz` with `bin/anvil`,
`bin/anvil-core`, `share/anvil/ui/` and the documentation. The shell finds the
core next to its own binary and the UI two levels up, so the directory can be
unpacked anywhere. The archive is deterministic (`--sort=name`,
`--owner=0 --group=0`, fixed mtime) and is re-extracted and executed as part of
the script.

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
`./scripts/prepare-fixtures.sh` once, then `./scripts/test-e2e.sh`.

## Release metadata

The upstream version comes from `core/include/anvil/version.hpp`;
`scripts/check-version.sh` (also run by `scripts/test.sh` and by CI) fails if
the CMake project, shell, UI manifest, Debian changelog, or AppStream metadata
drift from it. `ANVIL_PRERELEASE=pre4` adds the Debian `~` suffix so apt sorts
the pre-release before the final package.

## AppArmor and user namespaces

Ubuntu 23.10 and later restrict unprivileged user namespaces through AppArmor.
The package for 24.04 and 26.04 installs a minimal profile for `/usr/bin/bwrap`
that grants `userns`; it is a conffile and is removed on purge. On 20.04 and
22.04 the profile is **not** shipped — there is no restriction to lift and the
file would be dead weight.

If user namespaces are blocked entirely (containers, some hardened kernels),
the language server is refused rather than run unsandboxed, and Security Status
shows the exact reason from `anvil-core --self-test`.
