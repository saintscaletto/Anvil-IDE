#!/usr/bin/env bash
# Probe the JavaScript engine of a target release against what the UI needs.
#
# Usage: check-webview-floor.sh --suite <codename> [--rootfs <dir>] [--build <dir>]
#
# The UI bundle is compiled to ES2017, but Monaco also contains regular
# expressions with Unicode property escapes, named capture groups and the
# dotAll flag. Those are syntax, not library functions, so they cannot be
# polyfilled: the engine rejects the whole script and the window stays blank.
# Instead of asserting a minimum WebKitGTK version from documentation, this
# script boots the built shell in the target userland, loads a probe page, and
# reads the answer from the engine itself.
#
# Exit codes: 0 = engine meets the floor, 1 = it does not, 2 = could not run.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"
# shellcheck source=scripts/lib/rootfs.sh
. "$ROOT/scripts/lib/rootfs.sh"

SUITE=""
ROOTFS=""
BUILD=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --suite) SUITE="${2:?--suite needs a value}"; shift 2 ;;
        --rootfs) ROOTFS="${2:?--rootfs needs a value}"; shift 2 ;;
        --build) BUILD="${2:?--build needs a value}"; shift 2 ;;
        *) echo "error: unknown argument $1" >&2; exit 2 ;;
    esac
done

[ -n "$SUITE" ] || { echo "error: --suite is required" >&2; exit 2; }
SUITE="$(anvil_codename_of "$SUITE")" || { echo "error: unsupported suite" >&2; exit 2; }
[ -n "$ROOTFS" ] || ROOTFS="$ROOT/build/matrix/$SUITE/rootfs"
[ -n "$BUILD" ] || BUILD="$ROOT/build/repack/focal"

PROBE="$ROOT/tests/e2e/webview-floor"
SHELL_BIN="$BUILD/shell/anvil"
CORE_BIN="$BUILD/core/anvil-core"

[ -d "$ROOTFS" ] || { echo "error: no userland at $ROOTFS" >&2; exit 2; }
[ -x "$SHELL_BIN" ] || { echo "error: no shell binary at $SHELL_BIN" >&2; exit 2; }
[ -x "$CORE_BIN" ] || { echo "error: no core binary at $CORE_BIN" >&2; exit 2; }
command -v bwrap >/dev/null 2>&1 || { echo "error: bubblewrap is required" >&2; exit 2; }

WORK="$(mktemp -d /tmp/anvil-floor-XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

cat > "$WORK/run.sh" <<'RUN'
set -e
export HOME=/root XDG_RUNTIME_DIR=/run/user/0
mkdir -p /run/user/0 /dev/shm /root/.cache
chmod 700 /run/user/0
Xvfb :95 -screen 0 1024x768x24 >/tmp/floor-xvfb.log 2>&1 &
XPID=$!
sleep 2
export DISPLAY=:95 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
export ANVIL_UI_DIR=/probe ANVIL_CORE_PATH=/opt/anvil/core/anvil-core
export ANVIL_CONFIG_DIR=/tmp/cfg ANVIL_CACHE_DIR=/tmp/cache
timeout 60 /opt/anvil/shell/anvil --smoke-test 2>&1 || true
kill $XPID 2>/dev/null || true
RUN

OUTPUT="$(bwrap --bind "$ROOTFS" / --dev /dev --proc /proc --tmpfs /tmp --tmpfs /dev/shm \
    --bind "$BUILD" /opt/anvil --ro-bind "$PROBE" /probe --bind "$WORK/run.sh" /run.sh \
    $(anvil_bwrap_namespaces) --uid 0 --gid 0 --clearenv \
    --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin \
    /bin/bash /run.sh 2>&1 || true)"

LINE="$(printf '%s\n' "$OUTPUT" | sed -n 's/.*anvil-ui: WEBVIEW-FLOOR //p' | head -n 1)"
if [ -z "$LINE" ]; then
    printf '%s\n' "$OUTPUT" | tail -20 >&2
    echo "error: the probe page did not report; the shell could not run the UI" >&2
    exit 2
fi

echo "WebView floor on $(anvil_release_label "$SUITE"):"
FAILED=0
TOTAL=0
while IFS='|' read -r status name detail; do
    [ -n "$status" ] || continue
    TOTAL=$((TOTAL + 1))
    if [ "$status" = "PASS" ]; then
        printf '  [have] %s\n' "$name"
    else
        FAILED=$((FAILED + 1))
        printf '  [absent] %s (rewritten or shimmed at build time)\n' "$name"
    fi
done < <(printf '%s\n' "$OUTPUT" | sed -n 's/.*anvil-ui: WEBVIEW-FLOOR //p')

if [ "$TOTAL" -eq 0 ]; then
    echo "error: no probe results were reported" >&2
    exit 2
fi
if [ "$FAILED" -gt 0 ]; then
    echo
    echo "$FAILED of $TOTAL raw engine checks failed on $(anvil_release_label "$SUITE")."
    echo "This is a diagnostic: the shipped bundle rewrites or polyfills these at"
    echo "build time, and scripts/check-ui-runs.sh is the release gate." >&2
    exit 1
fi
echo "All $TOTAL checks pass on $(anvil_release_label "$SUITE")."
