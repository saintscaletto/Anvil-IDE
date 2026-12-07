#!/usr/bin/env bash
# Build Anvil for the Ubuntu release this userland belongs to.
#
# The native binaries are linked against the target release's libc and
# WebKitGTK, so this script must run inside that release: an Ubuntu 24.04 host
# produces a 24.04 binary, and `scripts/build-distro-matrix.sh` is what runs it
# once per release. The UI bundle is platform-independent JavaScript and is
# built once with `ANVIL_SKIP_UI=1` skipping it for subsequent releases.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

MODE="${1:-release}"
BUILD_DIR="${ANVIL_BUILD_DIR:-$ROOT/build/$MODE}"

SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
if [ -z "$SUITE" ]; then
    if ! SUITE="$(anvil_host_target)"; then
        echo "error: this is not a supported platform." >&2
        echo "Build inside one of: $(anvil_all_targets | tr '\n' ' '), or run scripts/build-distro-matrix.sh." >&2
        exit 1
    fi
else
    SUITE="$(anvil_target_of "$SUITE")" || {
        echo "error: unsupported target '$SUITE'" >&2
        exit 1
    }
fi
if ! anvil_matrix_is_supported "$SUITE"; then
    echo "error: ANVIL_TARGET=$SUITE is not in the supported matrix ($(anvil_all_targets | tr '\n' ' '))" >&2
    exit 1
fi

WEBKIT="$(anvil_webkit_api "$SUITE")"
case "$SUITE" in
    ubuntu_20_04)
        # Ubuntu 20.04 ships no C++20 compiler by default and its libstdc++ is
        # older than what the language needs, so the package carries the
        # runtime statically instead of demanding a newer libstdc++6.
        : "${CC:=gcc-10}"
        : "${CXX:=g++-10}"
        export CC CXX
        STATIC_LIBSTDCXX=ON
        ;;
    *)
        # Never export an unset CC/CXX here: with `set -u` that aborts the
        # build on the newer releases, which use the default compiler.
        if [ -n "${CC:-}" ]; then export CC; fi
        if [ -n "${CXX:-}" ]; then export CXX; fi
        STATIC_LIBSTDCXX=OFF
        ;;
esac
COMPILER_LABEL="${CXX:-default}"

if [ -f "$ROOT/.sysroot/env.sh" ]; then
    # shellcheck disable=SC1091
    source "$ROOT/.sysroot/env.sh"
elif [ -d "$ROOT/.sysroot/root/usr/lib/x86_64-linux-gnu/pkgconfig" ]; then
    export PKG_CONFIG_PATH="$ROOT/.sysroot/root/usr/lib/x86_64-linux-gnu/pkgconfig:${PKG_CONFIG_PATH:-}"
    export LD_LIBRARY_PATH="$ROOT/.sysroot/root/usr/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
fi

if ! pkg-config --exists "webkit2gtk-$WEBKIT"; then
    echo "error: webkit2gtk-$WEBKIT development files are missing on $(anvil_release_label "$SUITE")." >&2
    echo "Install packaging/debian/control Build-Depends, or run scripts/setup-sysroot.sh." >&2
    exit 1
fi

if [ "$MODE" = "dev" ]; then
    CMAKE_BUILD_TYPE=Debug
    DEV_MODE=ON
    TESTS=ON
    LTO=OFF
else
    CMAKE_BUILD_TYPE=Release
    DEV_MODE=OFF
    TESTS=OFF
    LTO=ON
fi

echo "== target: $(anvil_release_label "$SUITE"), WebKitGTK $WEBKIT, compiler $COMPILER_LABEL =="

# ANVIL_EXTRA_CMAKE_ARGS carries caller-specific switches (the tar.gz fallback
# compiles spdlog in). It is word-split on purpose, so every token is validated
# before it reaches cmake: only -D flags are accepted, and flags that could
# silently remove hardening are refused.
EXTRA_CMAKE_ARGS=()
if [ -n "${ANVIL_EXTRA_CMAKE_ARGS:-}" ]; then
    for token in $ANVIL_EXTRA_CMAKE_ARGS; do
        case "$token" in
            -D*) ;;
            *)
                echo "error: ANVIL_EXTRA_CMAKE_ARGS may only contain -D flags, got '$token'" >&2
                exit 1
                ;;
        esac
        case "$token" in
            -DCMAKE_C_FLAGS*|-DCMAKE_CXX_FLAGS*|-DCMAKE_EXE_LINKER_FLAGS*|\
            -DCMAKE_SHARED_LINKER_FLAGS*|-DCMAKE_BUILD_TYPE*|-DANVIL_WERROR=OFF)
                echo "error: ANVIL_EXTRA_CMAKE_ARGS must not override '$token';" >&2
                echo "hardening and warning policy are not caller-tunable." >&2
                exit 1
                ;;
        esac
        EXTRA_CMAKE_ARGS+=("$token")
    done
fi

mapfile -t GENERATOR < <(anvil_cmake_generator_args)
cmake -S "$ROOT" -B "$BUILD_DIR" "${GENERATOR[@]}" \
    -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" \
    -DANVIL_BUILD_SHELL=ON \
    -DANVIL_BUILD_TESTS="$TESTS" \
    -DANVIL_DEV_MODE="$DEV_MODE" \
    -DANVIL_LTO="$LTO" \
    -DANVIL_WEBKIT="$WEBKIT" \
    -DANVIL_STATIC_LIBSTDCXX="$STATIC_LIBSTDCXX" \
    -DANVIL_PORTABLE_COMPAT="${ANVIL_PORTABLE_COMPAT:-OFF}" \
    "${EXTRA_CMAKE_ARGS[@]}"
cmake --build "$BUILD_DIR" -j "$(nproc)"

if [ "${ANVIL_SKIP_UI:-0}" != "1" ]; then
    if [ ! -d "$ROOT/apps/desktop/node_modules" ]; then
        (cd "$ROOT/apps/desktop" && npm ci --no-audit --no-fund)
    fi
    (cd "$ROOT/apps/desktop" && npm run build)
fi

echo "suite: $SUITE"
echo "core:  $BUILD_DIR/core/anvil-core"
echo "shell: $BUILD_DIR/shell/anvil"
echo "ui:    $ROOT/apps/desktop/dist"
