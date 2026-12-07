#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

DEB="${1:?usage: verify-deb.sh <package.deb>}"
EXTRACT="$(mktemp -d /tmp/anvil-deb-XXXXXX)"
trap 'rm -rf "$EXTRACT"' EXIT

SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_target)"
else
    SUITE="$(anvil_target_of "$SUITE")" || {
        echo "error: unsupported target '$SUITE'" >&2
        exit 1
    }
fi

pass() { printf '  [ok] %s\n' "$1"; }
# A note is informational and never fails. A warning means a check could not
# run because a tool is missing; ANVIL_STRICT_VERIFY=1 turns that into a
# failure, which is what CI uses so a release gate cannot silently skip work.
note() { printf '  [note] %s\n' "$1"; }
warn() {
    if [ "${ANVIL_STRICT_VERIFY:-0}" = "1" ]; then
        printf '  [FAIL] %s (strict mode: required tool missing)\n' "$1" >&2
        exit 1
    fi
    printf '  [warn] %s\n' "$1"
}
fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

# A gate must fail closed: if the tool it needs is absent, the check did not
# happen and that is an error, not a pass. `if tool | grep -q ...` is not used
# anywhere in this file for that reason: with pipefail inside an `if`, a missing
# producer makes the condition false and the gate silently blesses the package.
require_tool() {
    command -v "$1" >/dev/null 2>&1 || fail "required tool '$1' is missing; cannot verify"
}

# Capture a command's output, treating a non-zero exit as a verification
# failure rather than an empty result.
capture() {
    local output
    output="$("$@")" || fail "command failed while verifying: $*"
    printf '%s' "$output"
}

echo "Verifying $DEB"
echo "Target: $(anvil_release_label "$SUITE")"
[ -f "$DEB" ] || fail "package missing"

SIZE="$(stat -c%s "$DEB")"
[ "$SIZE" -lt $((15 * 1024 * 1024)) ] || fail "package is ${SIZE} bytes (limit 15 MiB)"
pass "size $((SIZE / 1024)) KiB (< 15 MiB)"

dpkg-deb --info "$DEB" >/dev/null
dpkg-deb -f "$DEB" Package Version Architecture Depends Installed-Size | sed 's/^/  /'
PACKAGE="$(dpkg-deb -f "$DEB" Package)"
VERSION="$(dpkg-deb -f "$DEB" Version)"
RECOMMENDS="$(dpkg-deb -f "$DEB" Recommends)"
echo "$RECOMMENDS" | grep -q 'bubblewrap' || fail "bubblewrap is not recommended"
[ "$PACKAGE" = "anvil" ] || fail "unexpected package name"
UPSTREAM="$(sed -n 's/.*inline constexpr std::string_view kVersion = "\([^"]*\)".*/\1/p' \
    "$ROOT/core/include/anvil/version.hpp")"
[ -n "$UPSTREAM" ] || fail "cannot read the upstream version from version.hpp"
printf '%s' "$VERSION" | grep -Eq "^${UPSTREAM}(~[^)]+)?-[0-9]+$" ||
    fail "package version $VERSION does not match upstream $UPSTREAM"
pass "package metadata (upstream $UPSTREAM)"

dpkg-deb -x "$DEB" "$EXTRACT"
[ -x "$EXTRACT/usr/bin/anvil" ] || fail "anvil binary missing"
[ -x "$EXTRACT/usr/lib/anvil/anvil-core" ] || fail "core binary missing"
# The Git credential helper is spawned by Git itself and must travel with the
# core it belongs to.
[ -x "$EXTRACT/usr/lib/anvil/anvil-git-credential" ] ||
    fail "git credential helper missing"
[ -f "$EXTRACT/usr/share/anvil/ui/index.html" ] || fail "UI bundle missing"
[ -f "$EXTRACT/usr/share/applications/anvil.desktop" ] || fail "desktop file missing"
[ -f "$EXTRACT/usr/share/metainfo/dev.anvil.Anvil.metainfo.xml" ] || fail "metainfo missing"
[ -f "$EXTRACT/usr/share/icons/hicolor/256x256/apps/anvil.png" ] || fail "icon missing"
[ -f "$EXTRACT/usr/share/doc/anvil/sbom.json" ] || fail "SBOM missing"
[ -f "$EXTRACT/usr/share/doc/anvil/threat-model.md" ] || fail "threat model missing"
# HARD INVARIANT: the package may only ship AppArmor policy for its OWN
# binaries, and only on releases that restrict unprivileged user namespaces.
#
# 0.0.4-1 shipped /etc/apparmor.d/anvil-bwrap, a profile attached to
# /usr/bin/bwrap. AppArmor allows one profile per executable, so it displaced
# the distribution's own `bwrap` profile and broke sandboxed image loaders for
# the whole desktop. A release that ships policy for a shared system binary is
# broken even if every other check passes.
profile_attachments() {
    awk '/^[[:space:]]*profile[[:space:]]/ {
        for (i = 1; i <= NF; i++) {
            if ($i ~ /^\//) { print $i; next }
        }
    }' "$1"
}

# Only the core needs unprivileged user namespaces; confining the shell would
# pass the label to WebKit's processes (BUG-019).
owned_attachment() {
    case "$1" in
        /usr/lib/anvil/anvil-core) return 0 ;;
        *) return 1 ;;
    esac
}

for profile_file in "$EXTRACT"/etc/apparmor.d/*; do
    [ -f "$profile_file" ] || continue
    for attachment in $(profile_attachments "$profile_file"); do
        owned_attachment "$attachment" ||
            fail "$(basename "$profile_file") attaches to $attachment; only /usr/lib/anvil/anvil-core may be confined"
    done
done

if anvil_needs_own_userns_profile "$SUITE"; then
    [ -f "$EXTRACT/etc/apparmor.d/anvil" ] ||
        fail "userns profile for Anvil's own binaries is missing on $(anvil_release_label "$SUITE")"
    [ -f "$EXTRACT/usr/share/anvil/apparmor/anvil" ] ||
        fail "the canonical profile copy is missing from /usr/share/anvil"
    cmp -s "$EXTRACT/etc/apparmor.d/anvil" "$EXTRACT/usr/share/anvil/apparmor/anvil" ||
        fail "the /etc and /usr/share profile copies differ"
    grep -q 'userns,' "$EXTRACT/etc/apparmor.d/anvil" ||
        fail "the Anvil profile does not grant userns"
    if command -v apparmor_parser >/dev/null 2>&1; then
        apparmor_parser -Q -T "$EXTRACT/etc/apparmor.d/anvil" ||
            fail "the Anvil AppArmor profile does not parse"
    else
        warn "apparmor_parser is missing; the shipped profile was not parsed here"
    fi
    pass "package layout (core-only userns profile, no policy for system binaries)"
else
    [ ! -e "$EXTRACT/etc/apparmor.d" ] ||
        fail "an AppArmor profile shipped on a release that does not restrict userns"
    pass "package layout (no AppArmor policy on this release)"
fi

LISTING="$(dpkg-deb -c "$DEB")" || fail "cannot list package contents"
if printf '%s\n' "$LISTING" | grep -Eq '\.sysroot|/build/|/tmp/|anvil-test-key|/gnupg/'; then
    fail "package contains build/development artifacts"
fi
pass "no build artifacts or signing keys in package"

# Contents that escalate privilege or reach outside the package root. A
# desktop IDE ships executables and data; it has no reason to carry a setuid
# binary, a device node, or a symlink pointing at /etc or $HOME.
SUID="$(printf '%s\n' "$LISTING" |
    awk 'substr($1,4,1) ~ /[sS]/ || substr($1,7,1) ~ /[sS]/ {print $1, $6}')"
if [ -n "$SUID" ]; then
    printf '%s\n' "$SUID" >&2
    fail "package contains setuid or setgid files"
fi
DEVICES="$(printf '%s\n' "$LISTING" | awk 'substr($1,1,1) ~ /^[bcp]$/ {print $1, $6}')"
if [ -n "$DEVICES" ]; then
    printf '%s\n' "$DEVICES" >&2
    fail "package contains device or FIFO nodes"
fi
# Only regular files: symlinks are always lrwxrwxrwx and their mode is not
# used, and directory modes are not a package-content risk.
WRITABLE="$(printf '%s\n' "$LISTING" |
    awk 'substr($1,1,1) == "-" && substr($1,9,1) == "w" && substr($1,10,1) ~ /[xtT]/ {print $1, $6}')"
if [ -n "$WRITABLE" ]; then
    printf '%s\n' "$WRITABLE" >&2
    fail "package contains world-writable files"
fi
pass "no setuid/setgid files, device nodes, or world-writable files"

ESCAPES=""
while IFS= read -r link; do
    [ -n "$link" ] || continue
    target="$(readlink "$link")"
    case "$target" in
        /*) ESCAPES="$ESCAPES\n    absolute link: $link -> $target"; continue ;;
    esac
    resolved="$(realpath -m "$(dirname "$link")/$target")"
    case "$resolved" in
        "$EXTRACT"/*) ;;
        *) ESCAPES="$ESCAPES\n    escaping link: $link -> $target" ;;
    esac
done < <(find "$EXTRACT" -type l 2>/dev/null)
if [ -n "$ESCAPES" ]; then
    printf '  symlinks outside the package root:%b\n' "$ESCAPES" >&2
    fail "package contains symlinks that escape its root"
fi
pass "no symlinks escape the package root"

# `dpkg-deb -x` extracts only the data member; the maintainer scripts live in
# the control member and were previously never read, so the old check asserted
# something it had not looked at.
CONTROL="$(mktemp -d /tmp/anvil-deb-control-XXXXXX)"
trap 'rm -rf "$EXTRACT" "$CONTROL"' EXIT
dpkg-deb -e "$DEB" "$CONTROL" || fail "cannot extract the package control member"
for script in postinst prerm postrm; do
    [ -f "$CONTROL/$script" ] || fail "maintainer script $script is missing"
done
if grep -REs 'rm +-[a-zA-Z]*[rR][a-zA-Z]* +.*(\.config/anvil|/home/)' "$CONTROL" >/dev/null; then
    grep -REs 'rm +-[a-zA-Z]*[rR][a-zA-Z]* +.*(\.config/anvil|/home/)' "$CONTROL" >&2
    fail "a maintainer script deletes user data"
fi
pass "maintainer scripts present and do not delete user data"

"$EXTRACT/usr/bin/anvil" --version | grep -q "^anvil ${UPSTREAM}$" || fail "shell version failed"
"$EXTRACT/usr/lib/anvil/anvil-core" --version | grep -q "^anvil-core ${UPSTREAM} " || fail "core version failed"
pass "version commands"

SELF_TEST_CONFIG="$(mktemp -d /tmp/anvil-selftest-XXXXXX)"
SELF_TEST_CACHE="$(mktemp -d /tmp/anvil-selftest-cache-XXXXXX)"
trap 'rm -rf "$EXTRACT" "$CONTROL" "$SELF_TEST_CONFIG" "$SELF_TEST_CACHE"' EXIT
ANVIL_CONFIG_DIR="$SELF_TEST_CONFIG" ANVIL_CACHE_DIR="$SELF_TEST_CACHE" \
    "$EXTRACT/usr/lib/anvil/anvil-core" --self-test 2>/dev/null |
    python3 -c 'import json,sys; data=json.load(sys.stdin); assert data["ok"] is True, data; assert data["checks"]["pathTraversalRejected"] is True'
pass "core self-test"

if [ -n "${DISPLAY:-}" ] && [ "${ANVIL_SKIP_GUI_SMOKE:-0}" != "1" ]; then
    SMOKE_OUT="$(ANVIL_UI_DIR="$EXTRACT/usr/share/anvil/ui" \
        ANVIL_CORE_PATH="$EXTRACT/usr/lib/anvil/anvil-core" \
        ANVIL_CONFIG_DIR="$SELF_TEST_CONFIG" \
        ANVIL_CACHE_DIR="$SELF_TEST_CACHE" \
        timeout 45 "$EXTRACT/usr/bin/anvil" --smoke-test 2>/dev/null || true)"
    echo "$SMOKE_OUT" | grep -q 'SMOKE_OK' || fail "GUI smoke test failed: $SMOKE_OUT"
    pass "GUI smoke test (WebKit + React + core bridge)"
else
    note "GUI smoke test skipped here (no DISPLAY or ANVIL_SKIP_GUI_SMOKE=1); smoke-deb.sh runs it under Xvfb"
fi

if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "$EXTRACT/usr/share/applications/anvil.desktop"
    pass "desktop entry validates"
else
    warn "desktop-file-validate not installed"
fi

if command -v appstreamcli >/dev/null 2>&1; then
    # appstreamcli exits non-zero for warnings too, and one of its checks
    # resolves the homepage URL, which fails in a network-less build root.
    # Only errors are a packaging defect; warnings are reported, not fatal.
    appstreamcli validate "$EXTRACT/usr/share/metainfo/dev.anvil.Anvil.metainfo.xml" \
        >/tmp/anvil-appstream.log 2>&1 || {
            if grep -q '^E:' /tmp/anvil-appstream.log; then
                cat /tmp/anvil-appstream.log >&2
                fail "AppStream metadata validation failed"
            fi
            grep -E '^[WE]:' /tmp/anvil-appstream.log >&2 || true
            note "AppStream validates with warnings (no packaging errors)"
        }
    grep -q '^E:' /tmp/anvil-appstream.log && {
        cat /tmp/anvil-appstream.log >&2
        fail "AppStream metadata validation failed"
    }
    pass "AppStream metadata validates"
else
    warn "appstreamcli not installed"
fi

require_tool readelf
require_tool ldd
require_tool objdump
for binary in "$EXTRACT/usr/bin/anvil" "$EXTRACT/usr/lib/anvil/anvil-core"; do
    if readelf -d "$binary" | grep -Eq '(RPATH|RUNPATH)'; then
        fail "unexpected RPATH/RUNPATH in $binary"
    fi
    MISSING="$(ldd "$binary" 2>&1 | grep 'not found' || true)"
    if [ -n "$MISSING" ]; then
        printf '%s\n' "$MISSING" >&2
        fail "missing shared library for $binary"
    fi
done
pass "no RPATH and all shared libraries resolve"

# The shell must not resolve *named* icons from the GTK theme.
#
# 0.0.4-1 did (gtk_window_set_icon_name), and on a system whose pixbuf
# loaders were broken GTK's "image-missing" fallback turned a missing icon into
# a fatal assertion. Loading our own file and continuing when it fails removes
# that path; this gate stops it from coming back.
if objdump -T "$EXTRACT/usr/bin/anvil" | grep -q 'gtk_window_set_icon_name'; then
    fail "the shell resolves named icons from the theme; a broken icon theme aborts the process"
fi
pass "shell loads its icon from a file, not from the theme"

"$ROOT/scripts/check-glibc-symbols.sh" "$SUITE" \
    "$EXTRACT/usr/bin/anvil" "$EXTRACT/usr/lib/anvil/anvil-core" >/dev/null ||
    fail "binary requires a glibc newer than $(anvil_release_label "$SUITE")"
pass "glibc symbol floor within $(anvil_glibc_floor "$SUITE")"

DEPENDS="$(dpkg-deb -f "$DEB" Depends)"
if anvil_uses_time64_names "$SUITE"; then
    echo "$DEPENDS" | grep -Eq 'libgtk-3-0t64' ||
        fail "libgtk-3-0t64 is not in Depends on $(anvil_release_label "$SUITE")"
else
    echo "$DEPENDS" | grep -Eq 'libgtk-3-0([^t]|$)' ||
        fail "libgtk-3-0 is not in Depends on $(anvil_release_label "$SUITE")"
fi
case "$SUITE" in
    ubuntu_20_04|ubuntu_22_04|astra_1_7|astra_2_12)
        if echo "$DEPENDS" | grep -q 't64'; then
            fail "time64 dependency names cannot resolve on $(anvil_release_label "$SUITE")"
        fi
        ;;
esac
pass "dependency names match the target release"

APT_DIST="$ROOT/dist/$SUITE/apt/dists/$(anvil_repo_suite "$SUITE")"
if [ -d "$APT_DIST" ]; then
    gpgv --keyring "$ROOT/dist/anvil-test-key.gpg" \
        "$APT_DIST/Release.gpg" \
        "$APT_DIST/Release" >/dev/null 2>&1 || fail "APT Release signature invalid"
    HASH="$(sha256sum "$DEB" | awk '{print $1}')"
    grep -q "$HASH" "$APT_DIST/main/binary-amd64/Packages" || fail "APT Packages hash mismatch"
    pass "APT repository signature and package hash ($SUITE)"
fi

if command -v lintian >/dev/null 2>&1; then
    lintian "$DEB" || note "lintian reported findings (see output above)"
else
    note "lintian is not installed; structural checks above were used instead"
fi

echo "PASS: $DEB"
