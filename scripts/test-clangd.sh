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

FIXTURE="$ROOT/tests/fixtures/sample_cpp"
# The compile database stores absolute paths. A database generated on the host
# is useless inside a release userland, where the same tree lives at another
# path, and clangd then cannot resolve a single project include. Regenerate it
# whenever the recorded directory does not exist here.
needs_prepare=0
if [ ! -f "$FIXTURE/build/compile_commands.json" ]; then
    needs_prepare=1
else
    recorded_dir="$(python3 -c '
import json, sys
try:
    entries = json.load(open(sys.argv[1]))
    print(entries[0].get("directory", "") if entries else "")
except Exception:
    print("")
' "$FIXTURE/build/compile_commands.json")"
    if [ -z "$recorded_dir" ] || [ ! -d "$recorded_dir" ]; then
        echo "  compile database points at $recorded_dir, which does not exist here"
        needs_prepare=1
    fi
fi
if [ "$needs_prepare" = 1 ]; then
    echo "  preparing the C++ fixture (CMake configure only)"
    "$ROOT/scripts/prepare-fixtures.sh" >/dev/null
fi
[ -f "$FIXTURE/build/compile_commands.json" ] ||
    fail "fixture has no compile_commands.json; clangd cannot resolve includes"

WORK="$(mktemp -d /tmp/anvil-lsp-XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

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
