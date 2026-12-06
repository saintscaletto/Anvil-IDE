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

SUITE="${ANVIL_SUITE:-}"
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_suite)"
fi
if ! anvil_matrix_is_supported "$SUITE"; then
    echo "error: unsupported suite '$SUITE'" >&2
    exit 1
fi

VERSION="$("$ROOT/scripts/check-version.sh" --print)"
PRE="${ANVIL_PRERELEASE:-}"
DISPLAY_VERSION="${VERSION}${PRE:+~${PRE}}"
BUILD="${ANVIL_BUILD_DIR:-$ROOT/build/release}"
UI="$ROOT/apps/desktop/dist"
DIST="$ROOT/dist/$SUITE"
STAGE="$ROOT/build/tarball/$SUITE/anvil-${DISPLAY_VERSION}-${SUITE}-x86_64"
TARBALL="$DIST/anvil-${DISPLAY_VERSION}-${SUITE}-x86_64.tar.gz"

if [ ! -x "$BUILD/shell/anvil" ] || [ ! -x "$BUILD/core/anvil-core" ]; then
    echo "error: release binaries are missing; run scripts/build.sh release" >&2
    exit 1
fi
if [ ! -f "$UI/index.html" ]; then
    echo "error: UI bundle is missing; run npm run build in apps/desktop" >&2
    exit 1
fi

mkdir -p "$DIST"
rm -rf "$STAGE"
install -d "$STAGE/bin" "$STAGE/share/anvil/ui" "$STAGE/share/doc/anvil"

install -m755 "$BUILD/shell/anvil" "$STAGE/bin/anvil"
install -m755 "$BUILD/core/anvil-core" "$STAGE/bin/anvil-core"
strip --strip-unneeded "$STAGE/bin/anvil" "$STAGE/bin/anvil-core" 2>/dev/null || true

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

sha256sum "$TARBALL" | sed "s|$ROOT/||" >> "$DIST/SHA256SUMS.tarball"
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
