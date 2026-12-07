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
# Usage: scripts/test-git-network.sh [--isolated]
#
#   --isolated   run inside a private session bus with a freshly unlocked
#                gnome-keyring. Use it when the desktop keyring is locked
#                ("Cannot create an item in a locked collection"), which is
#                normal in a long-lived session after the keyring times out.
#
# Environment:
#   ANVIL_GIT_CORE     dev-mode anvil-core (default: build/dev/core/anvil-core)
#   ANVIL_GIT_HELPER   credential helper (default: build/dev/core/anvil-git-credential)
#   ANVIL_GIT_KEEP=1   keep the temporary work tree for inspection
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

ISOLATED=0
for argument in "$@"; do
    case "$argument" in
        --isolated) ISOLATED=1 ;;
        --no-isolated) ISOLATED=0 ;;
        *) echo "error: unknown argument $argument" >&2; exit 2 ;;
    esac
done

if [ "$ISOLATED" = 1 ] && [ "${ANVIL_GIT_ISOLATED:-0}" != 1 ]; then
    command -v dbus-run-session >/dev/null 2>&1 || {
        echo "error: --isolated needs dbus-run-session (apt install dbus-x11)" >&2
        exit 2
    }
    command -v gnome-keyring-daemon >/dev/null 2>&1 || {
        echo "error: --isolated needs gnome-keyring (apt install gnome-keyring)" >&2
        exit 2
    }
    exec dbus-run-session -- bash -euo pipefail -c '
        eval "$(printf "\n" | gnome-keyring-daemon --unlock --components=secrets)"
        ANVIL_GIT_ISOLATED=1 "$0" --no-isolated
    ' "$0"
fi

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
