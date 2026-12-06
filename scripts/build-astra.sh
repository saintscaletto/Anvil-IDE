#!/usr/bin/env bash
# Build the Anvil package for Astra Linux 2.12 (Orel).
#
# Astra is a repack target, not a build target. Its public userland is
# Debian 9-based — glibc 2.24, GCC 6.3, WebKitGTK 2.18 — so the tree cannot be
# compiled there: there is no C++20 compiler and no std::jthread. The package is
# therefore assembled from binaries built on Ubuntu 20.04 (glibc floor 2.17,
# spdlog compiled in), and its dependency names come from dpkg-shlibdeps inside
# an Astra userland.
#
# Before packaging, the target engine is probed with the real UI requirements
# (scripts/check-webview-floor.sh). If the engine cannot parse what Monaco
# contains, no package is produced: a package that opens a blank window is worse
# than no package. This is why the script can legitimately exit 1 with a reason
# instead of an artifact.
#
# Usage: scripts/build-astra.sh [--force]
#   --force   package even if the engine probe fails (for investigation only;
#             the resulting package is known to show a blank window)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"
# shellcheck source=scripts/lib/rootfs.sh
. "$ROOT/scripts/lib/rootfs.sh"

FORCE=0
[ "${1:-}" = "--force" ] && FORCE=1

SUITE=astra
BASE="$ROOT/build/matrix/$SUITE"
ROOTFS="$BASE/rootfs"
WORK="$BASE/rootfs-work"
REPACK_BUILD="$ROOT/build/repack/focal"
FOCAL_ROOTFS="$ROOT/build/matrix/focal/rootfs"
FOCAL_WORK="$ROOT/build/matrix/focal/rootfs-work"
DIST="$ROOT/dist/$SUITE"
VERSION="$("$ROOT/scripts/check-version.sh" --print)-$(anvil_package_revision "$SUITE")"

echo "== target =="
anvil_release_label "$SUITE"
echo "version:     $VERSION"
echo "webkit api:  $(anvil_webkit_api "$SUITE")"
echo "glibc floor: $(anvil_glibc_floor "$SUITE")"
echo "note:        repack target — binaries are built on Ubuntu 20.04"

# 1. Portable binaries. Header-only spdlog (Astra has no libspdlog soname) and
#    the glibc shim (Astra is 2.24; GCC 10's libstdc++ wants 2.30).
if [ ! -x "$REPACK_BUILD/shell/anvil" ] || [ ! -x "$REPACK_BUILD/core/anvil-core" ]; then
    echo
    echo "== portable binaries (Ubuntu 20.04 userland) =="
    anvil_rootfs_prepare focal "$FOCAL_ROOTFS" "$FOCAL_WORK"
    ANVIL_SUITE=focal ANVIL_SKIP_UI=1 ANVIL_PORTABLE_COMPAT=ON \
        ANVIL_BUILD_DIR="$REPACK_BUILD" \
        ANVIL_EXTRA_CMAKE_ARGS="-DANVIL_SPDLOG_HEADER_ONLY=ON" \
        anvil_rootfs_run "$FOCAL_ROOTFS" "$ROOT" -- /bin/bash -c '
            cd /src && scripts/build.sh release
        '
fi

# 2. The engine probe. This is the gate that decides whether an artifact may
#    exist at all.
echo
echo "== engine floor =="
PROBE_STATUS=0
"$ROOT/scripts/check-webview-floor.sh" --suite "$SUITE" --rootfs "$ROOTFS" \
    --build "$REPACK_BUILD" || PROBE_STATUS=$?
if [ "$PROBE_STATUS" -ne 0 ] && [ "$FORCE" -ne 1 ]; then
    cat <<MESSAGE

No Astra package produced.

Astra 2.12 (Orel) ships WebKitGTK 2.18, whose JavaScriptCore cannot parse
regular expressions that Monaco — the editor the whole product is built on —
contains: Unicode property escapes, named capture groups, and the dotAll flag.
Those are syntax, not library functions, so they cannot be polyfilled, and one
of them makes the engine reject the entire UI bundle.

The native stack does work there: the shell loads, the core runs, and the
bridge delivers messages (see the probe output above, where the page itself
reports through that bridge). What does not work is the editor.

Options:
  1. Target an Astra release that ships WebKitGTK >= 2.40 (none is public in
     dl.astralinux.ru/astra/stable as of this build).
  2. Accept a reduced Astra build with a non-Monaco editor (a separate UI
     surface; a product decision, not a packaging one).
  3. Ship Astra only as a CLI/core package (anvil-core --stdio) without the IDE.

Re-run with --force to see the package this would have produced. It is known to
open a blank window.
MESSAGE
    exit 1
fi
if [ "$PROBE_STATUS" -ne 0 ]; then
    echo "warning: --force given; packaging an engine that fails the floor probe" >&2
fi

# 3. Stage on the host, then let Astra's own dpkg-shlibdeps name the
#    dependencies.
echo
echo "== stage =="
STAGE="$ROOT/build/deb/$SUITE/root"
ANVIL_SUITE="$SUITE" ANVIL_BUILD_DIR="$REPACK_BUILD" \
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
        /src/build/deb/$SUITE/root/usr/lib/anvil/anvil-core 2>/dev/null | \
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
Installed-Size: $(du -sk "$STAGE/usr" | awk '{print $1}')
Maintainer: Anvil IDE Authors <anvil@localhost>
Homepage: https://anvil.dev
Description: Fast, lightweight C++ IDE with a native core
 Anvil is a C++-first integrated development environment combining
 clangd-powered intelligence with a native C++ core for filesystem
 access, language-server management, and security policy.
 .
 This package is built for $(anvil_release_label "$SUITE") from binaries
 compiled on Ubuntu 20.04, because Astra 2.12 ships GCC 6.3 and cannot
 build the C++20 core itself.
CONTROL
install -m755 "$ROOT/packaging/debian/postinst" "$STAGE/DEBIAN/postinst"
install -m755 "$ROOT/packaging/debian/prerm" "$STAGE/DEBIAN/prerm"
install -m755 "$ROOT/packaging/debian/postrm" "$STAGE/DEBIAN/postrm"
chmod 0644 "$STAGE/usr/share/applications/anvil.desktop" \
           "$STAGE/usr/share/metainfo/dev.anvil.Anvil.metainfo.xml"

DEB="$DIST/anvil_${VERSION}_amd64.deb"
rm -f "$DEB"
dpkg-deb --build --root-owner-group "$STAGE" "$DEB"
"$ROOT/scripts/check-glibc-symbols.sh" "$SUITE" \
    "$STAGE/usr/bin/anvil" "$STAGE/usr/lib/anvil/anvil-core"
"$ROOT/scripts/write-checksums.sh" "$DIST"

echo
echo "Built: $DEB"
echo "Verify and smoke-test it inside the Astra userland with:"
echo "  scripts/smoke-deb.sh $DEB --suite astra"
