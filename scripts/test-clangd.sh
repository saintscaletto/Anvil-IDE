#!/usr/bin/env bash
# End-to-end test of C/C++ intelligence with a real clangd.
#
# This is the product's headline feature, and until 0.0.3 it was the only major
# path verified only against a fake language server. This script starts a real
# clangd through anvil-core's JSON-RPC contract and asserts that hover and
# completion answer.
#
# Usage: scripts/test-clangd.sh
#
# Environment:
#   ANVIL_LSP_CLANGD   clangd executable (default: clangd on PATH)
#   ANVIL_LSP_CORE     dev-mode anvil-core (default: build/tests/core/anvil-core)
#   ANVIL_LSP_TIMEOUT  seconds per request (default 60)
#
# The sandbox is tried first. Where unprivileged user namespaces are available
# (a normal desktop host) clangd runs inside bubblewrap. Where they are not
# (containers, some CI images) the script falls back to the documented,
# dev-build-only override and says so in the output; the release package still
# fails closed, and this flag does not exist there.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

CORE="${ANVIL_LSP_CORE:-$ROOT/build/tests/core/anvil-core}"
CLANGD="${ANVIL_LSP_CLANGD:-clangd}"
# Ubuntu ships the binary as clangd-18 and only creates `clangd` through the
# alternatives system. Prefer the versioned name rather than failing a local
# run on a machine where the alternatives link was never made.
if [ "$CLANGD" = clangd ] && ! command -v clangd >/dev/null 2>&1 &&
   command -v clangd-18 >/dev/null 2>&1; then
    CLANGD=clangd-18
fi

fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "== C/C++ intelligence with real clangd =="

if ! command -v "$CLANGD" >/dev/null 2>&1 && [ ! -x "$CLANGD" ]; then
    echo "error: '$CLANGD' is not installed; install clangd (apt install clangd-18)." >&2
    echo "The LSP gate is part of the definition of done, so this is a failure." >&2
    exit 1
fi
"$CLANGD" --version | head -n 1 | sed 's/^/  clangd: /'

if [ ! -x "$CORE" ]; then
    echo "  building the debug core (scripts/test.sh configures it)"
    ANVIL_TEST_BUILD_DIR="${ANVIL_TEST_BUILD_DIR:-$ROOT/build/tests}" "$ROOT/scripts/test.sh" >/dev/null
fi
[ -x "$CORE" ] || fail "no dev-mode anvil-core at $CORE"

# The fixture is copied into the temporary work directory and given a compile
# database that points at the copy. Two reasons:
#   * a database generated on one machine records that machine's absolute path,
#     so inside a release userland the same tree lives elsewhere and clangd
#     cannot resolve a single project include;
#   * the matrix mounts this repository read-only, so regenerating in place
#     fails there ("Read-only file system") and took the whole matrix down.
# A copy keeps the gate hermetic on every target and never mutates the tree.
SRC_FIXTURE="$ROOT/tests/fixtures/sample_cpp"
[ -d "$SRC_FIXTURE/src" ] || fail "fixture project is missing at $SRC_FIXTURE"

WORK="$(mktemp -d /tmp/anvil-lsp-XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

FIXTURE="$WORK/sample_cpp"
mkdir -p "$FIXTURE"
cp -a "$SRC_FIXTURE/src" "$SRC_FIXTURE/include" "$SRC_FIXTURE/CMakeLists.txt" "$FIXTURE/"
mkdir -p "$FIXTURE/build"
# A file whose only dependency is the C++ standard library. Hovering
# std::vector inside it is a positive check that libstdc++ was found: when
# clangd has no system include paths the hover is empty and the parser reports
# "'string' file not found" (BUG-018). Plain "no diagnostics" is not enough,
# because clangd 10 publishes none for a clean file.
cat > "$FIXTURE/src/stdprobe.cpp" <<'PROBE'
#include <string>
#include <vector>

std::string media_probe() {
    std::vector<std::string> items;
    return items.empty() ? std::string() : items.front();
}
PROBE
python3 - "$FIXTURE" <<'PY'
import json, os, sys
project = sys.argv[1]
build = os.path.join(project, "build")
entries = []
for name in ("src/main.cpp", "src/engine.cpp", "src/stdprobe.cpp"):
    source = os.path.join(project, name)
    entries.append({
        "directory": build,
        "command": "c++ -I%s -std=c++20 -c %s" % (os.path.join(project, "include"), source),
        "file": source,
    })
with open(os.path.join(build, "compile_commands.json"), "w", encoding="utf-8") as handle:
    json.dump(entries, handle, indent=2)
PY
echo "  fixture: copy at $FIXTURE with a local compile database"

# Decide the mode from the core's own self-test rather than guessing.
SANDBOX_REASON=""
if SELFTEST="$("$CORE" --self-test 2>/dev/null)"; then
    if printf '%s' "$SELFTEST" | grep -q '"sandboxAvailable": true'; then
        echo "  sandbox: available (clangd will run inside bubblewrap)"
    else
        SANDBOX_REASON="$(printf '%s' "$SELFTEST" |
            sed -n 's/.*"sandboxReason": "\([^"]*\)".*/\1/p' | head -n 1)"
        echo "  sandbox: unavailable here ($SANDBOX_REASON)"
        echo "           using the dev-mode override; the shipped package still fails closed"
        export ANVIL_LSP_ALLOW_UNSANDBOXED=1
    fi
fi

export ANVIL_LSP_CORE="$CORE"
export ANVIL_LSP_FIXTURE="$FIXTURE"
export ANVIL_LSP_WORK="$WORK"
python3 "$ROOT/scripts/lsp-e2e.py"
