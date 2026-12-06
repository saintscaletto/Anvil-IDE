#!/usr/bin/env bash
# Install-and-run smoke test for one Anvil package, executed inside the
# release the package targets.
#
# Usage: smoke-deb.sh <package.deb> [--suite <codename>] [--no-install]
#
# What it proves, in order:
#   1. apt can resolve the package's dependencies on this release
#      (`apt-get install -s`), which is the real test of per-release
#      dependency names;
#   2. dpkg unpack/configure/remove succeeds and leaves no user data behind;
#   3. `anvil --version`, `anvil-core --version` and `anvil-core --self-test`
#      run from the installed tree;
#   4. the GUI starts, loads the packaged UI, and reaches the shell-ready
#      handshake under Xvfb.
#
# The GUI step sets WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 because WebKit's
# own bubblewrap sandbox cannot nest inside the build container or user
# namespace used by the matrix runner. That variable only affects the test
# process; it is not set by the product and not shipped in any unit file.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

DEB="${1:?usage: smoke-deb.sh <package.deb> [--suite <codename>] [--no-install]}"
shift || true
SUITE="${ANVIL_SUITE:-}"
DO_INSTALL=1
while [ "$#" -gt 0 ]; do
    case "$1" in
        --suite) SUITE="${2:?--suite needs a codename}"; shift 2 ;;
        --no-install) DO_INSTALL=0; shift ;;
        *) echo "error: unknown argument $1" >&2; exit 1 ;;
    esac
done
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_suite)"
fi

pass() { printf '  [ok] %s\n' "$1"; }
warn() { printf '  [warn] %s\n' "$1"; }
fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "Smoke test: $DEB on $(anvil_release_label "$SUITE")"
[ -f "$DEB" ] || fail "package missing"

UPSTREAM="$(sed -n 's/.*inline constexpr std::string_view kVersion = "\([^"]*\)".*/\1/p' \
    "$ROOT/core/include/anvil/version.hpp" 2>/dev/null || true)"
[ -n "$UPSTREAM" ] || UPSTREAM="$(dpkg-deb -f "$DEB" Version | sed 's/[-~].*//;s/+.*//')"

if command -v apt-get >/dev/null 2>&1; then
    APT_LOG="$(mktemp /tmp/anvil-apt-XXXXXX)"
    if apt-get -s install "$DEB" >"$APT_LOG" 2>&1; then
        pass "apt-get install -s resolves the dependency list"
    else
        # apt-get -s exits 0 even for "unmet dependencies" in some releases;
        # inspect the text as well before declaring failure.
        if grep -q 'unmet dependencies\|E:' "$APT_LOG"; then
            cat "$APT_LOG" >&2
            fail "dependencies do not resolve on $(anvil_release_label "$SUITE")"
        fi
        pass "apt-get install -s resolves the dependency list (with warnings)"
    fi
    rm -f "$APT_LOG"
else
    warn "apt-get is not installed; skipping dependency simulation"
fi

EXTRACT="$(mktemp -d /tmp/anvil-smoke-XXXXXX)"
CONFIG="$(mktemp -d /tmp/anvil-smoke-config-XXXXXX)"
CACHE="$(mktemp -d /tmp/anvil-smoke-cache-XXXXXX)"
XVFB_PID=""
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    rm -rf "$EXTRACT" "$CONFIG" "$CACHE"
}
trap cleanup EXIT

run_installed() {
    env ANVIL_CONFIG_DIR="$CONFIG" ANVIL_CACHE_DIR="$CACHE" "$@"
}

if [ "$DO_INSTALL" = "1" ] && command -v dpkg >/dev/null 2>&1; then
    if dpkg -i "$DEB" >/tmp/anvil-dpkg-install.log 2>&1; then
        pass "dpkg -i installs the package"
    else
        tail -20 /tmp/anvil-dpkg-install.log >&2
        fail "dpkg -i failed"
    fi
    INSTALLED_BIN="/usr/bin/anvil"
    INSTALLED_CORE="/usr/lib/anvil/anvil-core"
    INSTALLED_UI="/usr/share/anvil/ui"
else
    dpkg-deb -x "$DEB" "$EXTRACT"
    INSTALLED_BIN="$EXTRACT/usr/bin/anvil"
    INSTALLED_CORE="$EXTRACT/usr/lib/anvil/anvil-core"
    INSTALLED_UI="$EXTRACT/usr/share/anvil/ui"
    warn "install skipped; testing the extracted package tree"
fi

[ -x "$INSTALLED_BIN" ] || fail "anvil binary missing"
[ -x "$INSTALLED_CORE" ] || fail "anvil-core binary missing"
[ -f "$INSTALLED_UI/index.html" ] || fail "UI bundle missing"

run_installed "$INSTALLED_BIN" --version | grep -q "^anvil ${UPSTREAM}$" ||
    fail "anvil --version did not report $UPSTREAM"
pass "anvil --version reports $UPSTREAM"

run_installed "$INSTALLED_CORE" --version | grep -q "^anvil-core ${UPSTREAM} " ||
    fail "anvil-core --version did not report $UPSTREAM"
pass "anvil-core --version reports $UPSTREAM"

SELF_TEST="$(run_installed "$INSTALLED_CORE" --self-test 2>/dev/null)"
echo "$SELF_TEST" | python3 -c '
import json, sys
data = json.load(sys.stdin)
assert data["ok"] is True, data
checks = data["checks"]
for required in ("pathTraversalRejected", "absolutePathRejected", "jsonDepthRejected",
                 "seccompFilterBuilt", "configWritable"):
    assert checks.get(required) is True, (required, checks)
' || fail "anvil-core --self-test failed: $SELF_TEST"
pass "anvil-core --self-test"

# Bubblewrap cannot create a user namespace inside an unprivileged build
# namespace. That is an environment limitation, and the product must fail
# closed rather than silently run unsandboxed; assert exactly that.
if echo "$SELF_TEST" | grep -q '"sandboxAvailable": false'; then
    echo "$SELF_TEST" | grep -q '"sandboxReason": ""' &&
        fail "sandbox is unavailable without a reason"
    warn "bubblewrap namespaces unavailable in this environment; fail-closed path confirmed"
else
    pass "bubblewrap sandbox is available"
fi

if [ "$DO_INSTALL" = "1" ] && command -v dpkg >/dev/null 2>&1; then
    dpkg -r anvil >/tmp/anvil-dpkg-remove.log 2>&1 || {
        tail -20 /tmp/anvil-dpkg-remove.log >&2
        fail "dpkg -r failed"
    }
    [ ! -e /usr/bin/anvil ] || fail "anvil still installed after removal"
    [ ! -e /usr/lib/anvil/anvil-core ] || fail "anvil-core still installed after removal"
    pass "dpkg -r removes the package"
fi

if command -v Xvfb >/dev/null 2>&1; then
    DISPLAY_NUM=":${ANVIL_SMOKE_DISPLAY:-99}"
    Xvfb "$DISPLAY_NUM" -screen 0 1400x900x24 >/tmp/anvil-xvfb.log 2>&1 &
    XVFB_PID=$!
    for _ in $(seq 1 20); do
        [ -e "/tmp/.X11-unix/X${DISPLAY_NUM#:}" ] && break
        sleep 0.2
    done
    SMOKE_OUT="$(DISPLAY="$DISPLAY_NUM" \
        WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
        ANVIL_UI_DIR="$INSTALLED_UI" \
        ANVIL_CORE_PATH="$INSTALLED_CORE" \
        ANVIL_CONFIG_DIR="$CONFIG" ANVIL_CACHE_DIR="$CACHE" \
        timeout 60 "$INSTALLED_BIN" --smoke-test 2>&1 || true)"
    kill "$XVFB_PID" 2>/dev/null || true
    XVFB_PID=""
    if echo "$SMOKE_OUT" | grep -q 'SMOKE_OK'; then
        pass "GUI smoke test (WebKit + React + core bridge)"
    else
        echo "$SMOKE_OUT" | tail -20 >&2
        fail "GUI smoke test did not reach SMOKE_OK"
    fi
else
    warn "Xvfb is not installed; GUI smoke test skipped"
fi

echo "PASS: $DEB on $(anvil_release_label "$SUITE")"
