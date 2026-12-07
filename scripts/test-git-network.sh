#!/usr/bin/env bash
# End-to-end check for IMP-014: credentials and network Git.
#
# Git runs against a real HTTPS remote that refuses unauthenticated requests.
# The token is stored in the system keyring through the product's own
# `git/credentialStore`, Git authenticates through `anvil-git-credential`, and
# the script asserts that the token never appears in Anvil's JSON, settings,
# logs or audit log.
#
# Requirements: a session D-Bus with a Secret Service (gnome-keyring on a normal
# desktop), git, python3, openssl. The script exits 2 with a clear message when
# the keyring is absent, because the gate cannot be faked.
#
# Usage: scripts/test-git-network.sh
#
# Environment:
#   ANVIL_GIT_CORE     dev-mode anvil-core (default: build/dev/core/anvil-core)
#   ANVIL_GIT_HELPER   credential helper (default: build/dev/core/anvil-git-credential)
#   ANVIL_GIT_KEEP=1   keep the temporary work tree for inspection
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

CORE="${ANVIL_GIT_CORE:-$ROOT/build/dev/core/anvil-core}"
HELPER="${ANVIL_GIT_HELPER:-$ROOT/build/dev/core/anvil-git-credential}"

fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "== network Git and credentials (IMP-014) =="
echo "  core:   $CORE"
echo "  helper: $HELPER"

[ -x "$CORE" ] || fail "no dev-mode anvil-core at $CORE; run scripts/test.sh first"
[ -x "$HELPER" ] || fail "no credential helper at $HELPER; run scripts/test.sh first"
command -v git >/dev/null 2>&1 || fail "git is not installed"
command -v python3 >/dev/null 2>&1 || fail "python3 is not installed"
command -v openssl >/dev/null 2>&1 || fail "openssl is not installed"
if [ -z "${DBUS_SESSION_BUS_ADDRESS:-}" ]; then
    echo "error: no session bus in this environment." >&2
    echo "IMP-014 stores credentials in the Secret Service, so this gate needs" >&2
    echo "a running keyring (a desktop session, or dbus-run-session + gnome-keyring)." >&2
    exit 2
fi

export ANVIL_GIT_ROOT="$ROOT"
export ANVIL_GIT_CORE="$CORE"
export ANVIL_GIT_HELPER="$HELPER"
python3 "$ROOT/scripts/git-network-e2e.py"
