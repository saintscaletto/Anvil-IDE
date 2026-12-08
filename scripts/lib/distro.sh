#!/usr/bin/env bash
# Shared metadata for the supported platform matrix (IMP-016).
#
# Sourced, never executed. Every script that has to know "which platform am I
# building for, and what does that platform provide" uses these helpers instead
# of hardcoding a codename, a glibc version or a WebKit API.
#
# A *target* is named after the operating system and its version, because that
# is what a user installs and what an artifact belongs to:
#
#   ubuntu_20_04  ubuntu_22_04  ubuntu_24_04  ubuntu_26_04
#   astra_1_7     astra_2_12
#
# Ubuntu codenames (focal, jammy, …) and Astra codenames (smolensk, orel) are
# accepted as input aliases, because apt and the distributions themselves use
# them, but they never appear in an artifact path or file name.
#
# shellcheck shell=bash

# Native build targets, oldest first. These compile inside their own userland.
ANVIL_NATIVE_TARGETS=(ubuntu_20_04 ubuntu_22_04 ubuntu_24_04 ubuntu_26_04)

# Repack targets: a package is produced, but the tree cannot be compiled there.
# Astra 1.7 is Debian 10-based (glibc 2.28, GCC 8.3) and Astra 2.12 is
# Debian 9-based (glibc 2.24, GCC 6.3); neither ships a C++20 compiler with
# std::jthread. The packages are assembled from binaries built on Ubuntu 20.04,
# whose glibc floor (2.17) is older than both, and their dependency names come
# from dpkg-shlibdeps inside the Astra userland.
ANVIL_REPACK_TARGETS=(astra_1_7 astra_2_12)

# Every target that produces an artifact, native builds first.
anvil_all_targets() {
    printf '%s\n' "${ANVIL_NATIVE_TARGETS[@]}" "${ANVIL_REPACK_TARGETS[@]}"
}

anvil_matrix_is_supported() {
    local candidate="$1" name
    for name in "${ANVIL_NATIVE_TARGETS[@]}"; do
        [ "$name" = "$candidate" ] && return 0
    done
    return 1
}

# Accept a target id, a codename or a version and return the target id.
# Prints nothing and fails for anything else.
anvil_target_of() {
    case "$1" in
        ubuntu_20_04|ubuntu-20.04|focal|20.04|20.04.*)      printf 'ubuntu_20_04\n' ;;
        ubuntu_22_04|ubuntu-22.04|jammy|22.04|22.04.*)      printf 'ubuntu_22_04\n' ;;
        ubuntu_24_04|ubuntu-24.04|noble|24.04|24.04.*)      printf 'ubuntu_24_04\n' ;;
        ubuntu_26_04|ubuntu-26.04|resolute|26.04|26.04.*)   printf 'ubuntu_26_04\n' ;;
        astra_1_7|astra-1.7|smolensk|1.7|1.7.*|1.7_x86-64)  printf 'astra_1_7\n' ;;
        astra_2_12|astra-2.12|orel|2.12|2.12.*)             printf 'astra_2_12\n' ;;
        *) return 1 ;;
    esac
}

# Historical name kept so older call sites keep working.
anvil_codename_of() {
    anvil_target_of "$@"
}

anvil_is_repack_target() {
    local candidate="$1" name
    for name in "${ANVIL_REPACK_TARGETS[@]}"; do
        [ "$name" = "$candidate" ] && return 0
    done
    return 1
}

anvil_is_astra() {
    case "$1" in astra_*) return 0 ;; *) return 1 ;; esac
}

# "20.04", "1.7", "2.12".
anvil_release_version() {
    case "$1" in
        ubuntu_20_04) printf '20.04\n' ;;
        ubuntu_22_04) printf '22.04\n' ;;
        ubuntu_24_04) printf '24.04\n' ;;
        ubuntu_26_04) printf '26.04\n' ;;
        astra_1_7)    printf '1.7\n' ;;
        astra_2_12)   printf '2.12\n' ;;
        *) return 1 ;;
    esac
}

# The distribution name that owns the target.
anvil_distro_name() {
    case "$1" in
        astra_*) printf 'Astra Linux\n' ;;
        ubuntu_*) printf 'Ubuntu\n' ;;
        *) return 1 ;;
    esac
}

# Ubuntu codename, used only where a codename is genuinely required (the apt
# suite and the archive layout). Fails for Astra, which has its own suites.
anvil_ubuntu_codename() {
    case "$1" in
        ubuntu_20_04) printf 'focal\n' ;;
        ubuntu_22_04) printf 'jammy\n' ;;
        ubuntu_24_04) printf 'noble\n' ;;
        ubuntu_26_04) printf 'resolute\n' ;;
        *) return 1 ;;
    esac
}

# The oldest glibc a binary for this target may require.
anvil_glibc_floor() {
    case "$1" in
        ubuntu_20_04) printf '2.31\n' ;;
        ubuntu_22_04) printf '2.35\n' ;;
        ubuntu_24_04) printf '2.39\n' ;;
        ubuntu_26_04) printf '2.43\n' ;;
        astra_1_7)    printf '2.28\n' ;;
        astra_2_12)   printf '2.24\n' ;;
        *) return 1 ;;
    esac
}

# WebKitGTK SDK: Ubuntu 20.04 and both Astra releases ship 4.0; 22.04+ ship 4.1.
anvil_webkit_api() {
    case "$1" in
        ubuntu_22_04|ubuntu_24_04|ubuntu_26_04) printf '4.1\n' ;;
        ubuntu_20_04|astra_1_7|astra_2_12)      printf '4.0\n' ;;
        *) return 1 ;;
    esac
}

# The compiler that provides C++20 (std::jthread) for a native build. Ubuntu
# 20.04's default GCC 9 cannot build the tree; g++-10 is in focal/universe.
anvil_default_compiler() {
    case "$1" in
        ubuntu_20_04) printf 'g++-10\n' ;;
        *)            printf 'g++\n' ;;
    esac
}

# Ubuntu 24.04 and 26.04 restrict unprivileged user namespaces through
# AppArmor, so a process that is not confined by a profile allowing `userns`
# cannot create one. Anvil ships a profile for its OWN binaries on those
# targets (`/etc/apparmor.d/anvil`). It never attaches policy to
# /usr/bin/bwrap: 0.0.4-1 did, displaced the distribution's profile, and broke
# the desktop (BUG-016).
anvil_needs_own_userns_profile() {
    case "$1" in
        ubuntu_24_04|ubuntu_26_04) return 0 ;;
        *) return 1 ;;
    esac
}

# Ubuntu 24.04 and later ship time64 library names: libgtk-3-0t64 instead of
# libgtk-3-0. Only the package metadata differs; dpkg-shlibdeps is still the
# source of truth, this predicate only chooses which name to *expect* in a
# regression check.
anvil_uses_time64_names() {
    case "$1" in
        ubuntu_24_04|ubuntu_26_04) return 0 ;;
        *) return 1 ;;
    esac
}

# ANVIL NEVER INSTALLS APPARMOR POLICY.
#
# 0.0.4-1 shipped /etc/apparmor.d/anvil-bwrap, a second profile attached to
# /usr/bin/bwrap. AppArmor allows one profile per executable, so it displaced
# the distribution's own `bwrap` profile (bwrap-userns-restrict on 26.04) and
# broke glycin's sandboxed image loaders: every GTK application on the system
# then aborted on the first themed icon. An IDE must never take over a
# system-wide binary's security profile. If userns is restricted, Anvil fails
# closed and explains it; the distribution, not the package, decides the policy.
#
# The Debian version is the same for every platform: it describes the
# software. The platform is part of the artifact *file name* (see
# anvil_package_filename).
#
# The revision is part of the Debian version, not the artifact name, and it is
# what makes `apt install ./anvil_....deb` an upgrade rather than a no-op.
#   2 — BUG-016: the AppArmor profile that displaced the system bwrap profile.
#   3 — BUG-018: standard headers not resolving (query driver not passed).
#   4 — BUG-019: the profile confined the shell too, and the shell quit before
#       WebKit finished tearing down.
#   5 — BUG-020: rename accepted a name that is not an identifier.
#   6 — BUG-022: the startup watchdog could end a normal session on slow
#       hardware.
anvil_package_revision() {
    printf '6\n'
}

# Artifact file name for a package: anvil_<version>_<target>_<arch>.deb.
# The target is spelled out (ubuntu_24_04, astra_1_7) so a downloaded file says
# which system it is for without opening it.
anvil_package_filename() {
    local target="$1" version="$2"
    printf 'anvil_%s_%s_amd64.deb\n' "$version" "$target"
}

# Suite name inside the local APT repository we generate. It is our own layout,
# so it uses the target id rather than a distribution codename.
anvil_repo_suite() {
    printf '%s\n' "$1"
}

# Full "deb" lines for the target's package indexes.
anvil_apt_sources() {
    local target="$1"
    case "$target" in
        ubuntu_*)
            local codename
            codename="$(anvil_ubuntu_codename "$target")" || return 1
            printf 'deb http://archive.ubuntu.com/ubuntu %s main universe\n' "$codename"
            printf 'deb http://archive.ubuntu.com/ubuntu %s-updates main universe\n' "$codename"
            printf 'deb http://archive.ubuntu.com/ubuntu %s-security main universe\n' "$codename"
            ;;
        astra_1_7)
            # Astra 1.7 (Smolensk) ships three repositories: base, main and
            # extended. All three are needed for a dev toolchain.
            # ANVIL_ASTRA_17_BASE lets the caller point at a different point
            # release when the default snapshot is unreachable.
            local base="${ANVIL_ASTRA_17_BASE:-https://dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.2}"
            local suite='1.7_x86-64'
            printf 'deb [trusted=yes] %s/repository-base %s main\n' "$base" "$suite"
            printf 'deb [trusted=yes] %s/repository-main %s main non-free contrib\n' "$base" "$suite"
            printf 'deb [trusted=yes] %s/repository-extended %s main\n' "$base" "$suite"
            ;;
        astra_2_12)
            # ANVIL_ASTRA_212_BASE allows a different snapshot when the default
            # mirror is unreachable from the network the build runs on.
            local base="${ANVIL_ASTRA_212_BASE:-https://dl.astralinux.ru/astra/stable/2.12_x86-64/repository}"
            printf 'deb [trusted=yes] %s orel main contrib non-free\n' "$base"
            ;;
        *) return 1 ;;
    esac
}

# Point releases of Astra 1.7, newest first, for callers that need a fallback
# when one snapshot is unreachable from the network they run on.
anvil_astra_212_bases() {
    printf '%s\n' \
        'https://dl.astralinux.ru/astra/stable/2.12_x86-64/repository' \
        'https://dl.astralinux.ru/astra/frozen/2.12_x86-64/2.12.46/repository' \
        'https://dl.astralinux.ru/astra/frozen/2.12_x86-64/2.12.45/repository' \
        'https://dl.astralinux.ru/astra/frozen/2.12_x86-64/2.12.44/repository'
}

anvil_astra_17_bases() {
    printf '%s\n' \
        'https://dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.2' \
        'https://dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.1' \
        'https://dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.0'
}

# Kept for callers that only need a primary URL and suite.
anvil_apt_url() {
    case "$1" in
        astra_2_12) printf 'https://dl.astralinux.ru/astra/stable/2.12_x86-64/repository\n' ;;
        astra_1_7)  printf 'https://dl.astralinux.ru/astra/frozen/1.7_x86-64/1.7.2/repository-main\n' ;;
        *)          printf 'http://archive.ubuntu.com/ubuntu\n' ;;
    esac
}

anvil_apt_suite() {
    case "$1" in
        astra_2_12) printf 'orel\n' ;;
        astra_1_7)  printf '1.7_x86-64\n' ;;
        *)          anvil_ubuntu_codename "$1" ;;
    esac
}

# Reads /etc/os-release by parsing key=value lines instead of sourcing it.
# Sourcing would execute whatever the file contains under this process's
# identity; the file is root-owned system data, but a build script has no
# reason to interpret it as shell code.
anvil_os_release_value() {
    local key="$1" file="${2:-/etc/os-release}" line value
    [ -r "$file" ] || return 1
    while IFS= read -r line; do
        case "$line" in
            "$key="*) value="${line#*=}" ;;
            *) continue ;;
        esac
        value="${value%$'\r'}"
        case "$value" in
            \"*\") value="${value#\"}"; value="${value%\"}" ;;
            \'*\') value="${value#\'}"; value="${value%\'}" ;;
        esac
        printf '%s\n' "$value"
        return 0
    done < "$file"
    return 1
}

# The target this machine is, resolved through /etc/os-release. Returns 1 on
# anything outside the matrix.
anvil_host_target() {
    local id="" version="" codename="" resolved
    id="$(anvil_os_release_value ID || true)"
    version="$(anvil_os_release_value VERSION_ID || true)"
    codename="$(anvil_os_release_value UBUNTU_CODENAME || true)"
    [ -n "$codename" ] || codename="$(anvil_os_release_value VERSION_CODENAME || true)"

    case "$id" in
        ubuntu)
            if [ -n "$codename" ]; then
                resolved="$(anvil_target_of "$codename" 2>/dev/null || true)"
                if [ -n "$resolved" ]; then
                    printf '%s\n' "$resolved"
                    return 0
                fi
            fi
            anvil_target_of "$version"
            ;;
        astra)
            # Astra reports ID=astra and VERSION_ID=1.7 or 2.12.
            anvil_target_of "$version"
            ;;
        *) return 1 ;;
    esac
}

# Historical name kept so older call sites keep working.
anvil_host_codename() {
    anvil_host_target
}

# Resolve the target: an explicit override wins, otherwise the host. Fails
# loudly instead of silently falling back to a default.
anvil_resolve_target() {
    local requested="${ANVIL_TARGET:-${ANVIL_SUITE:-}}"
    if [ -n "$requested" ]; then
        local resolved
        resolved="$(anvil_target_of "$requested")" || {
            printf 'error: unsupported target %s (supported: %s)\n' \
                "$requested" "$(anvil_all_targets | tr '\n' ' ')" >&2
            return 1
        }
        printf '%s\n' "$resolved"
        return 0
    fi
    local host
    if host="$(anvil_host_target)"; then
        printf '%s\n' "$host"
        return 0
    fi
    printf 'error: cannot detect a supported target; set ANVIL_TARGET to one of: %s\n' \
        "$(anvil_all_targets | tr '\n' ' ')" >&2
    return 1
}

anvil_resolve_suite() {
    anvil_resolve_target
}

# Human-readable label, e.g. "Ubuntu 24.04 (ubuntu_24_04)".
anvil_release_label() {
    local target="$1"
    printf '%s %s (%s)\n' "$(anvil_distro_name "$target")" \
        "$(anvil_release_version "$target")" "$target"
}

# Ninja and the CMake cache.
#
# A build tree remembers the absolute path of the generator it was configured
# with (CMAKE_MAKE_PROGRAM). If that path disappears — a tool installed under
# /tmp, a removed symlink in ~/.local/bin, a moved sysroot — every later
# `cmake --build` fails with "no such file or directory" from inside
# project(), which reads like a broken CMakeLists instead of a dead tool path.
# The configure step therefore always names the ninja that exists right now.
anvil_cmake_generator_args() {
    local ninja
    ninja="$(command -v ninja 2>/dev/null || true)"
    [ -n "$ninja" ] || ninja=/usr/bin/ninja
    if [ ! -x "$ninja" ]; then
        echo "error: ninja is not installed; install ninja-build" >&2
        return 1
    fi
    printf -- '-G\nNinja\n-DCMAKE_MAKE_PROGRAM=%s\n' "$ninja"
}
