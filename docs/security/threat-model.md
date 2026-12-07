# Anvil IDE — threat model (v0.0.4)

Status: implemented reference for the 0.0.4 release, which adds Git writes,
network Git, credentials, and code navigation. It widens the outbound path
(Git only, explicit and foreground) and the set of processes Anvil spawns (a
credential helper), so §4.7, §4.7b and §4.7c are the sections to read first.
Last reviewed: 2026-12-08.

## 1. Scope

This document covers the Anvil desktop application as shipped in the
`anvil` Debian package:

- the native C++ shell (`anvil`) embedding WebKitGTK;
- the C++ core (`anvil-core`) that owns filesystem, workspace, LSP, and
  security policy;
- the React/Monaco UI loaded from local, packaged assets;
- the external `clangd` process managed by the core;
- the Debian package, desktop metadata, and local APT repository tooling.

Out of scope for 0.0.3: build execution, integrated terminal, debug adapters,
network Git, plugins, AI providers, and auto-update. Those features are not
present, so their threats are recorded as future work rather than claimed as
mitigated.

0.0.3 changes no trust boundary. It adds build and packaging tooling, which is
trusted developer machinery rather than part of the shipped application: see
§5.8 for the one new failure mode it introduces (the bwrap AppArmor profile).

## 2. Assets

The highest-value assets are:

1. The user's source code and uncommitted changes.
2. The user's SSH/GPG keys, Git credentials, cloud tokens, and browser/session
   data reachable from the same account.
3. The integrity of the machine (process execution, filesystem writes, network).
4. The integrity of the Anvil binary and its update channel.
5. The confidentiality of any future secret-bearing feature (AI keys, Git
   credentials). Anvil 0.0.1 stores no secrets.

## 3. Trust boundaries

```
[ untrusted project files ] --reads--> [ C++ core ] --sandbox--> [ clangd ]
                                             ^
                                             | validated JSON-RPC over stdio
                                             |
[ local UI assets ] <--WebKitGTK--> [ C++ shell ] --spawn--> [ core ]
        ^
        | CSP, no network, no remote content
[ user input / XSS surface ]
```

- **Project files are untrusted.** `CMakeLists.txt`, `.clangd`,
  `compile_commands.json`, source files, symlinks, and file names can all be
  hostile. Anvil never executes project build scripts in 0.0.1.
- **The UI is local but not implicitly trusted.** It is packaged with the app
  and loaded over `file://`, but an XSS or a compromised WebKit renderer could
  call the bridge. Every core method validates its input again.
- **The shell is a thin transport.** It does not perform filesystem operations
  on behalf of the UI; it forwards JSON-RPC and implements only native dialogs,
  window title, close, and core restart.
- **clangd is an external process.** Even a genuine clangd is treated as a
  potentially exploitable parser; it is started in a bubblewrap sandbox with
  seccomp and a read-only workspace.
- **The Debian installation is trusted** only insofar as `dpkg`/APT signature
  verification is trusted. The app has no self-updater.

## 4. Threats and mitigations

### 4.1 Filesystem and path traversal

| Threat | Mitigation | Where |
|---|---|---|
| `../../etc/passwd` in IPC | Relative paths only; no `..`, `.`, empty components, absolute paths, backslashes, or control characters | `core/src/ipc/validate.cpp` |
| Symlink inside the workspace pointing outside | Canonicalise, then component-wise containment check; `resolve_nofollow` for rename/delete/stat so the link is handled without following it | `core/src/workspace/workspace.cpp` |
| Renaming/deleting a symlink deletes its target | `resolve_nofollow` resolves the parent, not the leaf | `workspace.cpp`, `server.cpp` |
| Writing outside the project | `resolve_for_create` canonicalises the parent and checks containment | `workspace.cpp` |
| Cross-file race during save | Atomic temp file + `fsync` + `rename`; optimistic mtime check | `core/src/util/fs_util.cpp` |
| Stale writer overwrites newer edits | `expectedMtime` conflict; the UI must explicitly reload or force overwrite | `fs_util.cpp`, `server.cpp`, `stores/editor.ts` |
| Huge or binary file freezes the editor | 8 MiB read cap, 16 MiB write cap, UTF-8 validation, NUL rejection | `validate.cpp`, `fs_util.cpp` |
| Too many directory entries | 2000-entry listing cap with a `truncated` flag | `server.cpp`, `fs_util.cpp` |
| JSON nesting stack exhaustion | 64-level depth scan before parsing; 32 MiB line cap | `core/src/ipc/jsonrpc.cpp` |

The workspace root itself cannot be `/`. A user can still choose a broad
directory such as `$HOME`; that is an explicit user decision and remains the
trust boundary.

### 4.2 Process execution and shell injection

- All processes are started with `fork`/`execve` and an argv array. There is no
  `system()`, `popen()`, or `sh -c` in the codebase.
- `PATH` resolution is done in the parent with an absolute-path requirement by
  the sandbox builder.
- Language-server paths must resolve to `/usr`, `/bin`, `/sbin`, `/lib`,
  `/lib64`, or `/opt`. A user-writable clangd is rejected in release builds.
- `PR_SET_NO_NEW_PRIVS` is set for every direct child.
- In release builds, an unsandboxed LSP fallback is compiled out. The
  development fallback requires a build with `ANVIL_DEV_MODE=ON`, the
  `ANVIL_DEV_UNSAFE_LSP=1` environment variable, and the
  `security.allowUnsandboxedLsp` setting. Its use is recorded in the security
  log.

### 4.3 Language-server isolation

The production LSP sandbox is built in `core/src/security/sandbox.cpp`:

- bubblewrap with a separate PID, IPC, UTS, and (where the kernel allows)
  network namespace;
- read-only `/usr`, `/lib`, `/lib64`, `/bin`, `/sbin`, `/etc/ld.so.cache`,
  `/etc/alternatives`, `/etc/passwd`, `/etc/group`, and `/etc/nsswitch.conf`;
- read-only workspace; the only writable bind is a private cache directory
  under `~/.cache/anvil/lsp/...` with mode 0700 and a pre-created `HOME`;
- `/proc`, `/dev`, and a private `/tmp`;
- `--die-with-parent`, `--new-session`, `--cap-drop ALL`, `--clearenv`, and a
  minimal explicit environment;
- a raw cBPF seccomp filter passed as `--seccomp 3`:
  - denies `ptrace`, process-vm reads/writes, mount/namespace operations,
    module loading, keyring operations, BPF, `perf_event_open`, `userfaultfd`,
    and io_uring. `execve` is deliberately allowed: bubblewrap installs the
    seccomp filter immediately before its own `execvp()` of the payload, so an
    exec-deny filter would prevent clangd from starting. The payload runs with
    `no_new_privs`, a read-only workspace, a private cache, and no network;
    exec cannot reach outside that namespace or gain privileges.
  - denies non-AF_UNIX sockets, `connect`, `bind`, `listen`, `accept*`, `sendto`,
    and `recvfrom`; network namespaces add a second layer where available.

`.clangd` project configuration is disabled by default (`--enable-config=false`)
because it is untrusted project input. `compile_commands.json` is treated as
data, but its flags still influence clangd. A malicious flag such as
`-fplugin=` can load code into clangd; the sandbox contains that code (no
network, read-only workspace), but it can read project files, crash
clangd, and consume the private cache. This is a residual risk, not a VM
boundary.

Ubuntu 23.10 and later (24.04 and 26.04 in the matrix) restrict unprivileged
user namespaces through AppArmor. Anvil ships a profile that attaches to
**exactly one binary, `/usr/lib/anvil/anvil-core`** (`/etc/apparmor.d/anvil`,
`flags=(unconfined)` with `userns`), and to nothing else. It does not cover the
GTK shell: an attached profile is inherited by every child, and confining the
shell would put WebKit's processes under it (BUG-019). If unprivileged user namespaces are denied
anyway, bwrap fails with `setting up uid map: Permission denied`, release
builds fail closed, and language-server startup is refused with the reason
shown in the UI. There is no silent unsandboxed fallback.

This is a security invariant, not a packaging preference. 0.0.4-1 shipped
`/etc/apparmor.d/anvil-bwrap`, a second profile attached to `/usr/bin/bwrap`.
AppArmor allows one profile per executable, so it **displaced** the
distribution's `bwrap` profile (`bwrap-userns-restrict`, which also defines
`unpriv_bwrap` and the `pix` stacking rules), broke sandboxed image loaders for
every GTK application, and took the desktop down (BUG-016). An AppArmor
attachment is global: a package that adds a "harmless" profile for a shared
binary silently rewrites another component's sandbox. Anvil therefore confines only
its own executables, and both `stage-deb.sh` and `verify-deb.sh` parse the
profile's attachment stanzas and fail a package that names a binary it does not
install.

### 4.4 IPC validation and UI compromise

- The shell accepts messages only from the local page's `window.webkit` handler.
  Navigation is restricted to the exact packaged `index.html`; new windows,
  downloads, permissions, and remote subresources are denied.
- The page is loaded from a packaged `file://` asset directory with a strict CSP:
  `default-src 'none'`, scripts/styles from self, `connect-src 'none'`,
  `frame-src 'none'`, `object-src 'none'`, `base-uri 'none'`, and
  `form-action 'none'`. No `unsafe-eval` is required.
- WebKit settings disable WebGL, plugins, media, WebAudio, page cache, HTML5
  local storage, offline cache, and developer extras in release builds.
- Every UI request carries `apiVersion: 1`; the core rejects missing or unknown
  versions.
- Every core method has a typed validator. Unknown fields, wrong types, missing
  required fields, oversized values, invalid UTF-8, and out-of-range numbers are
  rejected before reaching services.
- The shell's local methods (`shell/openFolder`, `shell/setTitle`, etc.) do not
  touch the filesystem beyond native GTK dialogs and the window title.
- `shell/listFonts` only enumerates fontconfig families read-only, caps the
  result at 300 entries, and returns data rendered as React text nodes. Font
  family names never become raw CSS: the core and UI accept a conservative
  character set (no quotes, braces, semicolons, backslashes, or control
  characters) and the UI builds the quoted family plus a fixed fallback stack.
- Appearance settings (`ui.theme`, `ui.language`, font keys) are allowlisted
  enums or validated strings. The shell reads only the bounded, allowlisted
  `ui.theme` id from `settings.json` for first paint; the core re-validates
  every write. No appearance value causes a process spawn, network request, or
  path access.
- Workspace selection is mediated by the shell. Only the command-line
  workspace, paths returned by native GTK dialogs, and paths in the user's
  `recent.json` are allowed to become a workspace root. An arbitrary
  `workspace/open` from the UI is rejected with `PathOutsideWorkspace`, so an
  XSS cannot silently widen the jail to `$HOME` or `/etc`. A shell-mediated
  test verifies that `/etc` is rejected and the CLI workspace is accepted.
- If an XSS succeeds, it can call only the exposed core methods. It cannot open
  a network connection, load remote content, spawn a shell, or escape the
  workspace path jail. It could reopen a previously approved recent workspace,
  read/modify files inside that workspace, and corrupt the editor UI; this is a
  serious but bounded impact.

### 4.5 Secrets and logs

- Anvil 0.0.1 has no Git credentials, AI keys, or account tokens. No secret
  store is exposed, and no secrets are written to `settings.json`.
- Settings and recent/workspace state are mode 0600 under a 0700 config
  directory.
- Security audit events are JSON Lines in
  `~/.config/anvil/logs/security.log`, mode 0600, rotated at 10 MiB × 5.
- Log messages and language-server log/stderr lines pass through redaction:
  Authorization headers, bearer tokens, `token=`, `password=`, `api_key=`, and
  similar key/value pairs are masked; sensitive JSON keys are replaced; file
  contents are never logged.
- Arguments are never shell-interpolated, so log lines cannot become commands.
- Future secret-bearing features must use libsecret through D-Bus; the UI must
  never receive a secret.

### 4.6 Update channel and package integrity

- The package is a normal Debian package; installation and upgrades use APT.
- The local APT repository metadata is signed with a demonstration Ed25519 key
  in this source tree. Production releases must use an offline release key and
  publish the public key through an HTTPS channel.
- There is no automatic updater in 0.0.1 and no network access from the app.
- The package contains an SBOM and the Apache-2.0 license text.
- The `postinst`/`postrm` scripts do not execute project content and do not
  delete user data under `~/.config/anvil`.

### 4.7. Git process profile

- Git is spawned with an argv array (`git --no-optional-locks -c … <subcommand>`)
  and a fixed minimal environment: `PATH`, `LANG`, `LC_ALL`, `HOME` (needed for
  commit identity), `GIT_TERMINAL_PROMPT=0`, `GIT_ASKPASS=/bin/true`,
  `GIT_OPTIONAL_LOCKS=0`, `GIT_CONFIG_NOSYSTEM=1`, `GIT_PAGER=cat`. No other
  inherited variables reach it.
- Repository-controlled execution is disabled: `core.hooksPath=/dev/null`,
  `core.fsmonitor=false`, `diff.external=` plus `--no-ext-diff --no-textconv`,
  `commit.gpgsign=false`, `core.pager=cat`.
- Clean/smudge drivers configured in the repository are enumerated and replaced
  with a pass-through (`clean=cat`, `smudge=cat`, `required=false`) before
  staging. A repository that defines a `process` filter is refused with
  `PermissionDenied` rather than executed.
- 0.0.4 adds local operations (branches, hunk staging, history, blame, stash,
  merge/rebase, discard) and network operations. Every one of them goes through
  the same spawn helper and the same hardening keys; nothing was special-cased.
- `git clone` runs outside an open workspace by design: it starts in the
  chosen destination's parent directory and creates one entry there. The
  destination comes from the native folder dialog, never from a typed path,
  and must be absolute, must not contain `..`, and must be empty or absent.
- `git/applySelection` feeds a patch to `git apply --cached` over stdin, so no
  shell and no temporary file is involved. The patch is built from the selected
  line ids only, and is rejected when the diff fingerprint changed between
  display and apply.
- `git/discard` is the only operation that destroys worktree content. It is
  reachable only from a confirmation dialog that names the exact files, and
  uses `git checkout --` for tracked files and `git clean -f -d` for untracked
  ones.
- Paths are workspace-relative and validated by the shared path validator.
  Output is bounded (4 MiB, 5000 status entries, 512 KiB diff), and every spawn
  is written to the audit log with the subcommand, exit code, and workspace.
  Commit message text is never logged.
- Residual risk: Git itself parses the repository and index. A Git vulnerability
  reachable through status/diff/index writes would affect the user, as it would
  in any editor. Git runs without filesystem namespaces because it must write
  `.git/index`; a future release should wrap it in bubblewrap with a writable
  `.git` and a read-only worktree.

### 4.7b. Network Git and credentials (shipped in 0.0.4)

- The only outbound path from Anvil is Git, and only on an explicit,
  user-confirmed action naming the remote and refspec. No background fetch, no
  polling, no telemetry. This narrows §2.1.5 rather than weakening it: the rule
  already allows an explicitly opt-in, documented feature.
- Credentials resolve in this order: Git's own credential helper
  (`GIT_TERMINAL_PROMPT=0`, so it can never block on a terminal prompt), then
  libsecret through D-Bus. SSH uses the user's agent and Git's own handling of
  `~/.ssh`; Anvil never reads key material.
- A token typed into Anvil goes from the WebKit process to the core once, then
  into libsecret. It is never echoed to the UI, written to settings or state,
  or included in `system/info`.
- URLs with embedded credentials (`https://user:token@host/...`) are rejected
  before spawn and redacted from errors. Redaction also covers
  `Authorization:` headers, `Password for ...` prompts, and helper output.
- Transport security is Git's: `https://` or `ssh://`, no TLS downgrade, no
  `GIT_SSL_NO_VERIFY`, no extra CA override.
- The audit log records remote, refspec, direction, and exit code, never a
  credential or a fragment of one.
- If the user chooses `libsecret` and it is unavailable, the operation fails
  closed; there is no plaintext fallback.

**Implementation notes (0.0.4).**

- "libsecret is installed" and "a keyring answers" are reported separately
  (`libsecretLibrary` and `libsecretAvailable` in `git/credentialStatus`): a
  userland such as Astra ships `libsecret-1.so.0` with no Secret Service, and
  the settings dialog says so instead of promising a keyring it cannot reach.
- libsecret is **not linked**: `core/src/security/secrets.cpp` dlopens
  `libsecret-1.so.0` and resolves `secret_password_{lookup,store,clear}_sync`
  at runtime. This is what lets one package work on Astra and 20.04 userlands
  that ship no Secret Service, and it keeps the build free of a
  libsecret-1-dev requirement. When the library or a symbol is missing,
  `git_libsecret_available()` is false and the keyring mode is refused with
  `KeyringUnavailable`.
- The only process that reads or writes the keyring is
  `/usr/lib/anvil/anvil-git-credential`, installed beside `anvil-core`. Git
  invokes it as a credential helper
  (`credential.helper=<path>`, preceded by an empty helper value so the user's
  helper cannot also answer). Its argv is fixed by Git's helper protocol, and
  it never prints a secret except the `get` response Git itself requested.
- Anvil's core never receives the secret in the network path. The core can
  receive a token from the UI only in the explicit dialog
  (`git/credentialStore`), and it wipes its local copies with
  `secrets::wipe()` after the keyring write. The reply to the UI carries a
  boolean, never the value.
- `git.credentialMode=prompt` does not make Anvil ask on Git's behalf: Git
  still runs with `GIT_TERMINAL_PROMPT=0` and `GIT_ASKPASS=/bin/true`. The
  dialog appears only after a transport failure that looks like an exhausted
  credential path, and the action is retried by the user, not automatically.
- `SSH_AUTH_SOCK` and `XDG_RUNTIME_DIR` are passed to network spawns only.
  They are paths, not secrets. Anvil never reads `~/.ssh`.
- Force-push uses `--force-with-lease` and requires its own checkbox; a plain
  `--force` is never issued.

### 4.7c. Code navigation and rename (0.0.4)

- The outline and Go to Symbol in File return whatever clangd answered, bounded
  to 5000 entries, flattened with a depth and a 1-based line. Navigation itself
  starts no process.
- Go to Symbol in Workspace reads source files lexically. It walks at most 4000
  files of at most 1 MiB, skips `.git`, `build`, `node_modules`, `target` and
  similar directories, and never executes project content. It is a name index,
  not a parser, and it is documented as such: results can include a declaration
  that a compiler would reject.
- Rename is a two-call flow. `lsp/renamePreview` turns clangd's WorkspaceEdit
  into a per-file preview and returns each file's current mtime;
  `lsp/renameApply` re-validates every path through the workspace jail, checks
  every mtime, renders every file in memory, and only then writes with the
  atomic temp-file + fsync + rename path. A stale file or an out-of-range or
  overlapping edit aborts before the first write, so a rename is never
  half-applied. Paths outside the workspace are refused by the jail, and the
  workspace edit file count, edit count, and text sizes are bounded.

### 4.8. Resource exhaustion

- Bounded IPC lines, JSON depth, file sizes, directory listings, watcher event
  batches, diagnostic counts, search results, and thread-pool queues.
- File watching is recursive but capped (4096 watches, depth 32) and ignores
  `.git`, `node_modules`, `build`, `target`, `.cache`, `dist`, and `.anvil`.
  `IN_Q_OVERFLOW` results in a rescan event, not a crash.
- The LSP reader enforces header/body limits and cancels timed-out requests.
- The editor's model count is bounded by open tabs; models are disposed on
  close.
- The core stops idle clangd after five minutes without open documents.

## 5. Residual risks and accepted limitations

1. **WebKitGTK zero-day or renderer escape.** A compromised engine can defeat
   the app-level boundary. Mitigations are system updates, no remote content,
   no network, CSP, and the fact that the web process is itself sandboxed by
   WebKitGTK.
2. **clangd plugin flags.** A hostile `compile_commands.json` can load code
   into clangd. It remains inside bubblewrap + seccomp with a read-only
   workspace, but can read project files and cause denial of service.
3. **The development override is used by tests only.** `scripts/test-clangd.sh`
   starts clangd through the documented dev override when the environment
   cannot create user namespaces. That requires an `ANVIL_DEV_MODE` build, the
   `ANVIL_DEV_UNSAFE_LSP=1` environment variable and the
   `security.allowUnsandboxedLsp` setting, and it is written to the audit log.
   The release package is built without `ANVIL_DEV_MODE`, so the path is
   compiled out; a packaged install still fails closed.
4. **bubblewrap availability.** Ubuntu 24.04/26.04 desktops support user namespaces;
   restricted containers may not. In those environments the release app fails
   closed for LSP rather than silently dropping isolation. The 0.0.3 matrix
   relies on this: inside build containers the sandbox is unavailable, and
   `scripts/smoke-deb.sh` asserts that the self-test reports *why* instead of
   accepting an unexplained "sandbox off" as success.
4. **No independent verification of clangd.** Anvil trusts the system package
   manager for the clangd binary. Future releases should verify a pinned
   package version or signature.
5. **Secret storage arrives with network Git.** IMP-014 adds libsecret/D-Bus
   integration in 0.0.4 before clone/fetch/pull/push ship. Plaintext JSON is
   never used. Until then, no Anvil feature stores a secret.
6. **No build/debug/terminal sandbox yet.** Those features are not implemented;
   when they are, they need separate capability profiles. Running arbitrary
   project build scripts would be a much larger trust decision and is explicitly
   deferred.
7. **Test-key signing.** The repository signing key generated by the local
   packaging script is a demonstration key. It must not be used for public
   distribution.
8. **The bwrap AppArmor profile widens `userns` for `/usr/bin/bwrap`.** On
   24.04 and 26.04 the package installs it because Ubuntu otherwise blocks the
   language-server sandbox. It is deliberately limited to that binary, is a
   conffile, and is removed on purge. It is not shipped on 20.04 or 22.04,
   where no such restriction exists. This profile is required for the sandbox
   to exist at all; without it Anvil refuses clangd rather than running it
   unconfined.

## 6. Security test coverage

The test suite (`core/tests`, 78 cases) covers:

- every IPC validator: malformed types, unknown fields, missing fields,
  oversized payloads, traversal, absolute paths, NUL/control characters,
  invalid UTF-8, range ordering, and setting bounds;
- JSON-RPC framing, depth limits, and API version rejection;
- path jail and symlink escape;
- atomic writes and mtime conflicts;
- seccomp filter size, exec policy, and AF_INET socket denial;
- sandbox argv construction, fail-closed behavior, writable-path containment,
  trusted program prefixes, and no `sh -c`;
- security log redaction;
- LSP transport framing and a fake-server handshake/diagnostic/hover test;
- a full core JSON-RPC lifecycle over stdio, including a malicious path and a
  missing API version;
- a shell-level workspace allowlist test: `/etc` is rejected and the CLI
  workspace is accepted.

Manual and E2E evidence for the UI (screenshots, hover, diagnostics) is recorded
in `docs/benchmarks.md` and `docs/screenshots/`.
