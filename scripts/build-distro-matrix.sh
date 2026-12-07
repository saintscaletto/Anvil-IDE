#!/usr/bin/env bash
# Build one Anvil package per supported Ubuntu release, from one source tree.
#
# This is the release assembly point for 0.0.3: the developer's own Ubuntu
# release stops mattering. Each package is configured, compiled, tested,
# packaged and smoke-tested inside the userland it targets, so dependency
# names and the glibc symbol floor come from that release instead of the host.
#
# Usage:
#   scripts/build-distro-matrix.sh                 # all four releases
#   scripts/build-distro-matrix.sh ubuntu_24_04 astra_1_7   # a subset
#   (ubuntu_24_04, 24.04 and noble are accepted as aliases)
#   scripts/build-distro-matrix.sh --driver rootfs # force the no-root path
#
# Drivers:
#   container  podman or docker with ubuntu:<release> images (preferred in CI)
#   rootfs     release userland assembled from that release's packages and run
#              under bubblewrap user namespaces (no root, no container runtime)
#   host       build only for the release this machine is (fast local check)
#
# Environment:
#   ANVIL_DRIVER        same as --driver
#   ANVIL_JOBS          reserved; builds run sequentially today
#   ANVIL_APT_MIRROR    mirror for the rootfs driver
#   ANVIL_SKIP_SMOKE=1  skip the install/GUI smoke test (not recommended)
#   ANVIL_SKIP_E2E=1    skip the shell workspace-allowlist test (not recommended)
#   ANVIL_SKIP_LSP=1    skip the real-clangd test (not recommended)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"
# shellcheck source=scripts/lib/rootfs.sh
. "$ROOT/scripts/lib/rootfs.sh"

DRIVER="${ANVIL_DRIVER:-auto}"
RELEASES=()
while [ "$#" -gt 0 ]; do
    case "$1" in
        --driver) DRIVER="${2:?--driver needs a value}"; shift 2 ;;
        --driver=*) DRIVER="${1#*=}"; shift ;;
        --skip-smoke) ANVIL_SKIP_SMOKE=1; shift ;;
        -h|--help) sed -n '2,30p' "$0"; exit 0 ;;
        -*) echo "error: unknown option $1" >&2; exit 1 ;;
        *)
            target="$(anvil_target_of "$1")" || {
                echo "error: unsupported target '$1' (supported: $(anvil_all_targets | tr '\n' ' '))" >&2
                exit 1
            }
            RELEASES+=("$target")
            shift
            ;;
    esac
done

if [ "${#RELEASES[@]}" -eq 0 ]; then
    # Every platform the release supports, native build targets first and
    # repack targets after them. A release is not done until all of these
    # produce an artifact and pass their gate.
    mapfile -t RELEASES < <(anvil_all_targets)
fi

case "$DRIVER" in
    auto)
        if command -v podman >/dev/null 2>&1; then
            DRIVER=container
        elif command -v docker >/dev/null 2>&1; then
            DRIVER=container
        elif command -v bwrap >/dev/null 2>&1; then
            DRIVER=rootfs
        else
            echo "error: no container runtime and no bubblewrap; cannot build the matrix." >&2
            echo "Install podman/docker or bubblewrap, or pass --driver host for this release only." >&2
            exit 1
        fi
        ;;
    container|rootfs|host) ;;
    *) echo "error: unknown driver '$DRIVER'" >&2; exit 1 ;;
esac

if [ "$DRIVER" = container ]; then
    if command -v podman >/dev/null 2>&1; then
        CONTAINER=podman
    elif command -v docker >/dev/null 2>&1; then
        CONTAINER=docker
    else
        echo "error: --driver container needs podman or docker" >&2
        exit 1
    fi
fi

if [ "$DRIVER" = host ]; then
    HOST_SUITE="$(anvil_host_codename || true)"
    [ -n "$HOST_SUITE" ] || {
        echo "error: --driver host needs a supported Ubuntu host" >&2
        exit 1
    }
    for release in "${RELEASES[@]}"; do
        if anvil_is_repack_target "$release"; then
            echo "error: --driver host cannot build the repack target $release" >&2
            exit 1
        fi
        [ "$release" = "$HOST_SUITE" ] || {
            echo "error: --driver host can only build $HOST_SUITE, not $release" >&2
            exit 1
        }
    done
fi

echo "== Anvil distro matrix =="
echo "driver:   $DRIVER"
echo "releases: ${RELEASES[*]}"
echo "version:  $("$ROOT/scripts/check-version.sh" --print)"

# The UI bundle is platform-independent JavaScript. Build it once on the host;
# the native binaries and the package metadata are what must come from each
# target release.
echo
echo "== UI bundle (host) =="
if [ -f "$ROOT/apps/desktop/dist/index.html" ] && [ "${ANVIL_REBUILD_UI:-0}" != "1" ]; then
    echo "reusing apps/desktop/dist"
else
    if ! command -v npm >/dev/null 2>&1; then
        echo "error: npm is required to build the UI bundle (or ship apps/desktop/dist)." >&2
        exit 1
    fi
    if [ ! -d "$ROOT/apps/desktop/node_modules" ]; then
        (cd "$ROOT/apps/desktop" && npm ci --no-audit --no-fund)
    fi
    (cd "$ROOT/apps/desktop" && npm run typecheck && npm run build)
fi

LOG_DIR="$ROOT/build/matrix/logs"
mkdir -p "$LOG_DIR"
RESULTS=()
FAILED=()

container_build() {
    local suite="$1" image
    image="ubuntu:$(anvil_release_version "$suite")"
    local packages
    packages="$(anvil_rootfs_packages "$suite" | tr '\n' ' ')"
    "$CONTAINER" run --rm \
        -v "$ROOT":/src:rw \
        -v "$LOG_DIR":/logs:rw \
        -e ANVIL_TARGET="$suite" \
        -e ANVIL_SKIP_SMOKE="${ANVIL_SKIP_SMOKE:-0}" \
        -e DEBIAN_FRONTEND=noninteractive \
        --shm-size=512m \
        "$image" /bin/bash -lc "
            set -euo pipefail
            apt-get update -qq
            apt-get install -y -qq --no-install-recommends $packages >/dev/null
            cd /src
            export ANVIL_BUILD_DIR=/src/build/matrix/$suite/release
            export ANVIL_TEST_BUILD_DIR=/src/build/matrix/$suite/tests
            export ANVIL_SKIP_UI=1
            scripts/build-deb.sh 2>&1 | tee build/matrix/logs/$suite.log
            if [ \"\${ANVIL_SKIP_SMOKE:-0}\" != 1 ]; then
                scripts/smoke-deb.sh dist/$suite/anvil_*.deb --suite $suite 2>&1 | tee -a build/matrix/logs/$suite.log
            fi
            if [ \"\${ANVIL_SKIP_E2E:-0}\" != 1 ]; then
                export ANVIL_DEV_BUILD_DIR=/src/build/matrix/$suite/dev
                scripts/test-e2e.sh 2>&1 | tee -a build/matrix/logs/$suite.log
            fi
        "
}

rootfs_build() {
    local suite="$1"
    local base="$ROOT/build/matrix/$suite"
    local rootfs="$base/rootfs" work="$base/rootfs-work"
    mkdir -p "$base" "$LOG_DIR"
    anvil_rootfs_prepare "$suite" "$rootfs" "$work"
    # Build trees live per release: a cache configured on the host or for
    # another release is not reusable and would fail loudly (or worse, quietly
    # link against the wrong libraries).
    ANVIL_SKIP_SMOKE="${ANVIL_SKIP_SMOKE:-0}" \
    ANVIL_TARGET="$suite" \
    ANVIL_SKIP_UI=1 anvil_rootfs_run "$rootfs" "$ROOT" -- /bin/bash -lc "
        set -euo pipefail
        cd /src
        export ANVIL_BUILD_DIR=/src/build/matrix/$suite/release
        export ANVIL_TEST_BUILD_DIR=/src/build/matrix/$suite/tests
        export ANVIL_SKIP_UI=1
        scripts/build-deb.sh 2>&1 | tee build/matrix/logs/$suite.log
        # Real clangd against the dev-mode core that test.sh just built. The
        # sandbox cannot nest inside this userland, so the documented dev
        # override is used and the output says so.
        if [ \"\${ANVIL_SKIP_LSP:-0}\" != 1 ] && command -v clangd >/dev/null 2>&1; then
            ANVIL_LSP_ALLOW_UNSANDBOXED=1 \
            ANVIL_LSP_CORE=/src/build/matrix/$suite/tests/core/anvil-core \
                scripts/test-clangd.sh 2>&1 | tee -a build/matrix/logs/$suite.log
        fi
        if [ \"\${ANVIL_SKIP_SMOKE:-0}\" != 1 ]; then
            scripts/smoke-deb.sh dist/$suite/anvil_*.deb --suite $suite 2>&1 | tee -a build/matrix/logs/$suite.log
        fi
        if [ \"\${ANVIL_SKIP_E2E:-0}\" != 1 ]; then
            export ANVIL_DEV_BUILD_DIR=/src/build/matrix/$suite/dev
            scripts/test-e2e.sh 2>&1 | tee -a build/matrix/logs/$suite.log
        fi
    "
}

host_build() {
    local suite="$1"
    ANVIL_TARGET="$suite" ANVIL_SKIP_SMOKE="${ANVIL_SKIP_SMOKE:-0}" \
        ANVIL_BUILD_DIR="$ROOT/build/matrix/$suite/release" \
        ANVIL_TEST_BUILD_DIR="$ROOT/build/matrix/$suite/tests" \
        "$ROOT/scripts/build-deb.sh" 2>&1 | tee "$LOG_DIR/$suite.log"
    if [ "${ANVIL_SKIP_SMOKE:-0}" != 1 ]; then
        ANVIL_TARGET="$suite" "$ROOT/scripts/smoke-deb.sh" dist/"$suite"/anvil_*.deb \
            --suite "$suite" 2>&1 | tee -a "$LOG_DIR/$suite.log"
    fi
}

for suite in "${RELEASES[@]}"; do
    echo
    echo "=============================================================="
    echo "== $(anvil_release_label "$suite")"
    echo "=============================================================="
    mkdir -p "$ROOT/dist/$suite"
    rm -f "$ROOT/dist/$suite"/anvil_*.deb

    if anvil_is_repack_target "$suite"; then
        # A repack target cannot build the tree; its script assembles the
        # package from portable binaries and runs the UI gate itself.
        ANVIL_SKIP_SMOKE="${ANVIL_SKIP_SMOKE:-0}" \
            "$ROOT/scripts/build-astra.sh" --target "$suite" 2>&1 | tee "$LOG_DIR/$suite.log"
    elif [ "$DRIVER" = container ]; then
        container_build "$suite"
    elif [ "$DRIVER" = rootfs ]; then
        rootfs_build "$suite"
    else
        host_build "$suite"
    fi

    deb="$(ls "$ROOT/dist/$suite"/anvil_*.deb 2>/dev/null | head -n 1 || true)"
    if [ -n "$deb" ] && [ -f "$deb" ]; then
        RESULTS+=("$suite|$deb|$(sha256sum "$deb" | awk '{print $1}')")
    else
        FAILED+=("$suite")
    fi
done

echo
echo "== matrix summary =="
if [ "${#RESULTS[@]}" -gt 0 ]; then
    printf '%-10s %-12s %s\n' "release" "size" "sha256"
    for row in "${RESULTS[@]}"; do
        IFS='|' read -r suite deb hash <<<"$row"
        printf '%-10s %-12s %s\n' "$suite" \
            "$(stat -c%s "$deb" | awk '{printf "%.1f MiB", $1/1048576}')" "$hash"
        echo "           dist/$suite/$(basename "$deb")"
    done
fi
if [ "${#FAILED[@]}" -gt 0 ]; then
    echo
    echo "FAILED: ${FAILED[*]} (see build/matrix/logs/)" >&2
    exit 1
fi
echo
echo "All requested releases built. Packages are in dist/<release>/."
