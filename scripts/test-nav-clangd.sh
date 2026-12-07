#!/usr/bin/env bash
# End-to-end check for code navigation (IMP-012) against a real clangd.
#
# Outline, Go to Symbol, references and rename all rely on clangd's answers.
# The core unit tests cover the workspace-edit renderer and the symbol index;
# this script proves that clangd's own output survives the normalisation the
# product performs, and that a rename actually reaches the files on disk.
#
# Usage: scripts/test-nav-clangd.sh
#
# Environment:
#   ANVIL_NAV_CLANGD   clangd executable (default: clangd on PATH)
#   ANVIL_NAV_CORE     dev-mode anvil-core (default: build/dev/core/anvil-core)
#   ANVIL_NAV_TIMEOUT  seconds per request (default 60)
#
# The sandboxed path is tried first. Where user namespaces are unavailable
# (containers, some CI images) the documented dev-build-only override is used
# and reported; the release package still fails closed.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

CORE="${ANVIL_NAV_CORE:-$ROOT/build/dev/core/anvil-core}"
CLANGD="${ANVIL_NAV_CLANGD:-clangd}"
if [ "$CLANGD" = clangd ] && ! command -v clangd >/dev/null 2>&1 &&
   command -v clangd-18 >/dev/null 2>&1; then
    CLANGD=clangd-18
fi

fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "== code navigation with real clangd =="
echo "  core:   $CORE"

if ! command -v "$CLANGD" >/dev/null 2>&1 && [ ! -x "$CLANGD" ]; then
    echo "error: '$CLANGD' is not installed; install clangd (apt install clangd-18)." >&2
    echo "Navigation is a shipped feature, so a missing clangd is a failure." >&2
    exit 1
fi
"$CLANGD" --version | head -n 1 | sed 's/^/  clangd: /'

if [ ! -x "$CORE" ]; then
    echo "  building the debug core (scripts/test.sh configures it)"
    ANVIL_TEST_BUILD_DIR="${ANVIL_TEST_BUILD_DIR:-$ROOT/build/tests}" "$ROOT/scripts/test.sh" >/dev/null
fi
[ -x "$CORE" ] || fail "no dev-mode anvil-core at $CORE"

FIXTURE="$ROOT/tests/fixtures/sample_cpp"
[ -d "$FIXTURE/src" ] || fail "fixture project is missing at $FIXTURE"

WORK="$(mktemp -d /tmp/anvil-nav-XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

# The mode comes from the core's own self-test, not from a guess.
if SELFTEST="$("$CORE" --self-test 2>/dev/null)"; then
    if printf '%s' "$SELFTEST" | grep -q '"sandboxAvailable": true'; then
        echo "  sandbox: available (clangd will run inside bubblewrap)"
    else
        SANDBOX_REASON="$(printf '%s' "$SELFTEST" |
            sed -n 's/.*"sandboxReason": "\([^"]*\)".*/\1/p' | head -n 1)"
        echo "  sandbox: unavailable here ($SANDBOX_REASON)"
        echo "           using the dev-mode override; the shipped package still fails closed"
        export ANVIL_NAV_ALLOW_UNSANDBOXED=1
    fi
fi

export ANVIL_NAV_CORE="$CORE"
export ANVIL_NAV_FIXTURE="$FIXTURE"
export ANVIL_NAV_CLANGD="$CLANGD"
python3 "$ROOT/scripts/nav-e2e.py"
