#!/usr/bin/env bash
# Build the tar.gz fallback for non-Debian distributions.
#
# The Debian packages are the supported path; this archive exists so a
# Debian/Fedora/Arch user can run Anvil without a distro package. It is built
# from the same release userland as the .deb, so it carries the same glibc
# floor and the same WebKitGTK variant.
#
# Layout (the shell resolves both paths relative to its own binary):
#   bin/anvil            GTK/WebKitGTK shell
#   bin/anvil-core       native core, sibling of the shell
#   share/anvil/ui/      packaged React/Monaco bundle
#   share/doc/anvil/     license, threat model, SBOM, docs
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_target)"
else
    SUITE="$(anvil_target_of "$SUITE" 2>/dev/null || printf '%s' "$SUITE")"
fi
if ! anvil_matrix_is_supported "$SUITE"; then
    echo "error: unsupported suite '$SUITE'" >&2
    exit 1
fi

VERSION="$("$ROOT/scripts/check-version.sh" --print)"
PRE="${ANVIL_PRERELEASE:-}"
DISPLAY_VERSION="${VERSION}${PRE:+~${PRE}}"
BUILD="${ANVIL_TARBALL_BUILD_DIR:-$ROOT/build/tarball/$SUITE}"
UI="$ROOT/apps/desktop/dist"
DIST="$ROOT/dist/$SUITE"
STAGE="$ROOT/build/tarball/$SUITE/anvil-${DISPLAY_VERSION}-${SUITE}-x86_64"
TARBALL="$DIST/anvil-${DISPLAY_VERSION}-${SUITE}-x86_64.tar.gz"

if [ ! -f "$UI/index.html" ]; then
    echo "error: UI bundle is missing; run npm run build in apps/desktop" >&2
    exit 1
fi

# The fallback cannot depend on the target distribution's spdlog soname, so it
# is built separately with spdlog compiled in. The .deb keeps the distro's
# shared library, which is what a package manager is for.
echo "== fallback build ($(anvil_release_label "$SUITE"), spdlog header-only) =="
ANVIL_TARGET="$SUITE" ANVIL_SKIP_UI=1 ANVIL_BUILD_DIR="$BUILD" \
    ANVIL_EXTRA_CMAKE_ARGS="-DANVIL_SPDLOG_HEADER_ONLY=ON" \
    "$ROOT/scripts/build.sh" release

if [ ! -x "$BUILD/shell/anvil" ] || [ ! -x "$BUILD/core/anvil-core" ] ||
   [ ! -x "$BUILD/core/anvil-git-credential" ]; then
    echo "error: fallback binaries are missing after the build" >&2
    exit 1
fi

# A fallback that still needs libspdlog would fail on Debian 12, whose soname
# is libspdlog.so.1.10. Assert the dependency is gone instead of trusting it;
# the tool is required, so a missing objdump fails the build instead of
# silently skipping the check.
command -v objdump >/dev/null 2>&1 || {
    echo "error: objdump is required to verify the fallback's dependencies" >&2
    exit 1
}
NEEDED="$(objdump -p "$BUILD/shell/anvil" "$BUILD/core/anvil-core")" || {
    echo "error: objdump could not read the fallback binaries" >&2
    exit 1
}
if printf '%s\n' "$NEEDED" | grep -q 'libspdlog'; then
    echo "error: fallback binaries still require libspdlog; set ANVIL_SPDLOG_HEADER_ONLY=ON" >&2
    exit 1
fi

mkdir -p "$DIST"
rm -rf "$STAGE"
install -d "$STAGE/bin" "$STAGE/share/anvil/ui" "$STAGE/share/doc/anvil"

install -m755 "$BUILD/shell/anvil" "$STAGE/bin/anvil"
install -m755 "$BUILD/core/anvil-core" "$STAGE/bin/anvil-core"
install -m755 "$BUILD/core/anvil-git-credential" "$STAGE/bin/anvil-git-credential"
strip --strip-unneeded "$STAGE/bin/anvil" "$STAGE/bin/anvil-core" \
    "$STAGE/bin/anvil-git-credential" 2>/dev/null || true

cp -a "$UI/." "$STAGE/share/anvil/ui/"
chmod -R u=rwX,go=rX "$STAGE/share/anvil/ui"

install -m644 "$ROOT/LICENSE" "$STAGE/share/doc/anvil/LICENSE"
install -m644 "$ROOT/README.md" "$STAGE/share/doc/anvil/README.md"
install -m644 "$ROOT/docs/ARCHITECTURE.md" "$STAGE/share/doc/anvil/ARCHITECTURE.md"
install -m644 "$ROOT/docs/security/threat-model.md" "$STAGE/share/doc/anvil/threat-model.md"
if [ -f "$DIST/sbom.json" ]; then
    install -m644 "$DIST/sbom.json" "$STAGE/share/doc/anvil/sbom.json"
fi

cat > "$STAGE/README-FIRST.txt" <<EOF
Anvil IDE ${DISPLAY_VERSION} for $(anvil_release_label "$SUITE")
================================================================

This archive is the fallback for distributions without a native package.
The supported, tested path is the .deb built for each Ubuntu LTS release.

Run:
  bin/anvil /path/to/your/project

Requirements (runtime):
  - GTK 3 and WebKitGTK $(anvil_webkit_api "$SUITE") (webkit2gtk-4.1, or 4.0 on 20.04)
  - glibc >= $(anvil_glibc_floor "$SUITE")
  - bubblewrap and clangd for C/C++ intelligence; without them the IDE opens
    and edits files, and reports the reason language intelligence is off.

The shell finds anvil-core next to itself and the UI in share/anvil/ui, so the
directory can be unpacked anywhere. Do not move bin/anvil out of the tree.

Anvil has no telemetry and loads no remote content.
EOF

# Deterministic archive: sorted names, fixed owner and timestamp.
tar --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@${SOURCE_DATE_EPOCH:-1765000000}" \
    -C "$(dirname "$STAGE")" -czf "$TARBALL" "$(basename "$STAGE")"

# One checksum file per release directory, regenerated from whatever artifacts
# exist. Appending would keep hashes of previous builds, and a stale hash file
# is worse than none: it invites a user to "verify" against the wrong value.
rm -f "$DIST/SHA256SUMS.tarball"
"$ROOT/scripts/write-checksums.sh" "$DIST"
echo "tarball: $TARBALL ($(du -h "$TARBALL" | cut -f1))"

# The archive itself must run: unpack it somewhere else and check the binaries.
CHECK="$(mktemp -d /tmp/anvil-tarball-XXXXXX)"
trap 'rm -rf "$CHECK"' EXIT
tar -xzf "$TARBALL" -C "$CHECK"
UNPACKED="$CHECK/$(basename "$STAGE")"
"$UNPACKED/bin/anvil" --version | grep -q "^anvil ${DISPLAY_VERSION%%~*}$" ||
    { echo "error: tarball shell does not run" >&2; exit 1; }
"$UNPACKED/bin/anvil-core" --version | grep -q "^anvil-core ${DISPLAY_VERSION%%~*}" ||
    { echo "error: tarball core does not run" >&2; exit 1; }
"$ROOT/scripts/check-glibc-symbols.sh" "$SUITE" \
    "$UNPACKED/bin/anvil" "$UNPACKED/bin/anvil-core"
echo "PASS: $TARBALL"
