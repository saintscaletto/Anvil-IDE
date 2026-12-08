#!/usr/bin/env bash
# Prove that the built UI actually opens in a target release.
#
# Usage: check-ui-runs.sh --suite <codename> [--rootfs <dir>] [--build <dir>] [--ui <dir>]
#
# This is the release gate for every supported platform: the shell is started
# inside the target userland under Xvfb with the packaged UI, and it must reach
# the ready handshake (SMOKE_OK). It tests the artifact, not the platform's
# theoretical capabilities, so a bundle that has been downlevelled for an older
# engine passes while a blank window fails.
#
# scripts/check-webview-floor.sh remains as a diagnostic that reports which raw
# engine features are missing; it is not the gate, because a missing feature can
# be polyfilled or rewritten at build time.
#
# Exit codes: 0 = UI reached ready, 1 = it did not, 2 = could not run.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"
# shellcheck source=scripts/lib/rootfs.sh
. "$ROOT/scripts/lib/rootfs.sh"

SUITE=""
ROOTFS=""
BUILD=""
UI=""
while [ "$#" -gt 0 ]; do
    case "$1" in
        --suite) SUITE="${2:?}"; shift 2 ;;
        --rootfs) ROOTFS="${2:?}"; shift 2 ;;
        --build) BUILD="${2:?}"; shift 2 ;;
        --ui) UI="${2:?}"; shift 2 ;;
        *) echo "error: unknown argument $1" >&2; exit 2 ;;
    esac
done

[ -n "$SUITE" ] || { echo "error: --suite is required" >&2; exit 2; }
SUITE="$(anvil_codename_of "$SUITE")" || { echo "error: unknown suite" >&2; exit 2; }
[ -n "$ROOTFS" ] || ROOTFS="$ROOT/build/matrix/$SUITE/rootfs"
[ -n "$BUILD" ] || BUILD="$ROOT/build/repack/focal"
[ -n "$UI" ] || UI="$ROOT/apps/desktop/dist"

[ -d "$ROOTFS" ] || { echo "error: no userland at $ROOTFS" >&2; exit 2; }
[ -x "$BUILD/shell/anvil" ] || { echo "error: no shell at $BUILD/shell/anvil" >&2; exit 2; }
[ -x "$BUILD/core/anvil-core" ] || { echo "error: no core at $BUILD/core/anvil-core" >&2; exit 2; }
[ -f "$UI/index.html" ] || { echo "error: no UI bundle at $UI" >&2; exit 2; }
command -v bwrap >/dev/null 2>&1 || { echo "error: bubblewrap is required" >&2; exit 2; }

WORK="$(mktemp -d /tmp/anvil-uicheck-XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

cat > "$WORK/run.sh" <<'RUN'
set -e
export HOME=/root XDG_RUNTIME_DIR=/run/user/0
mkdir -p /run/user/0 /dev/shm /root/.cache
chmod 700 /run/user/0
Xvfb :93 -screen 0 1400x900x24 >/tmp/uicheck-xvfb.log 2>&1 &
XPID=$!
sleep 2
export DISPLAY=:93 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
export ANVIL_UI_DIR=/ui ANVIL_CORE_PATH=/opt/anvil/core/anvil-core
export ANVIL_CONFIG_DIR=/tmp/cfg ANVIL_CACHE_DIR=/tmp/cache
# A CI runner without a GPU, with a cold page cache, can take far longer than a
# developer machine to load the bundle on WebKitGTK 2.36 or 2.18. The watchdog
# inside the shell is the thing that measures the handshake; this only bounds
# the whole step. Both budgets are deliberately generous: the gate answers "does
# the UI open", not "does it open in 30 seconds".
ANVIL_STARTUP_TIMEOUT_SECONDS="${ANVIL_STARTUP_TIMEOUT_SECONDS:-180}"
export ANVIL_STARTUP_TIMEOUT_SECONDS
timeout 240 /opt/anvil/shell/anvil --smoke-test 2>&1 || true
kill $XPID 2>/dev/null || true
RUN

OUTPUT="$(bwrap --bind "$ROOTFS" / --dev /dev --proc /proc --tmpfs /tmp --tmpfs /dev/shm \
    --bind "$BUILD" /opt/anvil --ro-bind "$UI" /ui --bind "$WORK/run.sh" /run.sh \
    $(anvil_bwrap_namespaces) --uid 0 --gid 0 --clearenv \
    --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin \
    /bin/bash /run.sh 2>&1 || true)"

if printf '%s\n' "$OUTPUT" | grep -q 'SMOKE_OK'; then
    echo "UI opens on $(anvil_release_label "$SUITE"): SMOKE_OK"
    exit 0
fi

printf '%s\n' "$OUTPUT" | tail -25 >&2
echo "error: the UI did not reach the ready handshake on $(anvil_release_label "$SUITE")" >&2
if printf '%s\n' "$OUTPUT" | grep -q 'SMOKE_TIMEOUT'; then
    echo "       (watchdog fired: the page loaded but never reported ready)" >&2
fi
exit 1
