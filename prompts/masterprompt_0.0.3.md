# Anvil IDE 0.0.3 — release session prompt

You are working on Anvil IDE 0.0.3 ("One project, every LTS release").
Read `PROJECT.md` at the repository root first; it is the single source of
truth. This file is the release-specific companion: scope, invariants that are
easy to break here, and the verification that has to pass before anything is
called done.

Do not read `prompts/masterprompt_0.0.1.md` unless the owner explicitly asks.

## 1. What 0.0.3 is

0.0.2 shipped one `.deb`, built on Ubuntu 24.04. It required glibc 2.38 and
time64 package names, so it could not install on 20.04 or 22.04, and a build
started on any other release silently produced a binary for the wrong one.

0.0.3 delivers **one package per supported system — Ubuntu 20.04, 22.04, 24.04,
26.04 and Astra Linux 1.7, 2.12 — each assembled inside its own userland or, for
Astra, from portable binaries and gated on the UI opening there**, plus a
`tar.gz` fallback for other distributions. The trackable item is IMP-016 in
`PROJECT.md` §9.

Target names are `ubuntu_24_04` and `astra_1_7`, not `noble` and `orel`. The
codenames are input aliases only.

Scope is closed: no new application features. Work that belongs to 0.0.4
(Git branches, network Git, credentials, code navigation) does not start here
because it is convenient.

## 2. The rule that must not break

**The developer's Ubuntu release must never decide what an artifact contains.**

- `scripts/build-deb.sh` takes the release from the userland it runs in and
  refuses to package for a different one.
- `scripts/build-distro-matrix.sh` is the only supported way to produce a
  release set.
- `.github/workflows/distro-matrix.yml` runs the matrix on every push.

If a change makes a package buildable only on the machine where it was tested,
the change is wrong even if the `.deb` looks fine.

## 3. Invariants that are easy to break in this release

From `PROJECT.md` §2, with the 0.0.3-specific traps named:

1. **Fail closed, never fall back silently.** Containers and build namespaces
   cannot create user namespaces. The product must refuse clangd with a reason,
   not run it unsandboxed. `scripts/smoke-deb.sh` asserts this: an unavailable
   sandbox *without* a reason is a failure.
2. **No hardcoded dependency names.** `dpkg-shlibdeps` inside the target
   release is the only source. The 0.0.2 fallback list (`libgtk-3-0t64`,
   `libspdlog1.12-fmt9`) is exactly the bug being fixed; do not reintroduce a
   "safe default".
3. **AppArmor only where it applies.** The bwrap `userns` profile ships on
   24.04 and 26.04. Shipping it on 20.04/22.04 is a dead file, and
   `verify-deb.sh` fails if it appears there.
4. **Static libstdc++ is a focal-only packaging decision.** It must not become
   the default on newer releases, and it must not change what the sandbox can
   access.
5. **No weakening of the path jail, argv-only spawn, CSP, or redaction** to
   make an old library or an old WebKit cooperate.
6. **The UI bundle must parse on the oldest engine.** WebKitGTK 4.0's
   JavaScriptCore rejects the whole script on one unsupported regex — a blank
   window, not a degraded feature. `npm run check:compat` guards this.

## 4. Layout to keep

```
scripts/lib/distro.sh          matrix table; single source of truth
scripts/lib/rootfs.sh          unprivileged release userland builder
scripts/build-distro-matrix.sh all releases; container | rootfs | host drivers
scripts/build-deb.sh           one release's package, SBOM, APT repo
scripts/build-tarball.sh       non-Debian fallback
scripts/smoke-deb.sh           install, run, remove, GUI smoke, fail-closed
scripts/check-glibc-symbols.sh glibc floor gate
scripts/verify-deb.sh          structural package gate
.github/workflows/distro-matrix.yml
```

Artifacts: `dist/<codename>/`. Build trees: `build/matrix/<codename>/{release,tests}`.
Logs: `build/matrix/logs/<codename>.log`. All are gitignored.

## 5. Verification before claiming done

```bash
# fast, on any supported host, for the host's release only
./scripts/test.sh
cd apps/desktop && npm run typecheck && npm run build \
  && npm run check:contrast && npm run check:i18n && npm run check:compat

# the release set
./scripts/build-distro-matrix.sh              # or: focal jammy noble resolute
```

The matrix must show, per release:

- 78/78 C++ tests;
- release build with `-Werror`;
- `verify-deb.sh` PASS, including glibc floor and dependency names;
- `smoke-deb.sh` PASS: dependencies resolve, `dpkg -i`, `--version`,
  `--self-test`, GUI `SMOKE_OK`, `dpkg -r`.

Anything not run — a release whose rootfs could not be assembled, a GUI step
skipped for lack of Xvfb — is reported as not verified. It is not "probably
fine".

## 6. Recording the work

- Update `PROJECT.md`: IMP-016 status and evidence, release map, §11 changelog.
- Update `README.md`, `docs/BUILD.md`, `docs/releases/v0.0.3.md`.
- Bump `core/include/anvil/version.hpp`, `apps/desktop/package.json`,
  `package-lock.json`, the Debian changelog and the AppStream metadata
  together; `scripts/check-version.sh` fails otherwise.
- Commits are imperative, ≤ 72 characters. Do not push, do not rewrite history,
  do not commit `build/`, `dist/`, `node_modules/`, or signing keys.

## 7. Known risks, documented rather than hidden

- Ubuntu 20.04 is ESM-only since April 2025; the package is built against its
  last published packages.
- WebKitGTK 4.0 (2.38 on 20.04) is older than 4.1. The shell uses only the
  WebKit2 C API present in both; a 0.0.4 feature that needs newer WebKit must
  degrade on 20.04, not crash.
- Static libstdc++ adds roughly 1.5 MB to the focal package. That is the
  deliberate trade-off for not demanding a newer `libstdc++6`.
- The rootfs driver is slower than containers on a first run (about 350 MB of
  packages per release). The cache under `build/matrix/<codename>/rootfs-work`
  makes later runs cheap.
