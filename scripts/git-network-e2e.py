#!/usr/bin/env python3
"""IMP-014 end to end: credentials and network Git against a real remote.

What this proves, with the real binaries and no fakes:

  1. `git/credentialStore` writes a token into the system keyring;
  2. Git, spawned by the core, invokes `anvil-git-credential`, which reads the
     keyring and authenticates — the core itself never sees the token;
  3. `git/push` reaches an HTTPS remote that requires HTTP Basic auth, and the
     bare repository actually receives the commit;
  4. `git/fetch` authenticates the same way;
  5. a wrong token produces a clean JSON-RPC error, and re-storing the right one
     makes the next attempt succeed;
  6. the token appears nowhere in the config dir, the cache, the client
     `.git`, the remote, or the core's stderr and logs;
  7. `git/credentialErase` removes it from the keyring.

Transport is HTTPS on 127.0.0.1 with a throwaway CA. TLS is not disabled: the
test client trusts that CA through the repository's own `http.sslCAInfo`, which
is what a user behind an internal Git server does. `GIT_SSL_NO_VERIFY` is never
set (the product forbids it), and the core refuses plain `http://` URLs, so the
remote is added by the repository itself, exactly as an existing checkout has it.

Exit codes: 0 = pass, 1 = a check failed, 2 = could not run.
"""

import base64
import json
import os
import queue
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CORE = os.environ.get("ANVIL_GIT_CORE", "")
HELPER = os.environ.get("ANVIL_GIT_HELPER", "")
TIMEOUT = float(os.environ.get("ANVIL_GIT_TIMEOUT", "120"))
KEEP = os.environ.get("ANVIL_GIT_KEEP") == "1"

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
            # A real anvil is started from the desktop session and inherits the
            # session bus. The core needs it to reach the Secret Service for
            # git/credentialStore, and so does the helper Git later spawns.
            "DBUS_SESSION_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
        }
        for name in ("XDG_RUNTIME_DIR", "SSH_AUTH_SOCK"):
            if os.environ.get(name):
                env[name] = os.environ[name]
        for key in ("HOME", "ANVIL_CONFIG_DIR", "ANVIL_CACHE_DIR"):
            os.makedirs(env[key], exist_ok=True)
        self.stderr_path = os.path.join(workdir, "core.stderr")
        self.stderr_file = open(self.stderr_path, "w", encoding="utf-8")
        self.process = subprocess.Popen(
            [core_path, "--stdio"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr_file,
            cwd=workdir,
            env=env,
            text=True,
            bufsize=1,
        )
        self.responses = queue.Queue()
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

    def close(self):
        try:
            self.process.stdin.close()
        except Exception:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.kill()
        self.stderr_file.close()


class ApiError(RuntimeError):
    def __init__(self, error):
        super().__init__(error.get("message", "unknown error"))
        self.code = error.get("code")


def result_of(response):
    if "error" in response:
        raise ApiError(response["error"])
    return response.get("result", {})


def git(*args, cwd=None, check=True):
    result = subprocess.run(
        ["git", *args], cwd=cwd, text=True, capture_output=True
    )
    if check and result.returncode != 0:
        raise RuntimeError(
            f"git {' '.join(args)} failed ({result.returncode}): "
            f"{(result.stderr or result.stdout).strip()}"
        )
    return result


def make_certificates(directory):
    """A throwaway CA and a server certificate for 127.0.0.1."""
    ca_key = os.path.join(directory, "ca.key")
    ca_cert = os.path.join(directory, "ca.pem")
    key = os.path.join(directory, "server.key")
    cert = os.path.join(directory, "server.pem")
    ext = os.path.join(directory, "server.ext")
    git("version")  # fail early with a clear message if git is missing
    subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2",
         "-subj", "/CN=anvil-test-ca", "-keyout", ca_key, "-out", ca_cert],
        check=True, capture_output=True,
    )
    subprocess.run(
        ["openssl", "req", "-newkey", "rsa:2048", "-nodes",
         "-subj", "/CN=127.0.0.1", "-keyout", key, "-out",
         os.path.join(directory, "server.csr")],
        check=True, capture_output=True,
    )
    with open(ext, "w", encoding="utf-8") as handle:
        handle.write("subjectAltName=IP:127.0.0.1\nbasicConstraints=CA:FALSE\n")
    subprocess.run(
        ["openssl", "x509", "-req", "-in", os.path.join(directory, "server.csr"),
         "-CA", ca_cert, "-CAkey", ca_key, "-CAcreateserial", "-days", "2",
         "-extfile", ext, "-out", cert],
        check=True, capture_output=True,
    )
    return ca_cert, cert, key


def make_backend(project_root, user, token, seen, backend_debug=None):
    """An HTTPS handler that enforces Basic auth, then execs git http-backend."""

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *args):  # keep the test output readable
            return

        def _authorized(self):
            header = self.headers.get("Authorization", "")
            if not header.startswith("Basic "):
                return False
            try:
                decoded = base64.b64decode(header[6:], validate=True).decode()
            except Exception:
                return False
            return decoded == f"{user}:{token}"

        def _body(self):
            if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
                chunks = []
                while True:
                    line = self.rfile.readline().strip().split(b";")[0]
                    size = int(line, 16)
                    if size == 0:
                        self.rfile.readline()
                        break
                    chunks.append(self.rfile.read(size))
                    self.rfile.read(2)
                return b"".join(chunks)
            length = int(self.headers.get("Content-Length") or 0)
            return self.rfile.read(length) if length else b""

        def _serve(self):
            body = self._body()
            split = urllib.parse.urlsplit(self.path)
            if not self._authorized():
                seen.append((split.path, False))
                if backend_debug is not None:
                    backend_debug.append(
                        (self.command, split.path,
                         self.headers.get("Authorization", "")[:24])
                    )
                payload = b"authentication required\n"
                self.send_response(401)
                self.send_header("WWW-Authenticate", 'Basic realm="anvil-test"')
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
                return
            seen.append((split.path, True))
            env = {
                "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
                "GIT_PROJECT_ROOT": project_root,
                "GIT_HTTP_EXPORT_ALL": "1",
                "REQUEST_METHOD": self.command,
                "PATH_INFO": split.path,
                "QUERY_STRING": split.query,
                "REMOTE_USER": user,
                "REMOTE_ADDR": self.client_address[0],
                "CONTENT_TYPE": self.headers.get("Content-Type", ""),
                "CONTENT_LENGTH": str(len(body)),
                "HTTP_CONTENT_ENCODING": self.headers.get("Content-Encoding", ""),
            }
            backend = subprocess.run(
                ["git", "http-backend"], env=env, input=body, capture_output=True
            )
            head, _, payload = backend.stdout.partition(b"\r\n\r\n")
            if not _:
                head, _, payload = backend.stdout.partition(b"\n\n")
            status = 200
            headers = []
            for line in head.decode("latin-1").splitlines():
                if not line or ":" not in line:
                    continue
                name, value = line.split(":", 1)
                if name.lower() == "status":
                    status = int(value.strip().split()[0])
                else:
                    headers.append((name.strip(), value.strip()))
            self.send_response(status)
            for name, value in headers:
                self.send_header(name, value)
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

        def do_GET(self):
            self._serve()

        def do_POST(self):
            self._serve()

    return Handler


def main():
    if not CORE or not os.path.isfile(CORE):
        print(f"error: ANVIL_GIT_CORE is not a file: {CORE!r}", file=sys.stderr)
        return 2
    if not HELPER or not os.path.isfile(HELPER):
        print(f"error: ANVIL_GIT_HELPER is not a file: {HELPER!r}", file=sys.stderr)
        return 2
    if not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
        print("error: no session bus; IMP-014's keyring path needs one", file=sys.stderr)
        return 2

    work = tempfile.mkdtemp(prefix="anvil-gitnet-")
    remote = os.path.join(work, "remote")
    client = os.path.join(work, "client")
    certs = os.path.join(work, "certs")
    os.makedirs(remote)
    os.makedirs(certs)
    try:
        user = "anvil-imp014"
        token = base64.urlsafe_b64encode(os.urandom(24)).decode().rstrip("=")
        wrong = base64.urlsafe_b64encode(os.urandom(18)).decode().rstrip("=")

        # ---- remote ------------------------------------------------------
        bare = os.path.join(remote, "repo.git")
        git("init", "--bare", "-q", bare)
        git("--git-dir", bare, "config", "http.receivepack", "true")

        ca_cert, server_cert, server_key = make_certificates(certs)
        seen = []
        debug = []
        handler = make_backend(remote, user, token, seen, debug)
        server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(server_cert, server_key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        port = server.server_address[1]
        host = f"127.0.0.1:{port}"
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        ok(f"https remote on {host} requiring Basic auth")

        # ---- client ------------------------------------------------------
        git("init", "-q", "-b", "main", client)
        git("-C", client, "config", "user.name", "Anvil Test")
        git("-C", client, "config", "user.email", "anvil@example.invalid")
        git("-C", client, "config", "http.sslCAInfo", ca_cert)
        git("-C", client, "remote", "add", "origin", f"https://{host}/repo.git")
        with open(os.path.join(client, "readme.md"), "w", encoding="utf-8") as handle:
            handle.write("anvil imp-014\n")
        git("-C", client, "add", "readme.md")

        core = Core(CORE, work)
        try:
            opened = result_of(core.call("workspace/open", {"path": client}))
            ok(f"workspace/open: {opened.get('name', '?')}")

            status = result_of(core.call("git/credentialStatus"))
            if not status.get("libsecretAvailable"):
                fail(f"libsecret is not reachable on this host: {status}")
            else:
                ok(f"git/credentialStatus: {status}")

            core.call("settings/set", {"key": "git.credentialMode", "value": "libsecret"})
            mode = result_of(core.call("git/credentialStatus")).get("mode")
            if mode != "libsecret":
                fail(f"git.credentialMode did not stick: {mode}")
            else:
                ok("git.credentialMode = libsecret")

            stored = result_of(
                core.call(
                    "git/credentialStore",
                    {"protocol": "https", "host": host, "username": user, "token": token},
                )
            )
            if not stored.get("stored"):
                fail(f"git/credentialStore did not store: {stored}")
            else:
                ok("git/credentialStore: token written to the keyring")

            # ---- push ----------------------------------------------------
            git("-C", client, "commit", "-q", "-m", "first")
            # Diagnostic: the helper must find the token under the same private
            # environment the core gives Git (a fresh HOME, no user gitconfig).
            probe_env = {
                "PATH": "/usr/local/bin:/usr/bin:/bin",
                "HOME": os.path.join(work, "home"),
                "DBUS_SESSION_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"],
            }
            probe = subprocess.run(
                [HELPER, "get"],
                input=f"protocol=https\nhost={host}\n\n",
                text=True,
                capture_output=True,
                env=probe_env,
            )
            if probe.returncode != 0 or token not in probe.stdout:
                fail(
                    "the helper cannot read the token under the environment the "
                    f"core gives Git (rc={probe.returncode}); the session bus is "
                    "probably not passed through"
                )
            else:
                ok("the helper reads the token under the core's network environment")
            try:
                result = result_of(core.call("git/push", {"remote": "origin", "refspec": "main"}))
            except ApiError as push_error:
                print(f"  [note] unauthenticated requests: {debug}", file=sys.stderr)
                print(f"  [note] all requests: {seen}", file=sys.stderr)
                raise push_error
            ok(f"git/push: {str(result.get('output', ''))[:120]}")
            head = git("--git-dir", bare, "rev-parse", "refs/heads/main").stdout.strip()
            local = git("-C", client, "rev-parse", "HEAD").stdout.strip()
            if head != local:
                fail(f"the bare repository does not have the pushed commit ({head} != {local})")
            else:
                ok("the remote received the pushed commit")

            any_auth = any(path.endswith("/git-receive-pack") and authorised for path, authorised in seen)
            if not any_auth:
                fail(f"no authenticated receive-pack request was seen: {seen}")
            else:
                ok("authenticated requests reached git http-backend")

            # ---- fetch ---------------------------------------------------
            result_of(core.call("git/fetch", {"remote": "origin"}))
            ok("git/fetch with the stored credential")

            # ---- wrong token, then re-store and retry --------------------
            result_of(
                core.call(
                    "git/credentialStore",
                    {"protocol": "https", "host": host, "username": user, "token": wrong},
                )
            )
            response = core.call("git/fetch", {"remote": "origin"})
            if "error" not in response:
                fail(
                    "git/fetch with a wrong token succeeded; the remote is not "
                    f"enforcing auth: {json.dumps(response)[:300]}"
                )
            else:
                error = ApiError(response["error"])
                ok(f"a wrong token is a clean error ({error.code}): {str(error)[:90]}")
            result_of(
                core.call(
                    "git/credentialStore",
                    {"protocol": "https", "host": host, "username": user, "token": token},
                )
            )
            result_of(core.call("git/fetch", {"remote": "origin"}))
            ok("re-storing the right token makes the next attempt succeed")

            # ---- leak scan ------------------------------------------------
            targets = [
                os.path.join(work, "config"),
                os.path.join(work, "cache"),
                os.path.join(work, "home"),
                os.path.join(client, ".git"),
                os.path.join(bare),
                core.stderr_path,
            ]
            scanned = 0
            hits = []
            for target in targets:
                if os.path.isfile(target):
                    paths = [target]
                else:
                    paths = [
                        os.path.join(directory, name)
                        for directory, _, names in os.walk(target)
                        for name in names
                    ]
                for path in paths:
                    scanned += 1
                    try:
                        with open(path, "rb") as handle:
                            data = handle.read()
                    except OSError:
                        continue
                    if token.encode() in data or wrong.encode() in data:
                        hits.append(path)
            if scanned < 10:
                fail(f"the leak scan only saw {scanned} files; it proves nothing")
            elif hits:
                fail(f"the token appears in {hits}")
            else:
                ok(f"no token in {scanned} files (config, cache, home, client .git, remote)")

            # ---- erase -----------------------------------------------------
            erased = result_of(
                core.call("git/credentialErase", {"protocol": "https", "host": host})
            )
            if not erased.get("erased"):
                fail(f"git/credentialErase did not report success: {erased}")
            else:
                check = subprocess.run(
                    [HELPER, "get"],
                    input=f"protocol=https\nhost={host}\n\n",
                    text=True,
                    capture_output=True,
                    env={"PATH": "/usr/bin:/bin", "HOME": os.environ.get("HOME", "/tmp"),
                         "DBUS_SESSION_BUS_ADDRESS": os.environ["DBUS_SESSION_BUS_ADDRESS"]},
                )
                if check.returncode == 0 and check.stdout.strip():
                    fail("the credential is still retrievable after git/credentialErase")
                else:
                    ok("the credential is gone from the keyring")
        finally:
            core.close()
            server.shutdown()
            server.server_close()
    except TimeoutError as error:
        fail(str(error))
    except (RuntimeError, ApiError) as error:
        fail(str(error))
    finally:
        if KEEP:
            print(f"kept {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)

    if failures:
        print(f"IMP-014 network Git: FAIL ({len(failures)} check(s))", file=sys.stderr)
        return 1
    print("IMP-014 network Git: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
