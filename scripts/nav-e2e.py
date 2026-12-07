#!/usr/bin/env python3
"""Prove code navigation (IMP-012) end to end against a real clangd.

The outline, Go to Symbol, references and rename all go through clangd. The
core unit tests cover the workspace-edit renderer and the symbol index, but a
fake language server cannot prove that clangd's own answers survive our
normalisation. This script drives the same JSON-RPC contract the UI uses.

What it proves, in order:
  1. `workspace/open` accepts a copy of the fixture project;
  2. `lsp/documentSymbols` returns symbols with name/kind/depth/line and the
     project's real declarations;
  3. `lsp/references` resolves a project type across files;
  4. `lsp/renamePreview` turns clangd's WorkspaceEdit into a preview with a
     per-file mtime, edit list and before/after lines;
  5. `lsp/renameApply` rewrites every affected file on disk;
  6. a second apply with the same (now stale) payload is refused with a
     conflict instead of overwriting the file again;
  7. a rename clangd itself rejects comes back as a JSON-RPC error, not a
     silent no-op.

The fixture is copied to a temporary directory and its compile database is
regenerated for the copy: the checked-in one records the build machine's path
and would point clangd at a tree that does not exist here.

Exit codes: 0 = pass, 1 = a check failed, 2 = could not run.
"""

import json
import os
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
import time

CORE = os.environ.get("ANVIL_NAV_CORE", "")
FIXTURE = os.environ.get("ANVIL_NAV_FIXTURE", "")
CLANGD = os.environ.get("ANVIL_NAV_CLANGD", "clangd")
TIMEOUT = float(os.environ.get("ANVIL_NAV_TIMEOUT", "60"))

failures = []


def fail(message):
    failures.append(message)
    print(f"  [FAIL] {message}", file=sys.stderr)


def ok(message):
    print(f"  [ok] {message}")


class Core:
    """The anvil-core child, speaking newline-delimited JSON-RPC over stdio."""

    def __init__(self, core_path, workdir):
        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "LANG": "C.UTF-8",
            "HOME": os.path.join(workdir, "home"),
            "ANVIL_CONFIG_DIR": os.path.join(workdir, "config"),
            "ANVIL_CACHE_DIR": os.path.join(workdir, "cache"),
        }
        if os.environ.get("ANVIL_NAV_ALLOW_UNSANDBOXED") == "1":
            env["ANVIL_DEV_UNSAFE_LSP"] = "1"
            if os.environ.get("ANVIL_DEV_LD_LIBRARY_PATH"):
                env["ANVIL_DEV_LD_LIBRARY_PATH"] = os.environ["ANVIL_DEV_LD_LIBRARY_PATH"]
        for key in ("HOME", "ANVIL_CONFIG_DIR", "ANVIL_CACHE_DIR"):
            os.makedirs(env[key], exist_ok=True)
        self.process = subprocess.Popen(
            [core_path, "--stdio"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            cwd=workdir,
            env=env,
            text=True,
            bufsize=1,
        )
        self.responses = queue.Queue()
        self.notifications = queue.Queue()
        self.stderr_lines = []
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=self._read_stderr, daemon=True).start()
        self.next_id = 1

    def _read(self):
        for line in self.process.stdout:
            line = line.strip()
            if not line:
                continue
            try:
                message = json.loads(line)
            except json.JSONDecodeError:
                continue
            if "id" in message and ("result" in message or "error" in message):
                self.responses.put(message)
            else:
                self.notifications.put(message)

    def _read_stderr(self):
        for line in self.process.stderr:
            self.stderr_lines.append(line.rstrip())

    def call(self, method, params=None, timeout=TIMEOUT):
        request_id = self.next_id
        self.next_id += 1
        self.process.stdin.write(
            json.dumps(
                {
                    "jsonrpc": "2.0",
                    "id": request_id,
                    "method": method,
                    "params": params or {},
                    "apiVersion": 1,
                }
            )
            + "\n"
        )
        self.process.stdin.flush()
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                response = self.responses.get(timeout=max(0.1, deadline - time.time()))
            except queue.Empty:
                break
            if response.get("id") == request_id:
                return response
            self.responses.put(response)
            time.sleep(0.01)
        raise TimeoutError(f"{method} did not answer within {timeout:.0f}s")

    def wait_notification(self, method, timeout=TIMEOUT):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                message = self.notifications.get(timeout=max(0.1, deadline - time.time()))
            except queue.Empty:
                break
            if message.get("method") == method:
                return message
            self.notifications.put(message)
            time.sleep(0.01)
        return None

    def close(self):
        try:
            self.process.stdin.close()
        except Exception:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()


class ApiError(RuntimeError):
    def __init__(self, error):
        super().__init__(error.get("message", "unknown error"))
        self.code = error.get("code")


def result_of(response):
    if "error" in response:
        raise ApiError(response["error"])
    return response.get("result", {})


def copy_fixture(source, destination):
    """Copy the fixture and give it a compile database that points at the copy.

    The checked-in `build/compile_commands.json` records the path of the
    machine that generated it, so clangd would resolve includes against a tree
    that is not here. Writing the database ourselves keeps this script free of
    a cmake dependency on every supported release.
    """
    shutil.copytree(
        source,
        destination,
        ignore=shutil.ignore_patterns("build", ".git"),
    )
    build = os.path.join(destination, "build")
    os.makedirs(build, exist_ok=True)
    entries = []
    for name in ("src/main.cpp", "src/engine.cpp"):
        source_file = os.path.join(destination, name)
        entries.append(
            {
                "directory": build,
                "command": f"c++ -I{os.path.join(destination, 'include')} "
                f"-std=c++20 -c {source_file}",
                "file": source_file,
            }
        )
    with open(os.path.join(build, "compile_commands.json"), "w", encoding="utf-8") as handle:
        json.dump(entries, handle, indent=2)


def main():
    if not CORE or not os.path.isfile(CORE):
        print(f"error: ANVIL_NAV_CORE is not a file: {CORE!r}", file=sys.stderr)
        return 2
    if not FIXTURE or not os.path.isdir(FIXTURE):
        print(f"error: ANVIL_NAV_FIXTURE is not a directory: {FIXTURE!r}", file=sys.stderr)
        return 2

    workdir = tempfile.mkdtemp(prefix="anvil-nav-")
    project = os.path.join(workdir, "sample_cpp")
    copy_fixture(FIXTURE, project)

    core = Core(CORE, workdir)
    sandboxed = True
    try:
        opened = result_of(core.call("workspace/open", {"path": project}))
        ok(f"workspace/open: {opened.get('name', '?')}")
        core.call("settings/set", {"key": "lsp.clangdPath", "value": CLANGD})

        allow_unsandboxed = os.environ.get("ANVIL_NAV_ALLOW_UNSANDBOXED") == "1"
        if allow_unsandboxed:
            sandboxed = False
            core.call(
                "settings/set", {"key": "security.allowUnsandboxedLsp", "value": True}
            )

        try:
            result_of(core.call("lsp/ensure", {"path": "src/main.cpp", "languageId": "cpp"}))
        except ApiError as error:
            refusal = str(error).lower()
            sandbox_refusal = (
                error.code == -32009 or "trusted system prefixes" in refusal or "bubblewrap" in refusal
            )
            if not sandbox_refusal or not allow_unsandboxed:
                raise
            print(f"  [note] sandboxed start refused ({error}); using the dev override")
            sandboxed = False
            core.call(
                "settings/set", {"key": "security.allowUnsandboxedLsp", "value": True}
            )
            # The manager caches a failed start for two seconds on purpose.
            time.sleep(2.5)
            result_of(core.call("lsp/ensure", {"path": "src/main.cpp", "languageId": "cpp"}))
        ok(f"lsp/ensure: clangd {'sandboxed' if sandboxed else 'UNSANDBOXED (dev override)'}")

        for relative in ("include/engine.h", "src/engine.cpp", "src/main.cpp"):
            with open(os.path.join(project, relative), encoding="utf-8") as handle:
                text = handle.read()
            result_of(
                core.call(
                    "lsp/didOpen",
                    {"path": relative, "languageId": "cpp", "text": text, "version": 1},
                )
            )
        ok("lsp/didOpen: three documents synchronised")
        core.wait_notification("lsp:diagnostics", timeout=min(TIMEOUT, 30))

        def poll(request, accept, budget=60.0):
            deadline = time.time() + budget
            last = None
            while time.time() < deadline:
                last = result_of(core.call(request[0], request[1], timeout=TIMEOUT))
                if accept(last):
                    return last
                time.sleep(1.0)
            return last

        # ---- 2. document symbols -------------------------------------------
        symbols = poll(
            ("lsp/documentSymbols", {"path": "include/engine.h"}),
            lambda result: bool(result.get("symbols")),
        )
        entries = symbols.get("symbols") if isinstance(symbols, dict) else None
        if not entries:
            fail(f"lsp/documentSymbols returned nothing: {json.dumps(symbols)[:300]}")
        else:
            names = {entry.get("name") for entry in entries}
            bad = [
                entry
                for entry in entries
                if not entry.get("name")
                or "kind" not in entry
                or "depth" not in entry
                or not isinstance(entry.get("line"), int)
                or entry["line"] < 1
            ]
            if bad:
                fail(f"lsp/documentSymbols entries are malformed: {json.dumps(bad[:3])}")
            elif "Engine" not in names:
                fail(f"lsp/documentSymbols does not list Engine: {sorted(names)}")
            else:
                ok(f"lsp/documentSymbols: {len(entries)} symbol(s), Engine present")

        # ---- 3. references --------------------------------------------------
        # `Engine` at include/engine.h:5, column 7 (1-based) -> 4 / 6.
        # Wait for an answer that includes main.cpp, not merely the first
        # non-empty one. clangd answers from what it has parsed so far, and with
        # real system headers main.cpp takes longer to parse than the headers
        # themselves; the earlier "any location" predicate raced that.
        def references_cover_main(result):
            locations = result.get("locations")
            if not locations:
                return False
            return any(
                str(location.get("path", "")).endswith("main.cpp")
                for location in locations
            )

        references = poll(
            (
                "lsp/references",
                {"path": "include/engine.h", "line": 4, "character": 6,
                 "includeDeclaration": True},
            ),
            references_cover_main,
        )
        locations = references.get("locations") if isinstance(references, dict) else None
        if not locations:
            fail(f"lsp/references returned nothing: {json.dumps(references)[:300]}")
        else:
            paths = sorted({location.get("path") for location in locations})
            if not any(path and path.endswith("main.cpp") for path in paths):
                fail(f"lsp/references does not reach main.cpp after 60 s: {paths}")
            else:
                ok(f"lsp/references: {len(locations)} location(s) across {paths}")

        # ---- 4. rename preview ----------------------------------------------
        preview = poll(
            (
                "lsp/renamePreview",
                {"path": "include/engine.h", "line": 4, "character": 6,
                 "newName": "Vehicle"},
            ),
            lambda result: bool(result.get("files")),
        )
        files = preview.get("files") if isinstance(preview, dict) else None
        if not files:
            fail(f"lsp/renamePreview returned no files: {json.dumps(preview)[:300]}")
        else:
            broken = [
                file
                for file in files
                if not file.get("path")
                or not isinstance(file.get("expectedMtime"), int)
                or not file.get("edits")
                or not isinstance(file.get("editCount"), int)
                or file["editCount"] < 1
            ]
            header_shown = any(
                line.get("after") and "Vehicle" in line["after"]
                for file in files
                for line in file.get("lines", [])
            )
            if broken:
                fail(f"lsp/renamePreview files are malformed: {json.dumps(broken[:2])}")
            elif len(files) < 2:
                fail(f"lsp/renamePreview should touch more than one file: {len(files)}")
            elif not header_shown:
                fail("lsp/renamePreview lines do not show the new name")
            else:
                ok(
                    "lsp/renamePreview: "
                    + ", ".join(f"{file['path']} ({file['editCount']})" for file in files)
                )

            # ---- 5. rename apply -------------------------------------------
            payload = {
                "files": [
                    {
                        "path": file["path"],
                        "expectedMtime": file["expectedMtime"],
                        "edits": file["edits"],
                    }
                    for file in files
                ]
            }
            applied = result_of(core.call("lsp/renameApply", payload, timeout=TIMEOUT))
            written = applied.get("written") if isinstance(applied, dict) else None
            if not written:
                fail(f"lsp/renameApply wrote nothing: {json.dumps(applied)[:300]}")
            else:
                ok(f"lsp/renameApply: wrote {written}")
                header = os.path.join(project, "include", "engine.h")
                with open(header, encoding="utf-8") as handle:
                    text = handle.read()
                if "Vehicle" not in text:
                    fail("rename did not reach include/engine.h on disk")
                else:
                    with open(os.path.join(project, "src", "main.cpp"), encoding="utf-8") as handle:
                        main_text = handle.read()
                    if "Vehicle" not in main_text:
                        fail("rename did not reach src/main.cpp on disk")
                    else:
                        ok("rename reached every affected file on disk")

                # ---- 6. stale payload is refused ---------------------------
                # Make the file demonstrably newer than the preview recorded,
                # rather than trusting millisecond granularity to move on its own.
                stale = time.time() + 5
                for file in files:
                    os.utime(os.path.join(project, file["path"]), (stale, stale))
                try:
                    result_of(core.call("lsp/renameApply", payload, timeout=TIMEOUT))
                    fail("a stale rename payload was applied a second time")
                except ApiError as error:
                    if error.code == -32008:
                        ok("a stale rename payload is refused with a conflict")
                    else:
                        fail(f"stale rename failed with the wrong code {error.code}: {error}")

        # ---- 7. clangd rejects some renames --------------------------------
        try:
            result_of(
                core.call(
                    "lsp/renamePreview",
                    {"path": "include/engine.h", "line": 4, "character": 6,
                     "newName": "1not-an-identifier"},
                    timeout=TIMEOUT,
                )
            )
            fail("a rename to an invalid identifier was accepted")
        except ApiError as error:
            ok(f"an invalid rename is refused by clangd ({error.code}): {str(error)[:90]}")
    except TimeoutError as error:
        fail(str(error))
        print("  [note] core stderr tail:", file=sys.stderr)
        for line in core.stderr_lines[-15:]:
            print(f"         {line}", file=sys.stderr)
    except RuntimeError as error:
        fail(str(error))
        for line in core.stderr_lines[-15:]:
            print(f"         {line}", file=sys.stderr)
    finally:
        core.close()
        shutil.rmtree(workdir, ignore_errors=True)

    if failures:
        return 1
    mode = "sandboxed" if sandboxed else "unsandboxed dev override"
    print(f"navigation end-to-end: PASS ({mode})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
