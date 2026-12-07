#!/usr/bin/env python3
"""Measure IMP-011 criterion 5: Git status reflects an external change in < 1 s.

Anvil learns about a change from inotify, then re-reads `git status`. This
script drives the real core over the real stdio contract, changes a tracked file
from outside the editor (a different process writing to the path, which is what
a build, a formatter or `git checkout` does), and measures how long it takes for
`git/status` to report it.

Two numbers matter and both are reported:

  * core latency — external write to a `git/status` answer that shows the file;
  * UI budget   — the panel coalesces watcher bursts for 250 ms before asking
    (apps/desktop/src/stores/git.ts, REFRESH_DEBOUNCE_MS), so the user-visible
    bound is `250 ms + core latency + one IPC round trip`.

The assertion is on the user-visible bound, not the core alone, because that is
what the acceptance criterion promises.

Exit codes: 0 = pass, 1 = too slow, 2 = could not run.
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

CORE = os.environ.get("ANVIL_REFRESH_CORE", "")
BUDGET_MS = float(os.environ.get("ANVIL_REFRESH_BUDGET_MS", "1000"))
# Kept in step with REFRESH_DEBOUNCE_MS in apps/desktop/src/stores/git.ts.
UI_DEBOUNCE_MS = 250.0
TRIALS = int(os.environ.get("ANVIL_REFRESH_TRIALS", "5"))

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
        for key in ("HOME", "ANVIL_CONFIG_DIR", "ANVIL_CACHE_DIR"):
            os.makedirs(env[key], exist_ok=True)
        self.process = subprocess.Popen(
            [core_path, "--stdio"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            cwd=workdir,
            env=env,
            text=True,
            bufsize=1,
        )
        self.responses = queue.Queue()
        self.notifications = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()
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
            if "id" in message:
                self.responses.put(message)
            else:
                self.notifications.put(message)

    def call(self, method, params=None, timeout=30.0):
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
                response = self.responses.get(timeout=max(0.05, deadline - time.time()))
            except queue.Empty:
                break
            if response.get("id") == request_id:
                return response
            self.responses.put(response)
            time.sleep(0.005)
        raise TimeoutError(f"{method} did not answer within {timeout:.0f}s")

    def close(self):
        try:
            self.process.stdin.close()
        except Exception:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()


def result_of(response):
    if "error" in response:
        raise RuntimeError(response["error"].get("message", "error"))
    return response.get("result", {})


def git(*args, cwd):
    subprocess.run(["git", *args], cwd=cwd, check=True, capture_output=True, text=True)


def tracked_change_visible(status, path):
    for change in status.get("changes", []):
        if change.get("path") == path and (
            change.get("index") != " " or change.get("worktree") != " "
        ):
            return True
    return False


def main():
    if not CORE or not os.path.isfile(CORE):
        print(f"error: ANVIL_REFRESH_CORE is not a file: {CORE!r}", file=sys.stderr)
        return 2

    work = tempfile.mkdtemp(prefix="anvil-refresh-")
    repo = os.path.join(work, "repo")
    try:
        os.makedirs(repo)
        # No "-b main": git 2.25 on Ubuntu 20.04 predates that flag, and the
        # branch name is irrelevant to what is measured here.
        git("init", "-q", ".", cwd=repo)
        git("config", "user.name", "Anvil Test", cwd=repo)
        git("config", "user.email", "anvil@example.invalid", cwd=repo)
        with open(os.path.join(repo, "tracked.txt"), "w", encoding="utf-8") as handle:
            handle.write("one\n")
        git("add", "tracked.txt", cwd=repo)
        git("commit", "-q", "-m", "base", cwd=repo)

        core = Core(CORE, work)
        try:
            opened = result_of(core.call("workspace/open", {"path": repo}))
            if not opened.get("watch"):
                print("error: the watcher did not start; nothing to measure", file=sys.stderr)
                return 2
            clean = result_of(core.call("git/status"))
            if tracked_change_visible(clean, "tracked.txt"):
                fail("the repository was not clean at the start")
                return 1
            ok("watcher started, repository clean")

            latencies = []
            for trial in range(1, TRIALS + 1):
                # Drain anything left over from the previous trial.
                while not core.notifications.empty():
                    core.notifications.get()

                started = time.monotonic()
                with open(os.path.join(repo, "tracked.txt"), "w", encoding="utf-8") as handle:
                    handle.write(f"change {trial}\n")
                    handle.flush()
                    os.fsync(handle.fileno())

                # Wait for the watcher event, then ask for status. The event is
                # the earliest point the UI could possibly know.
                notification_deadline = started + 5.0
                saw_event = False
                while time.monotonic() < notification_deadline:
                    try:
                        message = core.notifications.get(timeout=0.05)
                    except queue.Empty:
                        continue
                    if message.get("method") == "fs:changed":
                        saw_event = True
                        break
                if not saw_event:
                    fail(f"trial {trial}: no fs:changed within 5 s")
                    continue

                visible = False
                while time.monotonic() - started < 5.0:
                    status = result_of(core.call("git/status"))
                    if tracked_change_visible(status, "tracked.txt"):
                        visible = True
                        break
                elapsed_ms = (time.monotonic() - started) * 1000.0
                if not visible:
                    fail(f"trial {trial}: git/status never reported the change")
                    continue
                latencies.append(elapsed_ms)

                # Revert through git so the next trial starts clean again.
                git("checkout", "--", "tracked.txt", cwd=repo)
                deadline = time.monotonic() + 5.0
                while time.monotonic() < deadline:
                    if not tracked_change_visible(
                        result_of(core.call("git/status")), "tracked.txt"
                    ):
                        break
                    time.sleep(0.02)

            if not latencies:
                return 1

            worst = max(latencies)
            visible_ms = UI_DEBOUNCE_MS + worst
            ok(
                "core latency over "
                f"{len(latencies)} trial(s): "
                + ", ".join(f"{value:.0f} ms" for value in latencies)
            )
            if visible_ms >= BUDGET_MS:
                fail(
                    f"user-visible refresh {visible_ms:.0f} ms "
                    f"({UI_DEBOUNCE_MS:.0f} ms debounce + {worst:.0f} ms core) "
                    f"is not under the {BUDGET_MS:.0f} ms budget"
                )
            else:
                ok(
                    f"user-visible refresh {visible_ms:.0f} ms "
                    f"({UI_DEBOUNCE_MS:.0f} ms debounce + {worst:.0f} ms core) "
                    f"is under {BUDGET_MS:.0f} ms"
                )
        finally:
            core.close()
    except (RuntimeError, TimeoutError) as error:
        fail(str(error))
    finally:
        shutil.rmtree(work, ignore_errors=True)

    if failures:
        print(f"Git status refresh: FAIL ({len(failures)})", file=sys.stderr)
        return 1
    print("Git status refresh: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
