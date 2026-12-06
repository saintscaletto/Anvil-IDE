#!/usr/bin/env bash
# Shared metadata for the supported Ubuntu LTS matrix (IMP-016).
#
# Sourced, never executed. Every script that has to know "which release am I
# building for, and what does that release provide" uses these helpers instead
# of hardcoding a codename, a glibc version or a WebKit API.
#
# shellcheck shell=bash

# Codename -> Ubuntu release, in ascending order. Keep this list as the single
# source of truth; scripts/build-distro-matrix.sh and CI read it from here.
ANVIL_MATRIX_CODENAMES=(focal jammy noble resolute)

# Targets that receive an Anvil package but cannot build one natively.
#
# Astra Linux 2.12 (Orel) is Debian 9-based: glibc 2.24, GCC 6.3 (no C++20,
# no std::jthread), WebKitGTK 2.18. The tree cannot be compiled there, so the
# Astra package is assembled from binaries built on Ubuntu 20.04 — whose glibc
# floor (2.17) and library sonames are older than Astra's — and its dependency
# names are generated inside an Astra userland. This is a supported packaging
# target, not a build target.
ANVIL_REPACK_CODENAMES=(astra)

anvil_matrix_is_supported() {
    local candidate="$1" name
    for name in "${ANVIL_MATRIX_CODENAMES[@]}"; do
        [ "$name" = "$candidate" ] && return 0
    done
    return 1
}

# Accept either a codename (focal) or a version (20.04) and return the
# codename. Prints nothing for anything else.
anvil_codename_of() {
    case "$1" in
        focal|20.04|20.04.*)     printf 'focal\n' ;;
        jammy|22.04|22.04.*)     printf 'jammy\n' ;;
        noble|24.04|24.04.*)     printf 'noble\n' ;;
        resolute|26.04|26.04.*)  printf 'resolute\n' ;;
        astra|2.12|2.12.*|orel)  printf 'astra\n' ;;
        *) return 1 ;;
    esac
}

# True for targets that are packaged but not compiled on their own distro.
anvil_is_repack_target() {
    local candidate="$1" name
    for name in "${ANVIL_REPACK_CODENAMES[@]}"; do
        [ "$name" = "$candidate" ] && return 0
    done
    return 1
}

# Every target that produces an artifact, native builds first.
anvil_all_targets() {
    printf '%s\n' "${ANVIL_MATRIX_CODENAMES[@]}" "${ANVIL_REPACK_CODENAMES[@]}"
}

anvil_release_version() {
    case "$1" in
        focal)    printf '20.04\n' ;;
        jammy)    printf '22.04\n' ;;
        noble)    printf '24.04\n' ;;
        resolute) printf '26.04\n' ;;
        astra)    printf '2.12\n' ;;
        *) return 1 ;;
    esac
}

# The oldest glibc that may appear in a binary built for this release. A
# binary built inside the release itself must not exceed it; a newer one may.
anvil_glibc_floor() {
    case "$1" in
        focal)    printf '2.31\n' ;;
        jammy)    printf '2.35\n' ;;
        noble)    printf '2.39\n' ;;
        resolute) printf '2.43\n' ;;
        astra)    printf '2.24\n' ;;
        *) return 1 ;;
    esac
}

# Ubuntu 20.04 ships webkit2gtk-4.0; every later release ships 4.1.
anvil_webkit_api() {
    case "$1" in
        focal|astra) printf '4.0\n' ;;
        jammy|noble|resolute) printf '4.1\n' ;;
        *) return 1 ;;
    esac
}

# The compiler that provides C++20 (std::jthread) on each release. Focal's
# default GCC 9 cannot build the tree; g++-10 is in focal/universe.
anvil_default_compiler() {
    case "$1" in
        focal) printf 'g++-10\n' ;;
        *)     printf 'g++\n' ;;
    esac
}

# Ubuntu 23.10 and later restrict unprivileged user namespaces through
# AppArmor. 24.04 is the first LTS where the bwrap profile is required; on
# 20.04 and 22.04 it would be a dead file.
anvil_needs_userns_apparmor() {
    case "$1" in
        noble|resolute) return 0 ;;
        # Astra enforces its own mandatory access control (Parsec) and does not
        # use the Ubuntu unprivileged-userns restriction this profile lifts.
        *) return 1 ;;
    esac
}

# Where the release's package indexes live, and the suite name inside them.
anvil_apt_url() {
    case "$1" in
        astra) printf 'https://dl.astralinux.ru/astra/stable/2.12_x86-64/repository\n' ;;
        *)     printf 'http://archive.ubuntu.com/ubuntu\n' ;;
    esac
}

anvil_apt_suite() {
    case "$1" in
        astra) printf 'orel\n' ;;
        *)     printf '%s\n' "$1" ;;
    esac
}

# The Debian revision suffix, so an Astra package never collides with an
# Ubuntu one and sorts above the plain -1.
anvil_package_revision() {
    case "$1" in
        astra) printf '1astra1\n' ;;
        *)     printf '1\n' ;;
    esac
}

# The release this machine is, resolved through /etc/os-release. Returns 1 and
# prints nothing on anything outside the supported matrix.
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

anvil_host_codename() {
    local id version codename
    id="$(anvil_os_release_value ID || true)"
    version="$(anvil_os_release_value VERSION_ID || true)"
    codename="$(anvil_os_release_value UBUNTU_CODENAME || true)"
    [ -n "$codename" ] || codename="$(anvil_os_release_value VERSION_CODENAME || true)"
    [ "$id" = "ubuntu" ] || return 1
    if [ -n "$codename" ] && anvil_matrix_is_supported "$codename"; then
        printf '%s\n' "$codename"
        return 0
    fi
    anvil_codename_of "$version"
}

# Resolve the target suite: an explicit override wins, otherwise the host.
# Fails loudly instead of silently falling back to "noble".
anvil_resolve_suite() {
    local requested="${ANVIL_SUITE:-${ANVIL_CODENAME:-}}"
    if [ -n "$requested" ]; then
        local resolved
        resolved="$(anvil_codename_of "$requested")" || {
            printf 'error: unsupported release %s (supported: %s)\n' \
                "$requested" "${ANVIL_MATRIX_CODENAMES[*]}" >&2
            return 1
        }
        printf '%s\n' "$resolved"
        return 0
    fi
    local host
    if host="$(anvil_host_codename)"; then
        printf '%s\n' "$host"
        return 0
    fi
    printf 'error: cannot detect a supported Ubuntu release; set ANVIL_SUITE=%s\n' \
        "${ANVIL_MATRIX_CODENAMES[*]}" >&2
    return 1
}

# Human-readable label used in reports and messages.
anvil_release_label() {
    local codename="$1"
    case "$codename" in
        astra) printf 'Astra Linux %s (Orel)\n' "$(anvil_release_version "$codename")" ;;
        *)     printf 'Ubuntu %s (%s)\n' "$(anvil_release_version "$codename")" "$codename" ;;
    esac
}
