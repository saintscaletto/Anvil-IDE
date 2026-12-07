#!/usr/bin/env bash
# Build the Anvil package for an Astra Linux release.
#
# Supported targets: astra_1_7 (Smolensk) and astra_2_12 (Orel).
#
# Astra is a repack target, not a build target. Astra 1.7 is Debian 10-based
# (glibc 2.28, GCC 8.3, WebKitGTK 2.36); Astra 2.12 is Debian 9-based (glibc
# 2.24, GCC 6.3, WebKitGTK 2.18). Neither ships a C++20 compiler with
# std::jthread, so the tree cannot be compiled there. The package is assembled
# from binaries built on Ubuntu 20.04 (glibc floor 2.17, spdlog compiled in),
# and its dependency names come from dpkg-shlibdeps inside the Astra userland.
#
# Before packaging, the built UI must open in the target userland
# (scripts/check-ui-runs.sh). If it does not, no package is produced: a package
# that opens a blank window is worse than no package. This is why the script
# can legitimately exit 1 with a reason instead of an artifact.
#
# Usage: scripts/build-astra.sh [--target astra_1_7|astra_2_12] [--force]
#   --target  Astra release to package (default: $ANVIL_TARGET, else astra_1_7)
#   --force   package even if the UI gate fails (investigation only)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"
# shellcheck source=scripts/lib/rootfs.sh
. "$ROOT/scripts/lib/rootfs.sh"

FORCE=0
SUITE="${ANVIL_TARGET:-astra_1_7}"
while [ "$#" -gt 0 ]; do
    case "$1" in
        --target) SUITE="${2:?--target needs a value}"; shift 2 ;;
        --force) FORCE=1; shift ;;
        *) echo "error: unknown argument $1" >&2; exit 2 ;;
    esac
done
SUITE="$(anvil_target_of "$SUITE")" || { echo "error: unknown Astra target" >&2; exit 2; }
if ! anvil_is_repack_target "$SUITE" || ! anvil_is_astra "$SUITE"; then
    echo "error: '$SUITE' is not an Astra repack target" >&2
    exit 2
fi

BASE="$ROOT/build/matrix/$SUITE"
ROOTFS="$BASE/rootfs"
WORK="$BASE/rootfs-work"
REPACK_BUILD="$ROOT/build/repack/ubuntu_20_04"
FOCAL_ROOTFS="$ROOT/build/matrix/ubuntu_20_04/rootfs"
FOCAL_WORK="$ROOT/build/matrix/ubuntu_20_04/rootfs-work"
DIST="$ROOT/dist/$SUITE"
VERSION="$("$ROOT/scripts/check-version.sh" --print)-$(anvil_package_revision)"

echo "== target =="
anvil_release_label "$SUITE"
echo "version:     $VERSION"
echo "webkit api:  $(anvil_webkit_api "$SUITE")"
echo "glibc floor: $(anvil_glibc_floor "$SUITE")"
echo "note:        repack target — binaries are built on Ubuntu 20.04"

# 1. Portable binaries, shared by both Astra releases. Header-only spdlog (Astra
#    has no matching libspdlog soname) and the glibc shim (GCC 10's libstdc++
#    wants pthread_cond_clockwait, which both Astra releases predate).
# Rebuild whenever the binaries are missing *or older than the sources they are
# built from*. A cached repack tree silently shipped binaries from an older
# commit once, so freshness is checked instead of assumed; set
# ANVIL_REPACK_NO_REBUILD=1 to accept a cache that was verified by hand.
repack_is_stale() {
    local binary="$REPACK_BUILD/core/anvil-core"
    [ -x "$binary" ] || return 0
    [ -x "$REPACK_BUILD/shell/anvil" ] || return 0
    [ -x "$REPACK_BUILD/core/anvil-git-credential" ] || return 0
    local newer
    newer="$(find "$ROOT/core" "$ROOT/shell" "$ROOT/CMakeLists.txt" \
        -newer "$binary" -print -quit 2>/dev/null)"
    [ -n "$newer" ]
}

if repack_is_stale && [ "${ANVIL_REPACK_NO_REBUILD:-0}" != 1 ]; then
    echo
    echo "== portable binaries (Ubuntu 20.04 userland) =="
    anvil_rootfs_prepare ubuntu_20_04 "$FOCAL_ROOTFS" "$FOCAL_WORK"
    # The environment is cleared inside the sandbox on purpose, so the build
    # switches must be exported *in there*, not on the bwrap command line.
    anvil_rootfs_run "$FOCAL_ROOTFS" "$ROOT" -- /bin/bash -c "
        set -euo pipefail
        cd /src
        export ANVIL_TARGET=ubuntu_20_04
        export ANVIL_SKIP_UI=1
        export ANVIL_PORTABLE_COMPAT=ON
        export ANVIL_BUILD_DIR=/src/build/repack/ubuntu_20_04
        export ANVIL_EXTRA_CMAKE_ARGS=-DANVIL_SPDLOG_HEADER_ONLY=ON
        scripts/build.sh release
    "
fi

# 2. The Astra userland. Assembled from Astra's own packages; its dpkg is what
#    names the dependencies later, and its WebKitGTK is what the UI gate uses.
echo
echo "== Astra userland =="
anvil_rootfs_prepare "$SUITE" "$ROOTFS" "$WORK"

# 3. The release gate: the built UI must actually open in this userland. The
#    raw engine probe below is a diagnostic, not the gate, because missing
#    features are polyfilled or rewritten at build time.
echo
echo "== UI gate =="
if ! "$ROOT/scripts/check-ui-runs.sh" --suite "$SUITE" --rootfs "$ROOTFS" \
        --build "$REPACK_BUILD" --ui "$ROOT/apps/desktop/dist"; then
    if [ "$FORCE" -ne 1 ]; then
        cat <<MESSAGE

No Astra package produced: the UI does not open on this platform.

The package is not written because a package that shows a blank window is
worse than no package. Re-run with --force to inspect the artifact anyway.
MESSAGE
        exit 1
    fi
    echo "warning: --force given; packaging a UI that failed to open" >&2
fi

echo
echo "== engine capabilities (diagnostic) =="
"$ROOT/scripts/check-webview-floor.sh" --suite "$SUITE" --rootfs "$ROOTFS" \
    --build "$REPACK_BUILD" || true

# 4. Stage on the host, then let Astra's own dpkg-shlibdeps name the
#    dependencies.
echo
echo "== stage =="
STAGE="$ROOT/build/deb/$SUITE/root"
ANVIL_TARGET="$SUITE" ANVIL_BUILD_DIR="$REPACK_BUILD" \
    "$ROOT/scripts/stage-deb.sh" "$STAGE"
mkdir -p "$DIST"
"$ROOT/scripts/gen-sbom.py" "$STAGE" "$DIST/sbom.json"
install -Dm644 "$DIST/sbom.json" "$STAGE/usr/share/doc/anvil/sbom.json"

echo "== dependencies (inside Astra) =="
DEPDIR="$ROOT/build/deb/$SUITE/depwork"
rm -rf "$DEPDIR" && mkdir -p "$DEPDIR/debian"
cat > "$DEPDIR/debian/control" <<'CONTROL'
Source: anvil
Section: devel
Priority: optional
Maintainer: Anvil IDE Authors <anvil@localhost>
Package: anvil
Architecture: amd64
Description: dependency probe
CONTROL
anvil_rootfs_run "$ROOTFS" "$ROOT" -- /bin/bash -c "
    cd /src/build/deb/$SUITE/depwork && \
    dpkg-shlibdeps -O /src/build/deb/$SUITE/root/usr/bin/anvil \
        /src/build/deb/$SUITE/root/usr/lib/anvil/anvil-core \
        /src/build/deb/$SUITE/root/usr/lib/anvil/anvil-git-credential 2>/dev/null | \
    sed -n 's/^shlibs:Depends=//p' > deps.txt
"
DEPS="$(cat "$DEPDIR/deps.txt" 2>/dev/null || true)"
if [ -z "$DEPS" ]; then
    echo "error: dpkg-shlibdeps produced no dependency list on Astra" >&2
    exit 1
fi

echo "== package =="
mkdir -p "$STAGE/DEBIAN"
cat > "$STAGE/DEBIAN/control" <<CONTROL
Package: anvil
Version: $VERSION
Section: devel
Priority: optional
Architecture: amd64
Depends: $DEPS
Recommends: bubblewrap, clangd, gdb | lldb, git, cmake, ninja-build
Suggests: libsecret-1-0
Installed-Size: $(du -sk "$STAGE/usr" | awk '{print $1}')
Maintainer: Anvil IDE Authors <anvil@localhost>
Homepage: https://anvil.dev
Description: Fast, lightweight C++ IDE with a native core
 Anvil is a C++-first integrated development environment combining
 clangd-powered intelligence with a native C++ core for filesystem
 access, language-server management, and security policy.
 .
 This package is built for $(anvil_release_label "$SUITE") from binaries
 compiled on Ubuntu 20.04, because this Astra release does not ship a
 C++20 compiler with std::jthread.
CONTROL
install -m755 "$ROOT/packaging/debian/postinst" "$STAGE/DEBIAN/postinst"
install -m755 "$ROOT/packaging/debian/prerm" "$STAGE/DEBIAN/prerm"
install -m755 "$ROOT/packaging/debian/postrm" "$STAGE/DEBIAN/postrm"
chmod 0644 "$STAGE/usr/share/applications/anvil.desktop" \
           "$STAGE/usr/share/metainfo/dev.anvil.Anvil.metainfo.xml"

DEB="$DIST/$(anvil_package_filename "$SUITE" "$VERSION")"
rm -f "$DEB"
# -Zxz: dpkg 1.18 (Astra) and 1.19 (Ubuntu 20.04) cannot read the
# zstd members this host would produce by default.
dpkg-deb --build -Zxz --root-owner-group "$STAGE" "$DEB"
"$ROOT/scripts/check-glibc-symbols.sh" "$SUITE" \
    "$STAGE/usr/bin/anvil" "$STAGE/usr/lib/anvil/anvil-core" \
    "$STAGE/usr/lib/anvil/anvil-git-credential"
"$ROOT/scripts/write-checksums.sh" "$DIST"

echo
echo "Built: $DEB"
echo "Verify and smoke-test it inside the Astra userland with:"
echo "  scripts/smoke-deb.sh $DEB --suite $SUITE"
