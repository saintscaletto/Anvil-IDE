#!/usr/bin/env bash
# Build one Anvil Debian package for the target this userland is.
#
# Every supported target gets its own package, assembled inside that target,
# so dpkg-shlibdeps records the dependency names that release really uses
# (libgtk-3-0 on 20.04/22.04, libgtk-3-0t64 on 24.04+, libspdlog1 vs
# libspdlog1.12-fmt9) and no binary needs a newer glibc than the target has.
# `scripts/build-distro-matrix.sh` drives this once per release.
#
# Artifacts (per target, so builds never overwrite each other):
#   dist/ubuntu_24_04/anvil_<version>_ubuntu_24_04_amd64.deb
#   dist/ubuntu_24_04/sbom.json
#   dist/ubuntu_24_04/apt/          signed local APT repository for that suite
#   dist/ubuntu_24_04/SHA256SUMS
#
# Set ANVIL_PRERELEASE=pre4 to produce 0.0.3~pre4-1, which apt sorts before
# the final package.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

UPSTREAM="$("$ROOT/scripts/check-version.sh" --print)"
PRE="${ANVIL_PRERELEASE:-}"
# The prerelease suffix becomes part of the Debian version, the artifact file
# name and the control file. Debian allows [A-Za-z0-9.+~]; anything else (a
# slash, a space, a newline) would either corrupt metadata or escape the path.
if [ -n "$PRE" ] && ! printf '%s' "$PRE" | grep -Eq '^[A-Za-z0-9][A-Za-z0-9.+~]*$'; then
    echo "error: ANVIL_PRERELEASE='$PRE' is not a valid Debian version suffix" >&2
    echo "Allowed: letters, digits, '.', '+', '~'; it must not start with punctuation." >&2
    exit 1
fi
ARCH="amd64"

SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_target)"
else
    SUITE="$(anvil_target_of "$SUITE")" || {
        echo "error: unsupported target '$SUITE'" >&2
        exit 1
    }
fi
if ! anvil_matrix_is_supported "$SUITE"; then
    echo "error: '$SUITE' is not a native build target; use scripts/build-astra.sh" >&2
    exit 1
fi
VERSION="${UPSTREAM}${PRE:+~${PRE}}-$(anvil_package_revision)"

# The package must be assembled in the userland it targets. Building a 20.04
# package on 26.04 would record 26.04 dependencies and a 2.43 glibc floor.
HOST_SUITE="$(anvil_host_target || true)"
if [ -n "$HOST_SUITE" ] && [ "$HOST_SUITE" != "$SUITE" ]; then
    echo "error: target $SUITE but this userland is $HOST_SUITE." >&2
    echo "Packages are built inside their target release; use scripts/build-distro-matrix.sh." >&2
    exit 1
fi

# The demo key must never sign a published repository. If the caller asks for
# a publishable build, refuse unless a real key is configured explicitly.
if [ "${ANVIL_PUBLISH:-0}" = "1" ]; then
    echo "error: ANVIL_PUBLISH=1 is not supported by this script." >&2
    echo "It generates a demonstration signing key; a public release needs a" >&2
    echo "production key, a separate signing step, and an owner decision." >&2
    exit 1
fi

DIST="$ROOT/dist/$SUITE"
BUILD="${ANVIL_BUILD_DIR:-$ROOT/build/release}"
STAGE="$ROOT/build/deb/$SUITE/root"
DEB="$DIST/$(anvil_package_filename "$SUITE" "$VERSION")"
REPO="$DIST/apt"
# The APT archive layout is keyed by the distribution's own suite name.
REPO_SUITE="$(anvil_repo_suite "$SUITE")"
GNUPG="$ROOT/dist/gnupg"

mkdir -p "$DIST"

echo "== target =="
anvil_release_label "$SUITE"
echo "package version: $VERSION (upstream $UPSTREAM)"
echo "webkit api: $(anvil_webkit_api "$SUITE")"
echo "glibc floor: $(anvil_glibc_floor "$SUITE")"

echo "== tests =="
ANVIL_TARGET="$SUITE" "$ROOT/scripts/test.sh"

echo "== release build =="
ANVIL_TARGET="$SUITE" ANVIL_BUILD_DIR="$BUILD" "$ROOT/scripts/build.sh" release

echo "== stage =="
ANVIL_TARGET="$SUITE" ANVIL_BUILD_DIR="$BUILD" "$ROOT/scripts/stage-deb.sh" "$STAGE"
"$ROOT/scripts/gen-sbom.py" "$STAGE" "$DIST/sbom.json"
install -Dm644 "$DIST/sbom.json" "$STAGE/usr/share/doc/anvil/sbom.json"

echo "== dependencies =="
DEPWORK="$ROOT/build/deb/$SUITE/depwork"
rm -rf "$DEPWORK"
mkdir -p "$DEPWORK/debian"
cat > "$DEPWORK/debian/control" <<'CONTROL'
Source: anvil
Section: devel
Priority: optional
Maintainer: Anvil IDE Authors <anvil@localhost>
Package: anvil
Architecture: amd64
Description: dependency probe
CONTROL
DEPS="$(cd "$DEPWORK" && dpkg-shlibdeps -O \
    "$STAGE/usr/bin/anvil" \
    "$STAGE/usr/lib/anvil/anvil-core" \
    "$STAGE/usr/lib/anvil/anvil-git-credential" 2>/dev/null |
    sed -n 's/^shlibs:Depends=//p')"
if [ -z "$DEPS" ]; then
    # A missing dependency list is a packaging bug, not something to paper
    # over: apt would install a package whose libraries are not guaranteed.
    echo "error: dpkg-shlibdeps produced no dependency list for $(anvil_release_label "$SUITE")." >&2
    echo "Install dpkg-dev in the build userland; refusing to guess dependency names." >&2
    exit 1
fi
INSTALLED_SIZE="$(du -sk "$STAGE/usr" | awk '{print $1}')"

mkdir -p "$STAGE/DEBIAN"
# libsecret is loaded with dlopen, so it is Suggests rather than Depends: without
# it the keyring credential mode is refused and Git's own helper still works.
cat > "$STAGE/DEBIAN/control" <<CONTROL
Package: anvil
Version: $VERSION
Section: devel
Priority: optional
Architecture: $ARCH
Depends: $DEPS
Recommends: bubblewrap, clangd-18 | clangd, gdb | lldb, git, cmake, ninja-build
Suggests: clangd, rust-analyzer, python3-pylsp, libsecret-1-0
Installed-Size: $INSTALLED_SIZE
Maintainer: Anvil IDE Authors <anvil@localhost>
Homepage: https://anvil.dev
Description: Fast, lightweight C++ IDE with a native core
 Anvil is a C++-first integrated development environment combining
 clangd-powered intelligence with a native C++ core for filesystem
 access, language-server management, and security policy.
 .
 The editor UI is built with React and Monaco inside the system
 WebKitGTK view. Language servers run in a bubblewrap sandbox with
 seccomp, without network access and with a read-only workspace.
 .
 This package is built for $(anvil_release_label "$SUITE") and depends on
 that release's library names. Build, debug, terminal, plugins, and AI are
 scheduled for later phases.
CONTROL

install -m755 "$ROOT/packaging/debian/postinst" "$STAGE/DEBIAN/postinst"
install -m755 "$ROOT/packaging/debian/prerm" "$STAGE/DEBIAN/prerm"
install -m755 "$ROOT/packaging/debian/postrm" "$STAGE/DEBIAN/postrm"

# The AppArmor profile for Anvil's own binaries is a conffile, so an
# administrator's edits survive an upgrade. Nothing else lives under /etc.
if [ -f "$STAGE/etc/apparmor.d/anvil" ]; then
    printf '/etc/apparmor.d/anvil\n' > "$STAGE/DEBIAN/conffiles"
fi
if [ -e "$STAGE/etc/apparmor.d/anvil-bwrap" ]; then
    echo "error: staged tree still contains the removed bwrap profile" >&2
    exit 1
fi

# Ensure metadata files were not accidentally made executable.
chmod 0644 "$STAGE/usr/share/applications/anvil.desktop" \
           "$STAGE/usr/share/metainfo/dev.anvil.Anvil.metainfo.xml" \
           "$STAGE/usr/share/doc/anvil/copyright"

rm -f "$DEB"
# -Zxz: dpkg 1.18 (Astra) and 1.19 (Ubuntu 20.04) cannot read the
# zstd members this host would produce by default.
dpkg-deb --build -Zxz --root-owner-group "$STAGE" "$DEB"

echo "== package =="
dpkg-deb --info "$DEB"
ls -lh "$DEB"

echo "== glibc floor =="
"$ROOT/scripts/check-glibc-symbols.sh" "$SUITE" \
    "$STAGE/usr/bin/anvil" "$STAGE/usr/lib/anvil/anvil-core" \
    "$STAGE/usr/lib/anvil/anvil-git-credential"

echo "== apt repository ($SUITE) =="
rm -rf "$REPO/pool" "$REPO/dists"
mkdir -p "$REPO/pool/main/a/anvil" "$REPO/dists/$REPO_SUITE/main/binary-amd64"
cp "$DEB" "$REPO/pool/main/a/anvil/"
(
    cd "$REPO"
    dpkg-scanpackages --multiversion pool/main/a/anvil \
        > "dists/$REPO_SUITE/main/binary-amd64/Packages"
    gzip -9 -kf "dists/$REPO_SUITE/main/binary-amd64/Packages"
    apt-ftparchive \
        -o APT::FTPArchive::Release::Origin="Anvil" \
        -o APT::FTPArchive::Release::Label="Anvil IDE" \
        -o APT::FTPArchive::Release::Suite="$REPO_SUITE" \
        -o APT::FTPArchive::Release::Codename="$REPO_SUITE" \
        -o APT::FTPArchive::Release::Architectures="amd64" \
        -o APT::FTPArchive::Release::Components="main" \
        release "dists/$REPO_SUITE" > "dists/$REPO_SUITE/Release"
)

mkdir -p "$GNUPG"
chmod 0700 "$GNUPG"
if ! GNUPGHOME="$GNUPG" gpg --batch --list-secret-keys --with-colons 2>/dev/null | grep -q '^sec'; then
    echo "generating a demonstration repository signing key"
    GNUPGHOME="$GNUPG" gpg --batch --pinentry-mode loopback --passphrase '' \
        --quick-generate-key "Anvil Test Signing Key <anvil-test@localhost>" ed25519 sign 2y
fi

GNUPGHOME="$GNUPG" gpg --batch --yes --armor --detach-sign \
    -o "$REPO/dists/$REPO_SUITE/Release.gpg" "$REPO/dists/$REPO_SUITE/Release"
GNUPGHOME="$GNUPG" gpg --batch --yes --clearsign \
    -o "$REPO/dists/$REPO_SUITE/InRelease" "$REPO/dists/$SUITE/Release"
if [ ! -f "$ROOT/dist/anvil-test-key.asc" ]; then
    GNUPGHOME="$GNUPG" gpg --armor --export \
        "Anvil Test Signing Key" > "$ROOT/dist/anvil-test-key.asc"
    GNUPGHOME="$GNUPG" gpg --export > "$ROOT/dist/anvil-test-key.gpg"
fi

GNUPGHOME="$GNUPG" gpg --batch --verify \
    "$REPO/dists/$REPO_SUITE/Release.gpg" "$REPO/dists/$REPO_SUITE/Release"
GNUPGHOME="$GNUPG" gpg --batch --verify "$REPO/dists/$REPO_SUITE/InRelease"
gpgv --keyring "$ROOT/dist/anvil-test-key.gpg" \
    "$REPO/dists/$REPO_SUITE/Release.gpg" "$REPO/dists/$REPO_SUITE/Release"

"$ROOT/scripts/write-checksums.sh" "$DIST"

echo "== verify =="
# verify-deb is the structural gate (metadata, layout, glibc, dependencies,
# signing). The GUI is exercised by smoke-deb.sh under its own Xvfb, so this
# stage must not depend on the caller's DISPLAY.
# Strict by default for a release: a capability that could not be checked is a
# failure, not a note in a log nobody reads. GUI smoke is excluded because
# smoke-deb.sh runs it separately under its own Xvfb.
ANVIL_TARGET="$SUITE" ANVIL_SKIP_GUI_SMOKE=1 ANVIL_STRICT_VERIFY="${ANVIL_STRICT_VERIFY:-1}" \
    "$ROOT/scripts/verify-deb.sh" "$DEB"

cat <<SUMMARY

Built for $(anvil_release_label "$SUITE"):
  $DEB
  $DIST/sbom.json
  $REPO
  $DIST/SHA256SUMS

The repository signing key is a demonstration key and must not be used for
public distribution. Debian signs repository metadata; individual .deb files
are verified through the Release/Packages hashes.

Install on $(anvil_release_label "$SUITE"):
  sudo apt install ./dist/$SUITE/anvil_${VERSION}_${ARCH}.deb
SUMMARY
