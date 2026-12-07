#!/usr/bin/env bash
# IMP-011 criterion 5: Git status must reflect an external file change within
# one second. The measurement itself lives in scripts/git-refresh-e2e.py.
#
# Usage: scripts/test-git-refresh.sh
#
# Environment:
#   ANVIL_REFRESH_CORE      dev-mode anvil-core (default: build/dev/core/anvil-core)
#   ANVIL_REFRESH_TRIALS    how many change/revert cycles (default 5)
#   ANVIL_REFRESH_BUDGET_MS budget for the user-visible refresh (default 1000)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CORE="${ANVIL_REFRESH_CORE:-$ROOT/build/dev/core/anvil-core}"

fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "== Git status refresh latency (IMP-011) =="
echo "  core: $CORE"

[ -x "$CORE" ] || fail "no dev-mode anvil-core at $CORE; run scripts/test.sh first"
command -v git >/dev/null 2>&1 || fail "git is not installed"

export ANVIL_REFRESH_CORE="$CORE"
python3 "$ROOT/scripts/git-refresh-e2e.py"
