#!/usr/bin/env bash
# Compare Anvil with VS Code on startup, idle memory, and install size.
#
# Requirements: Xvfb, xdotool, python3, VS Code (code) on PATH.
# The numbers are only meaningful on the same machine and display; run it on
# the target desktop before quoting them.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# Read the version instead of hardcoding it in the results table.
ANVIL_VERSION="$(sed -n 's/.*inline constexpr std::string_view kVersion = "\([^"]*\)".*/\1/p' \
    "$ROOT/core/include/anvil/version.hpp")"
: "${ANVIL_VERSION:=unknown}"
DISPLAY_NUM="${ANVIL_BENCH_DISPLAY:-:97}"
WORKSPACE="${ANVIL_BENCH_WORKSPACE:-$ROOT}"
ANVIL_SHELL="$ROOT/build/release/shell/anvil"
ANVIL_CORE="$ROOT/build/release/core/anvil-core"
ANVIL_UI="$ROOT/apps/desktop/dist"
XVFB_BIN="${XVFB_BIN:-/tmp/xvfb-root/usr/bin/Xvfb}"
XDOTOOL_BIN="${XDOTOOL_BIN:-/tmp/xdotool-root/usr/bin/xdotool}"

[ -x "$ANVIL_SHELL" ] || { echo "error: run scripts/build.sh release first" >&2; exit 1; }
[ -x "$ANVIL_CORE" ] || { echo "error: release core is missing" >&2; exit 1; }
command -v python3 >/dev/null || { echo "error: python3 is required" >&2; exit 1; }
if [ ! -x "$XVFB_BIN" ]; then
    XVFB_BIN="$(command -v Xvfb || true)"
fi
[ -n "$XVFB_BIN" ] || { echo "error: Xvfb is required" >&2; exit 1; }
if [ ! -x "$XDOTOOL_BIN" ]; then
    XDOTOOL_BIN="$(command -v xdotool || true)"
fi

TMP="$(mktemp -d /tmp/anvil-bench-XXXXXX)"
cleanup() {
    set +e
    [ -n "${ANVIL_PID:-}" ] && kill "$ANVIL_PID" 2>/dev/null
    [ -n "${CODE_PID:-}" ] && kill "$CODE_PID" 2>/dev/null
    pkill -f "user-data-dir=$TMP/vscode" 2>/dev/null
    [ -n "${XPID:-}" ] && kill "$XPID" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

"$XVFB_BIN" "$DISPLAY_NUM" -screen 0 1600x1000x24 -nolisten tcp \
    >"$TMP/xvfb.log" 2>&1 &
XPID=$!
sleep 2
export DISPLAY="$DISPLAY_NUM"
if [ -n "$XDOTOOL_BIN" ]; then
    export LD_LIBRARY_PATH="/tmp/xdotool-root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
fi

ms_now() { date +%s%N; }
ms_diff() { echo $(( ($1 - $2) / 1000000 )); }

echo "## Anvil"
mkdir -p "$TMP/anvil-config" "$TMP/anvil-cache"
START=$(ms_now)
OUT="$(ANVIL_CONFIG_DIR="$TMP/anvil-config" ANVIL_CACHE_DIR="$TMP/anvil-cache" \
    ANVIL_UI_DIR="$ANVIL_UI" ANVIL_CORE_PATH="$ANVIL_CORE" \
    timeout 60 "$ANVIL_SHELL" --smoke-test 2>/dev/null || true)"
END=$(ms_now)
if echo "$OUT" | grep -q SMOKE_OK; then
    ANVIL_START_MS=$(ms_diff "$END" "$START")
else
    ANVIL_START_MS="failed"
fi

ANVIL_CONFIG_DIR="$TMP/anvil-config" ANVIL_CACHE_DIR="$TMP/anvil-cache" \
    ANVIL_UI_DIR="$ANVIL_UI" ANVIL_CORE_PATH="$ANVIL_CORE" \
    "$ANVIL_SHELL" --workspace "$WORKSPACE" --e2e --e2e-file README.md \
    >"$TMP/anvil.log" 2>&1 &
ANVIL_PID=$!
sleep 18
ANVIL_MEM=$(python3 "$ROOT/scripts/bench_memory.py" "$ANVIL_PID" 2>/dev/null || echo "?")
kill "$ANVIL_PID" 2>/dev/null || true
wait "$ANVIL_PID" 2>/dev/null || true
unset ANVIL_PID

echo "## VS Code"
if command -v code >/dev/null 2>&1; then
    VS_USER="$TMP/vscode"
    mkdir -p "$VS_USER/extensions"
    START=$(ms_now)
    code -n --no-sandbox --disable-gpu --disable-dev-shm-usage --disable-extensions \
        --user-data-dir="$VS_USER" --extensions-dir="$VS_USER/extensions" \
        "$WORKSPACE" >"$TMP/code.log" 2>&1 &
    CODE_PID=$!
    CODE_START_MS="timeout"
    for _ in $(seq 1 1200); do
        if [ -x "$XDOTOOL_BIN" ] && "$XDOTOOL_BIN" search --onlyvisible \
            --name "Visual Studio Code" >/dev/null 2>&1; then
            END=$(ms_now)
            CODE_START_MS=$(ms_diff "$END" "$START")
            break
        fi
        sleep 0.05
    done
    sleep 18
    CODE_ROOT="$(pgrep -f "user-data-dir=$VS_USER" | sort -n | head -1 || true)"
    if [ -n "$CODE_ROOT" ]; then
        CODE_MEM=$(python3 "$ROOT/scripts/bench_memory.py" "$CODE_ROOT" 2>/dev/null || echo "?")
    else
        CODE_MEM="?"
    fi
    pkill -f "user-data-dir=$VS_USER" 2>/dev/null || true
    unset CODE_PID
else
    CODE_START_MS="not installed"
    CODE_MEM="-"
fi

ANVIL_DEB=$(ls -1 "$ROOT"/dist/anvil_*_amd64.deb 2>/dev/null | tail -1 || true)
ANVIL_DEB_SIZE="-"
if [ -n "$ANVIL_DEB" ]; then
    ANVIL_DEB_SIZE="$(du -h "$ANVIL_DEB" | cut -f1)"
fi
ANVIL_INSTALLED="$(du -sk "$ROOT/build/release" "$ANVIL_UI" 2>/dev/null | awk '{s+=$1} END {printf "%.0f", s/1024}')"
VS_INSTALLED="$(dpkg-query -W -f='${Installed-Size}' code 2>/dev/null || echo '?')"
VS_VERSION="$(code --version 2>/dev/null | head -1 || echo '?')"

cat <<EOF

| Metric | Anvil ${ANVIL_VERSION} | VS Code ${VS_VERSION} |
|---|---|---|
| Start to interactive (ms) | ${ANVIL_START_MS} | ${CODE_START_MS} |
| Idle PSS with a project (MiB) | ${ANVIL_MEM} | ${CODE_MEM} |
| Package size | ${ANVIL_DEB_SIZE} | $(dpkg-query -W -f='${Installed-Size}' code 2>/dev/null | awk '{printf "%.0f MiB installed", $1/1024}') |
| Installed tree (MiB) | ${ANVIL_INSTALLED} | $(awk -v k="$VS_INSTALLED" 'BEGIN{printf "%.0f", k/1024}') |
| Bundled browser | system WebKitGTK | Chromium/Electron |

Notes:
- Anvil startup is measured from process launch until the shell reports the
  UI ready over the bridge (\`SMOKE_OK\`), with a fresh config and cache.
- VS Code startup is measured until an X11 window titled "Visual Studio Code"
  becomes visible, with extensions disabled and a fresh profile. It is not a
  measurement of full extension-host readiness.
- Memory is the sum of PSS for the process tree after 18 s of idle time with
  the repository open.
- Both runs use Xvfb (no GPU, software rendering), so absolute numbers will
  differ on a real desktop.
- Package size compares the Anvil .deb with the installed VS Code tree.
EOF
