#!/usr/bin/env bash
# Run the C++ test suite in this userland.
#
# The suite is compiler- and library-version sensitive: CI runs it once per
# supported Ubuntu release, and scripts/build-distro-matrix.sh runs it inside
# each release rootfs. On 20.04 that means g++-10, because the default GCC 9
# has no C++20 threading primitives.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

BUILD_DIR="${ANVIL_TEST_BUILD_DIR:-$ROOT/build/tests}"

SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_host_target || true)"
else
    SUITE="$(anvil_target_of "$SUITE" 2>/dev/null || printf '%s' "$SUITE")"
fi
if [ "$SUITE" = "ubuntu_20_04" ]; then
    : "${CC:=gcc-10}"
    : "${CXX:=g++-10}"
    export CC CXX
fi

"$ROOT/scripts/check-version.sh"
mapfile -t GENERATOR < <(anvil_cmake_generator_args)
cmake -S "$ROOT" -B "$BUILD_DIR" "${GENERATOR[@]}" \
    -DCMAKE_BUILD_TYPE=Debug \
    -DANVIL_BUILD_SHELL=OFF \
    -DANVIL_BUILD_TESTS=ON \
    -DANVIL_DEV_MODE=ON \
    -DANVIL_LTO=OFF
cmake --build "$BUILD_DIR" -j "$(nproc)"
(cd "$BUILD_DIR" && ctest --output-on-failure -j "$(nproc)")
