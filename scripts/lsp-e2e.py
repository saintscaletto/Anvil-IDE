#!/usr/bin/env python3
"""Drive anvil-core over stdio and assert that real clangd answers.

This is the end-to-end check for the product's headline feature: C/C++
intelligence from clangd, reached through the same JSON-RPC contract the UI
uses. It runs a real language server, not a fake one.

What it proves, in order:
  1. `workspace/open` accepts the fixture project;
  2. `lsp/ensure` starts clangd (sandboxed when user namespaces work, through
     the documented development override otherwise — the mode is reported);
  3. `lsp/didOpen` synchronises a document;
  4. `lsp/hover` returns type information for a real symbol;
  5. `lsp/completion` returns candidates.

Exit codes: 0 = pass, 1 = a check failed, 2 = could not run (missing inputs).
"""

import json
import os
import queue
import subprocess
import sys
import threading
import time

FIXTURE = os.environ.get("ANVIL_LSP_FIXTURE", "")
CORE = os.environ.get("ANVIL_LSP_CORE", "")
CLANGD = os.environ.get("ANVIL_LSP_CLANGD", "clangd")
TIMEOUT = float(os.environ.get("ANVIL_LSP_TIMEOUT", "60"))

failures = []


def fail(message):
    failures.append(message)
    print(f"  [FAIL] {message}", file=sys.stderr)


def ok(message):
    print(f"  [ok] {message}")


class Core:
    def __init__(self, core_path, workdir):
        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "LANG": "C.UTF-8",
            "HOME": os.path.join(workdir, "home"),
            "ANVIL_CONFIG_DIR": os.path.join(workdir, "config"),
            "ANVIL_CACHE_DIR": os.path.join(workdir, "cache"),
        }
        # The development override only exists in ANVIL_DEV_MODE builds and is
        # used only when the sandbox cannot start here.
        if os.environ.get("ANVIL_LSP_ALLOW_UNSANDBOXED") == "1":
            env["ANVIL_DEV_UNSAFE_LSP"] = "1"
            # An extracted clangd (not installed system-wide) needs its own
            # library directory; the core passes this on in dev mode only.
            if os.environ.get("ANVIL_DEV_LD_LIBRARY_PATH"):
                env["ANVIL_DEV_LD_LIBRARY_PATH"] = os.environ["ANVIL_DEV_LD_LIBRARY_PATH"]
        if os.environ.get("ANVIL_LSP_DEBUG"):
            print(f"  [debug] core env: {sorted(env)}", file=sys.stderr)
        os.makedirs(env["HOME"], exist_ok=True)
        os.makedirs(env["ANVIL_CONFIG_DIR"], exist_ok=True)
        os.makedirs(env["ANVIL_CACHE_DIR"], exist_ok=True)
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
        message = {
            "jsonrpc": "2.0",
            "id": request_id,
            "method": method,
            "params": params or {},
            "apiVersion": 1,
        }
        self.process.stdin.write(json.dumps(message) + "\n")
        self.process.stdin.flush()
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                response = self.responses.get(timeout=max(0.1, deadline - time.time()))
            except queue.Empty:
                break
            if response.get("id") == request_id:
                return response
            # Out-of-order response for another id: keep it for its caller.
            self.responses.put(response)
            time.sleep(0.01)
        raise TimeoutError(f"{method} did not answer within {timeout:.0f}s")

    def wait_notification(self, method, timeout=TIMEOUT):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                message = self.notifications.get(
                    timeout=max(0.1, deadline - time.time())
                )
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
    """A JSON-RPC error from the core, with its numeric code."""

    def __init__(self, error):
        super().__init__(error.get("message", "unknown error"))
        self.code = error.get("code")


def result_of(response):
    if "error" in response:
        raise ApiError(response["error"])
    return response.get("result", {})


def main():
    if not CORE or not os.path.isfile(CORE):
        print(f"error: ANVIL_LSP_CORE is not a file: {CORE!r}", file=sys.stderr)
        return 2
    if not FIXTURE or not os.path.isdir(FIXTURE):
        print(f"error: ANVIL_LSP_FIXTURE is not a directory: {FIXTURE!r}", file=sys.stderr)
        return 2

    workdir = os.environ.get("ANVIL_LSP_WORK", "/tmp")
    core = Core(CORE, workdir)
    sandboxed = True
    try:
        opened = result_of(core.call("workspace/open", {"path": FIXTURE}))
        ok(f"workspace/open: {opened.get('name', '?')}")

        # clangd path and the sandbox fallback are settings, exactly as the UI
        # sets them.
        core.call("settings/set", {"key": "lsp.clangdPath", "value": CLANGD})

        def ensure():
            return result_of(core.call("lsp/ensure", {"path": "src/main.cpp", "languageId": "cpp"}))

        # When the caller already knows the sandbox cannot start here, enable
        # the override first: the manager caches a failure for two seconds to
        # avoid restart storms, so a deliberate first failure would make the
        # retry lose a race against that cache.
        allow_unsandboxed = os.environ.get("ANVIL_LSP_ALLOW_UNSANDBOXED") == "1"
        if allow_unsandboxed:
            sandboxed = False
            core.call(
                "settings/set",
                {"key": "security.allowUnsandboxedLsp", "value": True},
            )

        try:
            state = ensure()
        except ApiError as error:
            # The refusal comes from the sandbox: either bubblewrap cannot
            # create a namespace here (-32009), or the manager reports the
            # sandbox's verdict that clangd is outside the trusted prefixes
            # (-32010 with that message). The development override is only
            # used when the caller allowed it.
            refusal = str(error).lower()
            sandbox_refusal = (
                error.code == -32009
                or "trusted system prefixes" in refusal
                or "bubblewrap" in refusal
            )
            if not sandbox_refusal or os.environ.get(
                "ANVIL_LSP_ALLOW_UNSANDBOXED"
            ) != "1":
                raise
            print(f"  [note] sandboxed start refused ({error})")
            print("         using the documented development override in this environment")
            sandboxed = False
            core.call("settings/set", {"key": "security.allowUnsandboxedLsp", "value": True})
            # The manager caches a failed start for two seconds on purpose.
            time.sleep(2.5)
            state = ensure()
        ok(f"lsp/ensure: clangd {'sandboxed' if sandboxed else 'UNSANDBOXED (dev override)'}")

        with open(os.path.join(FIXTURE, "src", "main.cpp"), encoding="utf-8") as handle:
            text = handle.read()
        core.call(
            "lsp/didOpen",
            {"path": "src/main.cpp", "languageId": "cpp", "text": text, "version": 1},
        )
        ok("lsp/didOpen: document synchronised")

        # The standard-library probe is opened too; its hover is the positive
        # proof that libstdc++ resolved (see the check below).
        probe_path = "src/stdprobe.cpp"
        with open(os.path.join(FIXTURE, probe_path), encoding="utf-8") as handle:
            probe_text = handle.read()
        core.call(
            "lsp/didOpen",
            {"path": probe_path, "languageId": "cpp", "text": probe_text, "version": 1},
        )

        # Collect diagnostics until a non-empty set arrives or the budget runs
        # out, and fail on any unresolved header.
        #
        # "No diagnostics" is a valid outcome, not a failure: clangd publishes
        # an empty set on didOpen and some versions publish nothing at all for
        # a clean file (clangd 10 on Ubuntu 20.04 does exactly that). The
        # positive proof that clangd parsed the project is the hover,
        # definition and completion checks below; this one exists to catch the
        # opposite failure, where <string> does not resolve and the editor shows
        # "file not found" on every standard header (BUG-018).
        collected = []
        deadline = time.time() + min(TIMEOUT, 30)
        while time.time() < deadline:
            message = core.wait_notification(
                "lsp:diagnostics", timeout=max(1.0, deadline - time.time())
            )
            if message is None:
                break
            payload = message.get("params", {})
            items = payload.get("diagnostics", [])
            collected.extend(items)
            if items:
                break

        missing = [
            item.get("message", "")
            for item in collected
            if "file not found" in item.get("message", "")
        ]

        # clangd answers empty while it indexes, so ask repeatedly instead of
        # asserting on the first reply. This mirrors what the editor does.
        def poll(description, request, accept, budget=60.0):
            deadline = time.time() + budget
            last = None
            while time.time() < deadline:
                last = result_of(core.call(request[0], request[1], timeout=TIMEOUT))
                if accept(last):
                    return last
                time.sleep(1.0)
            return last

        # Positive proof that the C++ standard library resolved: hover over
        # `std::vector` in the probe file. With no system include paths clangd
        # returns null here, whatever its version decides to publish as
        # diagnostics. This is the check that makes BUG-018 catchable on every
        # supported release, not only where diagnostics happen to be emitted.
        hover_probe = poll(
            "std hover",
            ("lsp/hover", {"path": probe_path, "line": 4, "character": 12}),
            lambda result: bool(result) and "vector" in json.dumps(result).lower(),
        )
        if not hover_probe or "vector" not in json.dumps(hover_probe).lower():
            fail(f"std::vector did not resolve: {json.dumps(hover_probe)[:200]}")
        elif missing:
            fail(f"a header did not resolve: {missing[0][:160]}")
        elif not collected:
            ok("clangd reported no diagnostics; std::vector resolves")
        else:
            ok("no unresolved headers; std::vector resolves")

        # `engine.greet()` on line 8 (1-based) -> index 7, `greet` at column 24.
        def hover_has_content(result):
            text = json.dumps(result)
            return bool(text.strip()) and text not in ("{}", "null", '{"contents": ""}')

        # Hover on the variable `engine` (line 7, 1-based -> index 6). It is a
        # project type, so an answer proves clangd parsed the file and resolved
        # `engine.h`, not just that it started.
        hover = poll(
            "hover",
            ("lsp/hover", {"path": "src/main.cpp", "line": 6, "character": 12}),
            hover_has_content,
        )
        if os.environ.get("ANVIL_LSP_DEBUG"):
            print(f"  [debug] hover raw: {json.dumps(hover)[:300]}", file=sys.stderr)
        if not hover_has_content(hover):
            fail("lsp/hover returned no information for `engine`")
        else:
            ok("lsp/hover: type information returned")

        # Go to definition must land in the project header, which also proves
        # the include path from the compile database reached clangd (BUG-001).
        def definition_in_header(result):
            text = json.dumps(result)
            return "engine.h" in text

        definition = poll(
            "definition",
            ("lsp/definition", {"path": "src/main.cpp", "line": 6, "character": 6}),
            definition_in_header,
        )
        if not definition_in_header(definition):
            fail(f"lsp/definition did not resolve engine.h: {json.dumps(definition)[:300]}")
        else:
            ok("lsp/definition: resolved a symbol in engine.h (include path works)")

        def completion_has_items(result):
            items = result.get("items") if isinstance(result, dict) else None
            return bool(items)

        completion = poll(
            "completion",
            ("lsp/completion", {"path": "src/main.cpp", "line": 7, "character": 22}),
            completion_has_items,
        )
        items = completion.get("items") if isinstance(completion, dict) else None
        if not items:
            fail(f"lsp/completion returned no candidates: {json.dumps(completion)[:200]}")
        else:
            ok(f"lsp/completion: {len(items)} candidate(s)")

        status = result_of(core.call("lsp/status"))
        ok(f"lsp/status: {json.dumps(status)[:160]}")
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

    if failures:
        return 1
    mode = "sandboxed" if sandboxed else "unsandboxed dev override"
    print(f"clangd end-to-end: PASS ({mode})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
