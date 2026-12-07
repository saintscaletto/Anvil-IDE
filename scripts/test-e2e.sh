#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# A dev build tree can be relocated (the release matrix builds one per release
# inside that release's userland), so the path is configurable. build.sh reads
# the same variable.
DEV_BUILD_DIR="${ANVIL_DEV_BUILD_DIR:-${ANVIL_BUILD_DIR:-$ROOT/build/dev}}"
SHELL_BIN="$DEV_BUILD_DIR/shell/anvil"
CORE_BIN="$DEV_BUILD_DIR/core/anvil-core"
if [ ! -x "$SHELL_BIN" ] || [ ! -x "$CORE_BIN" ]; then
    # This test loads its own allowlist page, not the application UI, so the
    # UI bundle is not needed — and a release container has no npm to build it.
    ANVIL_SKIP_UI=1 ANVIL_BUILD_DIR="$DEV_BUILD_DIR" "$ROOT/scripts/build.sh" dev
fi
TMP="$(mktemp -d /tmp/anvil-e2e-XXXXXX)"
XVFB_PID=""
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    rm -rf "$TMP"
}
trap cleanup EXIT

if [ -z "${DISPLAY:-}" ]; then
    # A skip is not a pass. Start a private Xvfb when possible; if there is no
    # display and no Xvfb, refuse unless the caller explicitly accepts that
    # this evidence is missing (ANVIL_ALLOW_NO_DISPLAY=1).
    if command -v Xvfb >/dev/null 2>&1; then
        DISPLAY_NUM=":${ANVIL_E2E_DISPLAY:-97}"
        Xvfb "$DISPLAY_NUM" -screen 0 1400x900x24 >/tmp/anvil-e2e-xvfb.log 2>&1 &
        XVFB_PID=$!
        for _ in $(seq 1 20); do
            [ -e "/tmp/.X11-unix/X${DISPLAY_NUM#:}" ] && break
            sleep 0.2
        done
        export DISPLAY="$DISPLAY_NUM"
        echo "started Xvfb on $DISPLAY"
    elif [ "${ANVIL_ALLOW_NO_DISPLAY:-0}" = "1" ]; then
        echo "skip: no DISPLAY and no Xvfb (allowed by ANVIL_ALLOW_NO_DISPLAY=1)" >&2
        exit 0
    else
        echo "error: no DISPLAY and no Xvfb; set ANVIL_ALLOW_NO_DISPLAY=1 to skip" >&2
        exit 1
    fi
fi
OUTPUT="$(ANVIL_CONFIG_DIR="$TMP/config" ANVIL_CACHE_DIR="$TMP/cache" \
    ANVIL_UI_DIR="$ROOT/tests/e2e/workspace-allowlist" \
    ANVIL_CORE_PATH="$CORE_BIN" \
    timeout 45 "$SHELL_BIN" --smoke-test --dev \
        --ui-dir "$ROOT/tests/e2e/workspace-allowlist" \
        --core "$CORE_BIN" \
        --workspace "$ROOT/tests/fixtures/sample_cpp" 2>/dev/null || true)"
echo "$OUTPUT"
echo "$OUTPUT" | grep -q 'SMOKE_OK' || {
    echo "error: shell workspace allowlist or bridge smoke test failed" >&2
    exit 1
}
echo "shell allowlist smoke: PASS"
