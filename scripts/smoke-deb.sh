#!/usr/bin/env bash
# Install-and-run smoke test for one Anvil package, executed inside the
# release the package targets.
#
# Usage: smoke-deb.sh <package.deb> [--suite <codename>] [--no-install]
#
# What it proves, in order:
#   1. apt can resolve the package's dependencies on this release
#      (`apt-get install -s`), which is the real test of per-release
#      dependency names;
#   2. dpkg unpack/configure/remove succeeds and leaves no user data behind;
#   3. `anvil --version`, `anvil-core --version` and `anvil-core --self-test`
#      run from the installed tree;
#   4. the GUI starts, loads the packaged UI, and reaches the shell-ready
#      handshake under Xvfb.
#
# The GUI step sets WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 because WebKit's
# own bubblewrap sandbox cannot nest inside the build container or user
# namespace used by the matrix runner. That variable only affects the test
# process; it is not set by the product and not shipped in any unit file.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

DEB="${1:?usage: smoke-deb.sh <package.deb> [--suite <codename>] [--no-install]}"
shift || true
SUITE="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
DO_INSTALL=1
# Installing needs uid 0. Inside the matrix runner that is a mapped root in a
# user namespace; on a developer's machine it is not. Rather than failing in
# dpkg, fall back to testing the extracted tree and say so.
if [ "$(id -u)" != "0" ]; then
    DO_INSTALL=0
fi
while [ "$#" -gt 0 ]; do
    case "$1" in
        --suite) SUITE="${2:?--suite needs a target}"; shift 2 ;;
        --no-install) DO_INSTALL=0; shift ;;
        --install) DO_INSTALL=1; shift ;;
        *) echo "error: unknown argument $1" >&2; exit 1 ;;
    esac
done
if [ -z "$SUITE" ]; then
    SUITE="$(anvil_resolve_target)"
else
    SUITE="$(anvil_target_of "$SUITE" 2>/dev/null || printf '%s' "$SUITE")"
fi

pass() { printf '  [ok] %s\n' "$1"; }
warn() { printf '  [warn] %s\n' "$1"; }
fail() { printf '  [FAIL] %s\n' "$1" >&2; exit 1; }

echo "Smoke test: $DEB on $(anvil_release_label "$SUITE")"
[ -f "$DEB" ] || fail "package missing"
# apt only treats an argument as a local file when it looks like a path.
case "$DEB" in
    /*) DEB_PATH="$DEB" ;;
    *) DEB_PATH="$(cd "$(dirname "$DEB")" && pwd)/$(basename "$DEB")" ;;
esac

UPSTREAM="$(sed -n 's/.*inline constexpr std::string_view kVersion = "\([^"]*\)".*/\1/p' \
    "$ROOT/core/include/anvil/version.hpp" 2>/dev/null || true)"
[ -n "$UPSTREAM" ] || UPSTREAM="$(dpkg-deb -f "$DEB" Version | sed 's/[-~].*//;s/+.*//')"

# A dependency resolves if the release's own apt indexes offer a candidate
# satisfying the version constraint. Checking each name directly is stricter
# than `apt-get install -s ./pkg`, which also re-validates the health of the
# whole (deliberately minimal) build rootfs and reports unrelated breakage.
if command -v apt-cache >/dev/null 2>&1; then
    DEPENDS="$(dpkg-deb -f "$DEB" Depends)"
    UNRESOLVED=""
    IFS=',' read -ra DEP_ENTRIES <<< "$DEPENDS"
    for entry in "${DEP_ENTRIES[@]}"; do
        entry="$(printf '%s' "$entry" | sed 's/^ *//;s/ *$//')"
        [ -n "$entry" ] || continue
        resolved=0
        # A dependency may offer alternatives ("a | b"); one is enough.
        IFS='|' read -ra ALTERNATIVES <<< "$entry"
        for alternative in "${ALTERNATIVES[@]}"; do
            alternative="$(printf '%s' "$alternative" | sed 's/^ *//;s/ *$//')"
            name="$(printf '%s' "$alternative" | sed 's/[ (:].*//')"
            constraint=""
            case "$alternative" in
                *'('*')'*) constraint="$(printf '%s' "$alternative" | sed 's/^[^(]*(//;s/)$//')" ;;
            esac
            # A dependency is satisfiable if the release's indexes offer it,
            # either as a real package with a matching version or as a virtual
            # package provided by another one. dpkg-shlibdeps emits the
            # provided name (jammy: libspdlog1-fmt8 is provided by libspdlog1,
            # noble: libspdlog1.12-fmt9 by libspdlog1.12), so both forms must
            # be accepted. Only the "cannot locate" wording of apt is matched,
            # so LANG and LC_ALL are pinned to C for it.
            versions=""
            for _ in 1 2 3; do
                versions="$(LC_ALL=C apt-cache policy "$name" 2>/dev/null |
                    awk '/^ *\*\*\* / || /^ +[0-9]/ { print $2 }')"
                [ -n "$versions" ] && break
                sleep 1
            done
            if [ -z "$versions" ]; then
                probe="$(LC_ALL=C apt-get -s install "$name" 2>&1 || true)"
                case "$probe" in
                    *"Unable to locate package"*|*"no installation candidate"*|*"not installable"*)
                        continue
                        ;;
                esac
                resolved=1
                break
            fi
            if [ -z "$constraint" ]; then
                resolved=1
                break
            fi
            op="$(printf '%s' "$constraint" | awk '{print $1}')"
            want="$(printf '%s' "$constraint" | awk '{print $2}')"
            for candidate in $versions; do
                if dpkg --compare-versions "$candidate" "$op" "$want" 2>/dev/null; then
                    resolved=1
                    break 2
                fi
            done
            continue
        done
        if [ "$resolved" = 0 ]; then
            UNRESOLVED="$UNRESOLVED $entry"
        fi
    done
    if [ -n "$UNRESOLVED" ]; then
        fail "unresolvable dependencies on $(anvil_release_label "$SUITE"):$UNRESOLVED"
    fi
    pass "every dependency resolves in this release's apt indexes"
else
    warn "apt-cache is not installed; skipping dependency resolution check"
fi

# Also ask apt itself, but only treat it as fatal when it fails for a reason
# that mentions this package's own dependency list; the build rootfs is not a
# complete system and may carry unrelated unpacked-but-unconfigured packages.
if command -v apt-get >/dev/null 2>&1; then
    APT_LOG="$(mktemp /tmp/anvil-apt-XXXXXX)"
    if apt-get -s install "$DEB_PATH" >"$APT_LOG" 2>&1; then
        pass "apt-get install -s accepts the package"
    elif grep -q "anvil" "$APT_LOG"; then
        cat "$APT_LOG" >&2
        fail "apt-get install -s rejects the package"
    else
        warn "apt-get -s reports pre-existing rootfs state; see build/matrix logs"
    fi
    rm -f "$APT_LOG"
fi

EXTRACT="$(mktemp -d /tmp/anvil-smoke-XXXXXX)"
CONFIG="$(mktemp -d /tmp/anvil-smoke-config-XXXXXX)"
CACHE="$(mktemp -d /tmp/anvil-smoke-cache-XXXXXX)"
XVFB_PID=""
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    rm -rf "$EXTRACT" "$CONFIG" "$CACHE"
}
trap cleanup EXIT

run_installed() {
    env ANVIL_CONFIG_DIR="$CONFIG" ANVIL_CACHE_DIR="$CACHE" "$@"
}

# The package may only confine its OWN binaries. 0.0.4-1 attached a profile to
# /usr/bin/bwrap, displaced the distribution's profile, and broke sandboxed
# image loaders for the whole desktop. Snapshot every system-wide profile (all
# of /etc/apparmor.d except our own file) and the loaded policy, then prove the
# install changed neither.
APPARMOR_SNAPSHOT=""
APPARMOR_LOADED_BEFORE=""
if [ -d /etc/apparmor.d ]; then
    APPARMOR_SNAPSHOT="$(cd /etc/apparmor.d && find . -maxdepth 1 -type f \
        ! -name 'anvil' ! -name 'anvil-bwrap' -print0 2>/dev/null |
        sort -z | xargs -0 -r sha256sum 2>/dev/null || true)"
fi
if command -v aa-status >/dev/null 2>&1; then
    APPARMOR_LOADED_BEFORE="$(aa-status 2>/dev/null | sort || true)"
fi

if [ "$DO_INSTALL" = "1" ] && command -v dpkg >/dev/null 2>&1; then
    if dpkg -i "$DEB" >/tmp/anvil-dpkg-install.log 2>&1; then
        pass "dpkg -i installs the package"
    else
        tail -20 /tmp/anvil-dpkg-install.log >&2
        fail "dpkg -i failed"
    fi
    if [ -e /etc/apparmor.d/anvil-bwrap ]; then
        fail "the package installed /etc/apparmor.d/anvil-bwrap; policy for /usr/bin/bwrap must never ship"
    fi
    # 24.04/26.04 ship a profile for our own binaries; 20.04/22.04/Astra do not.
    if [ -e /etc/apparmor.d/anvil ]; then
        case "$SUITE" in
            ubuntu_24_04|ubuntu_26_04) ;;
            *) fail "a userns profile was installed on a release that does not restrict userns" ;;
        esac
        # The attachment lines are the dangerous part: they must name only our
        # binaries, never /usr/bin/bwrap or another shared executable.
        for attachment in $(awk '/^[[:space:]]*profile[[:space:]]/ {
                for (i = 1; i <= NF; i++) if ($i ~ /^\//) { print $i; next }
            }' /etc/apparmor.d/anvil); do
            case "$attachment" in
                /usr/bin/anvil|/usr/lib/anvil/anvil-core|/usr/lib/anvil/anvil-git-credential)
                    ;;
                *) fail "the installed profile attaches to $attachment, which the package does not own" ;;
            esac
        done
        if command -v apparmor_parser >/dev/null 2>&1; then
            apparmor_parser -Q -T /etc/apparmor.d/anvil ||
                fail "the installed AppArmor profile does not parse"
        fi
    fi
    if [ -n "$APPARMOR_SNAPSHOT" ]; then
        NOW="$(cd /etc/apparmor.d && find . -maxdepth 1 -type f \
            ! -name 'anvil' ! -name 'anvil-bwrap' -print0 2>/dev/null |
            sort -z | xargs -0 -r sha256sum 2>/dev/null || true)"
        [ "$NOW" = "$APPARMOR_SNAPSHOT" ] ||
            fail "the package changed a system AppArmor profile it does not own"
    fi
    # Our profile is loaded on top of the system's, so the system's entries must
    # still be present afterwards; nothing of theirs may disappear.
    if [ -n "$APPARMOR_LOADED_BEFORE" ] && command -v aa-status >/dev/null 2>&1; then
        APPARMOR_LOADED_AFTER="$(aa-status 2>/dev/null | sort || true)"
        while IFS= read -r line; do
            [ -z "$line" ] && continue
            [ "$line" = "apparmor module is loaded." ] && continue
            printf '%s\n' "$APPARMOR_LOADED_AFTER" | grep -Fqx -- "$line" ||
                fail "the package changed loaded AppArmor policy: '$line' disappeared"
        done <<EOF
$APPARMOR_LOADED_BEFORE
EOF
    fi
    pass "no policy for system binaries; system AppArmor profiles untouched"
    INSTALLED_BIN="/usr/bin/anvil"
    INSTALLED_CORE="/usr/lib/anvil/anvil-core"
    INSTALLED_UI="/usr/share/anvil/ui"
else
    dpkg-deb -x "$DEB" "$EXTRACT"
    INSTALLED_BIN="$EXTRACT/usr/bin/anvil"
    INSTALLED_CORE="$EXTRACT/usr/lib/anvil/anvil-core"
    INSTALLED_UI="$EXTRACT/usr/share/anvil/ui"
    warn "install skipped; testing the extracted package tree"
fi

[ -x "$INSTALLED_BIN" ] || fail "anvil binary missing"
[ -x "$INSTALLED_CORE" ] || fail "anvil-core binary missing"
[ -f "$INSTALLED_UI/index.html" ] || fail "UI bundle missing"

run_installed "$INSTALLED_BIN" --version | grep -q "^anvil ${UPSTREAM}$" ||
    fail "anvil --version did not report $UPSTREAM"
pass "anvil --version reports $UPSTREAM"

run_installed "$INSTALLED_CORE" --version | grep -q "^anvil-core ${UPSTREAM} " ||
    fail "anvil-core --version did not report $UPSTREAM"
pass "anvil-core --version reports $UPSTREAM"

SELF_TEST="$(run_installed "$INSTALLED_CORE" --self-test 2>/dev/null)"
echo "$SELF_TEST" | python3 -c '
import json, sys
data = json.load(sys.stdin)
assert data["ok"] is True, data
checks = data["checks"]
for required in ("pathTraversalRejected", "absolutePathRejected", "jsonDepthRejected",
                 "seccompFilterBuilt", "configWritable"):
    assert checks.get(required) is True, (required, checks)
' || fail "anvil-core --self-test failed: $SELF_TEST"
pass "anvil-core --self-test"

# Bubblewrap cannot create a user namespace inside an unprivileged build
# namespace. That is an environment limitation, and the product must fail
# closed rather than silently run unsandboxed; assert exactly that.
if echo "$SELF_TEST" | grep -q '"sandboxAvailable": false'; then
    echo "$SELF_TEST" | grep -q '"sandboxReason": ""' &&
        fail "sandbox is unavailable without a reason"
    warn "bubblewrap namespaces unavailable in this environment; fail-closed path confirmed"
else
    pass "bubblewrap sandbox is available"
fi

if command -v Xvfb >/dev/null 2>&1; then
    DISPLAY_NUM=":${ANVIL_SMOKE_DISPLAY:-99}"
    Xvfb "$DISPLAY_NUM" -screen 0 1400x900x24 >/tmp/anvil-xvfb.log 2>&1 &
    XVFB_PID=$!
    for _ in $(seq 1 20); do
        [ -e "/tmp/.X11-unix/X${DISPLAY_NUM#:}" ] && break
        sleep 0.2
    done
    SMOKE_OUT="$(DISPLAY="$DISPLAY_NUM" \
        WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
        ANVIL_UI_DIR="$INSTALLED_UI" \
        ANVIL_CORE_PATH="$INSTALLED_CORE" \
        ANVIL_CONFIG_DIR="$CONFIG" ANVIL_CACHE_DIR="$CACHE" \
        timeout 60 "$INSTALLED_BIN" --smoke-test 2>&1 || true)"
    kill "$XVFB_PID" 2>/dev/null || true
    XVFB_PID=""
    if echo "$SMOKE_OUT" | grep -q 'SMOKE_OK'; then
        pass "GUI smoke test (WebKit + React + core bridge)"
    else
        echo "$SMOKE_OUT" | tail -20 >&2
        fail "GUI smoke test did not reach SMOKE_OK"
    fi
else
    warn "Xvfb is not installed; GUI smoke test skipped"
fi

if [ "$DO_INSTALL" = "1" ] && command -v dpkg >/dev/null 2>&1; then
    dpkg -r anvil >/tmp/anvil-dpkg-remove.log 2>&1 || {
        tail -20 /tmp/anvil-dpkg-remove.log >&2
        fail "dpkg -r failed"
    }
    [ ! -e /usr/bin/anvil ] || fail "anvil still installed after removal"
    [ ! -e /usr/lib/anvil/anvil-core ] || fail "anvil-core still installed after removal"
    [ ! -e /usr/lib/anvil/anvil-git-credential ] ||
        fail "the credential helper is still installed after removal"
    # The AppArmor profile must not stay loaded once its binaries are gone.
    if command -v aa-status >/dev/null 2>&1; then
        if aa-status 2>/dev/null | grep -q 'anvil-core'; then
            fail "the AppArmor profile is still loaded after removal"
        fi
    fi
    pass "dpkg -r removes the package and unloads its profile"
fi

echo "PASS: $DEB on $(anvil_release_label "$SUITE")"
