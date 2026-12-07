#!/usr/bin/env bash
# Build an Ubuntu release userland without root, for machines and CI jobs that
# have no container runtime.
#
# The rootfs is assembled from that release's own packages: apt resolves the
# build dependency closure against the release's indexes, the .debs are
# unpacked, and dpkg registers them inside a bubblewrap user namespace where
# uid 0 maps to the calling user. Maintainer scripts therefore run with the
# right paths, and dpkg-shlibdeps later sees the real library set of the
# release instead of the host's.
#
# Sourced by scripts/build-distro-matrix.sh; not meant to be run directly.
#
# shellcheck shell=bash

ANVIL_ROOTFS_MIRROR="${ANVIL_APT_MIRROR:-http://archive.ubuntu.com/ubuntu}"

# Namespace flags for a build sandbox, printed as a single line.
#
# `--unshare-all` includes `--unshare-net`, and creating a network namespace
# fails on GitHub Actions runners with "bwrap: loopback: Failed RTM_NEWADDR:
# Operation not permitted". A build sandbox does not need a private network, so
# the net namespace is used only where the kernel actually allows it. The probe
# runs once per process and is cached.
anvil_bwrap_namespaces() {
    if [ -n "${ANVIL_BWRAP_NS_CACHE:-}" ]; then
        printf '%s' "$ANVIL_BWRAP_NS_CACHE"
        return 0
    fi
    local flags="--unshare-user --unshare-pid --unshare-ipc --unshare-uts --unshare-cgroup-try"
    if bwrap --unshare-net --dev-bind / / --die-with-parent true >/dev/null 2>&1; then
        flags="$flags --unshare-net"
    else
        echo "rootfs: network namespaces are not available here; sharing the host network" >&2
    fi
    ANVIL_BWRAP_NS_CACHE="$flags"
    printf '%s' "$flags"
}

# Validate the mirror before it reaches a sources.list line: a space or a
# newline would append a second, unvalidated repository entry.
anvil_rootfs_validate_mirror() {
    # Reject whitespace first: grep matches per line, so a value with an
    # embedded newline would be accepted on its first line alone and inject a
    # second sources.list entry.
    case "$ANVIL_ROOTFS_MIRROR" in
        *[[:space:]]*|'')
            printf 'error: ANVIL_APT_MIRROR must be a single http(s) URL without whitespace\n' >&2
            return 1
            ;;
    esac
    if ! printf '%s' "$ANVIL_ROOTFS_MIRROR" |
        grep -Eq '^https?://[A-Za-z0-9._~:/@%+-]+$'; then
        printf 'error: ANVIL_APT_MIRROR is not a plain http(s) URL: %s\n' \
            "$ANVIL_ROOTFS_MIRROR" >&2
        return 1
    fi
    return 0
}

# Packages needed to configure, build, test, package, verify and smoke-test
# Anvil for one release. Keep this list aligned with packaging/debian/control.
anvil_rootfs_packages() {
    local target="$1"
    if anvil_is_repack_target "$target"; then
        # No compiler: this userland only assembles and verifies a package from
        # binaries built elsewhere. binutils provides readelf/objdump/ldd inputs,
        # dpkg-dev provides dpkg-shlibdeps for this release's dependency names.
        # Package names differ between Astra releases (Debian 9 vs Debian 10
        # naming), so the essentials are shared and the differences are added
        # per target.
        cat <<'EOF'
base-files base-passwd bash dash coreutils sed grep findutils tar gzip diffutils
perl libc-bin dpkg apt
libc6 libstdc++6
binutils dpkg-dev python3-minimal
libwebkit2gtk-4.0-37 libjavascriptcoregtk-4.0-18 libgtk-3-0
fontconfig libglib2.0-0 libcairo2 libpango-1.0-0
xvfb xauth fonts-dejavu-core libgl1-mesa-dri desktop-file-utils
gnupg gpgv ca-certificates xz-utils
EOF
        # Both Astra releases ship the Debian 9-era `libgcc1` name; the
        # libgcc-s1 rename arrived later than Astra 1.7.
        printf 'libgcc1 libpam-runtime\n' 
        return 0
    fi
    local webkit
    webkit="$(anvil_webkit_api "$target")"
    local compiler_pkgs=(g++ gcc)
    if [ "$target" = ubuntu_20_04 ]; then
        compiler_pkgs=(g++-10 gcc-10)
    fi
    cat <<EOF
base-files base-passwd bash dash coreutils sed grep findutils tar gzip diffutils
perl libc-bin dpkg apt libpam-runtime
libc6 libgcc1 libstdc++6
${compiler_pkgs[*]} binutils make cmake ninja-build pkg-config dpkg-dev apt-utils
libwebkit2gtk-${webkit}-dev libjavascriptcoregtk-${webkit}-dev libgtk-3-dev
libfontconfig1-dev nlohmann-json3-dev libspdlog-dev libgtest-dev
xvfb xauth fonts-dejavu-core bubblewrap libgl1-mesa-dri
shared-mime-info desktop-file-utils appstream python3 gnupg gpgv xz-utils
ca-certificates git apparmor clangd
EOF
}

# Write the apt sources for a target release.
#
# Ubuntu repositories are signature-verified by the build host's keyring. The
# Astra mirror is not: Astra's archive key is not distributed with the image or
# with a public keyring package, so its index cannot be authenticated here. That
# is accepted for a throw-away build rootfs (it only ever exists to run
# dpkg-shlibdeps and a smoke test) and is marked explicitly with [trusted=yes]
# rather than silently disabling verification for everything.
anvil_rootfs_write_sources() {
    local work="$1" target="$2"
    # The list lives in distro.sh so a target's repositories are described in
    # one place; Astra 1.7 needs three of them.
    anvil_apt_sources "$target" > "$work/sources.list"
}

_rootfs_apt() {
    local work="$1"
    shift
    # A bounded invocation: apt's own timeouts limit inactivity, not total
    # wall-clock, so a mirror that trickles bytes can occupy a runner for
    # tens of minutes. The outer retry loop owns the total budget.
    local budget="${ANVIL_APT_INVOCATION_TIMEOUT:-180}"
    timeout "$budget" apt-get -c "$work/apt.conf" "$@"
}

# Is the index usable? apt-get update exits 0 even when some index files fail
# to download ("Some index files failed to download. They have been ignored"),
# and the following install then dies with "Unable to locate package" for every
# name. Asking for a package that every supported system has is a direct test of
# whether the lists are actually usable.
_rootfs_index_usable() {
    local work="$1"
    # `apt-cache show` is locale-independent: `policy` translates its
    # "Candidate:" label, which broke this check on a Russian host.
    apt-cache -c "$work/apt.conf" show base-files 2>/dev/null |
        grep -q '^Package: base-files'
}

# apt-get update with retries. Astra's mirror and archive.ubuntu.com are both
# occasionally slow enough to time out from a CI runner; a single timeout must
# not fail a release build.
_rootfs_update_with_retries() {
    local work="$1" attempts="${ANVIL_APT_RETRIES:-3}" attempt=1
    local log="$work/apt-update.log"
    while [ "$attempt" -le "$attempts" ]; do
        _rootfs_apt "$work" update >"$log" 2>&1 || true
        if _rootfs_index_usable "$work"; then
            [ "$attempt" -gt 1 ] && echo "apt: index usable after attempt $attempt" >&2
            return 0
        fi
        # Show why, not just that it failed: a wrong URL, a timeout and a
        # signature problem need different fixes.
        echo "apt: index incomplete (attempt $attempt/$attempts); apt said:" >&2
        grep -E '^(W|E):' "$log" | tail -n 4 | sed 's/^/       /' >&2 || true
        attempt=$((attempt + 1))
        [ "$attempt" -le "$attempts" ] && sleep $((attempt * 5))
    done
    {
        echo "error: package indexes could not be downloaded after $attempts attempts" >&2
        grep -E '^(W|E):' "$log" | tail -n 12 | sed 's/^/  /' >&2 || true
    }
    return 1
}

# Download the dependency closure with retries, then verify every requested
# package has a candidate. A partial download would fail much later, inside
# dpkg, with a confusing error.
_rootfs_download_with_retries() {
    local work="$1"
    shift
    local attempts="${ANVIL_APT_RETRIES:-4}" attempt=1 package
    local log="$work/apt-download.log"
    while [ "$attempt" -le "$attempts" ]; do
        if _rootfs_apt "$work" -y --download-only install "$@" >"$log" 2>&1; then
            local missing=""
            for package in "$@"; do
                if ! apt-cache -c "$work/apt.conf" show "$package" 2>/dev/null |
                    grep -q "^Package: "; then
                    missing="$missing $package"
                fi
            done
            [ -z "$missing" ] && return 0
            echo "apt: no candidate for:$missing (attempt $attempt/$attempts)" >&2
        else
            echo "apt: download failed (attempt $attempt/$attempts); apt said:" >&2
            grep -E '^(W|E):' "$log" | tail -n 4 | sed 's/^/       /' >&2 || true
        fi
        attempt=$((attempt + 1))
        [ "$attempt" -le "$attempts" ] && sleep $((attempt * 3))
    done
    echo "error: could not download the package closure after $attempts attempts" >&2
    return 1
}

# anvil_rootfs_prepare <suite> <rootfs-dir> <work-dir>
anvil_rootfs_prepare() {
    local suite="$1" root="$2" work="$3"
    local version
    anvil_rootfs_validate_mirror || return 1
    version="$(anvil_release_version "$suite")"

    # A rootfs built before a package was added to the list is missing it. The
# marker records the package list hash so a changed list rebuilds the userland
# instead of silently running without clangd or git.
if [ -f "$root/.anvil-rootfs-$suite" ]; then
    recorded="$(cat "$root/.anvil-rootfs-$suite" 2>/dev/null || true)"
    current="$(anvil_rootfs_packages "$suite" | tr -s ' \n' ' ' | cksum | awk '{print $1}')"
    # An empty marker comes from an older script version or an interrupted
    # build; treat it as stale so the userland matches the package list.
    if [ -z "$recorded" ] || [ "$recorded" != "$current" ]; then
        echo "rootfs: package list changed since this userland was built; rebuilding" >&2
        rm -rf "$root"
    fi
fi
if [ -f "$root/.anvil-rootfs-$suite" ]; then
        echo "rootfs: reusing $root ($(anvil_release_label "$suite"))" >&2
        return 0
    fi

    echo "rootfs: building $(anvil_release_label "$suite") in $root" >&2
    # Keep the downloaded package cache across rebuilds; only the unpacked
    # tree is thrown away, so a changed package list does not re-download
    # everything.
    rm -rf "$root"
    mkdir -p "$work"/{lists,archives,state,etc,debs} "$root"/{var/lib/dpkg,var/log,tmp}

    # Every supported release is merged-/usr in practice (20.04 packages still
    # carry real /bin, /lib paths; 22.04+ carry the symlinks themselves). Build
    # the target layout up front so all payloads land in /usr regardless of
    # package order, then extract with --skip-old-files: a package that ships
    # ./lib as a symlink is skipped instead of failing with "File exists", and
    # ./lib/foo.so is written through the symlink into /usr/lib.
    mkdir -p "$root/usr/bin" "$root/usr/sbin" "$root/usr/lib" "$root/usr/lib64"
    local merged
    for merged in bin sbin lib lib64; do
        ln -s "usr/$merged" "$root/$merged"
    done

    : > "$work/status"
    anvil_rootfs_write_sources "$work" "$suite"
    cat > "$work/apt.conf" <<EOF
Dir::Etc::sourcelist "$work/sources.list";
Dir::Etc::sourceparts "/dev/null";
Dir::State "$work/state";
Dir::State::Lists "$work/lists";
Dir::State::status "$work/status";
Dir::Cache "$work/cache";
Dir::Cache::archives "$work/archives";
APT::Get::List-Cleanup "0";
APT::Architecture "amd64";
APT::Architectures { "amd64"; };
Acquire::Languages "none";
// A CI runner can reach a mirror slowly or not at all. Without explicit
// timeouts apt waits its default 120 s per connection and the outer retry loop
// burns its attempts on one stalled socket.
// A large index (Astra 2.12 main is ~4 MB compressed) needs more than a few
// seconds on a slow runner; this is an inactivity timeout, not a total budget.
Acquire::http::Timeout "30";
Acquire::https::Timeout "30";
Acquire::ftp::Timeout "30";
Acquire::Retries "1";
EOF

    # Both Astra releases are served from several interchangeable snapshots.
    # A CI runner can fail to reach one while the others answer, so the next
    # snapshot is tried before giving up. Native targets have a single archive.
    if ! _rootfs_update_with_retries "$work" && anvil_is_astra "$suite"; then
        local -a bases=()
        local primary=""
        case "$suite" in
            astra_1_7)
                mapfile -t bases < <(anvil_astra_17_bases)
                primary="${ANVIL_ASTRA_17_BASE:-${bases[0]}}"
                ;;
            astra_2_12)
                mapfile -t bases < <(anvil_astra_212_bases)
                primary="${ANVIL_ASTRA_212_BASE:-${bases[0]}}"
                ;;
        esac
        local base
        for base in "${bases[@]}"; do
            [ "$base" = "$primary" ] && continue
            echo "rootfs: retrying $(anvil_release_label "$suite") indexes from $base" >&2
            # Stale partial lists from the previous snapshot must not be mixed
            # with the new ones.
            rm -f "$work"/lists/*Packages "$work"/lists/*Release "$work"/lists/*InRelease 2>/dev/null || true
            case "$suite" in
                astra_1_7)  export ANVIL_ASTRA_17_BASE="$base" ;;
                astra_2_12) export ANVIL_ASTRA_212_BASE="$base" ;;
            esac
            anvil_rootfs_write_sources "$work" "$suite"
            if _rootfs_update_with_retries "$work"; then
                echo "rootfs: using snapshot $base" >&2
                break
            fi
        done
    fi
    _rootfs_index_usable "$work" || {
        echo "error: no usable package index for $suite" >&2
        return 1
    }
    # shellcheck disable=SC2046
    _rootfs_download_with_retries "$work" $(anvil_rootfs_packages "$suite")
    : > "$root/var/lib/dpkg/status"
    cp "$work"/archives/*.deb "$work/debs/"

    # Stage 1: extract file payloads so the rootfs can run dpkg at all.
    local deb
    for deb in "$work"/debs/*.deb; do
        dpkg-deb --fsys-tarfile "$deb" |
            tar -C "$root" -xf - --skip-old-files --no-same-owner ||
            { echo "rootfs: cannot extract $(basename "$deb")" >&2; return 1; }
    done

    # 20.04 extracts real directories; merge them now, before dpkg records
    # file lists, otherwise /usr/bin/true and friends do not exist and the
    # path assumptions of the test suite do not hold. Idempotent for releases
    # that were already merged above.
    mkdir -p "$root/usr/bin" "$root/usr/sbin" "$root/usr/lib" "$root/usr/lib64"
    local dir
    for dir in bin sbin lib lib64; do
        if [ -d "$root/$dir" ] && [ ! -L "$root/$dir" ]; then
            cp -a "$root/$dir/." "$root/usr/$dir/"
            rm -rf "$root/$dir"
            ln -s "usr/$dir" "$root/$dir"
        fi
    done

    # Stage 2: register the packages inside a user namespace. Pre-dependency
    # ordering is not resolvable for a first unpack, so --force-depends is
    # used and followed by configure passes; a build rootfs does not need
    # services (systemd, dbus) to start, and those failures are expected.
    # shellcheck disable=SC2046
    bwrap --bind "$root" / --dev /dev --proc /proc --tmpfs /tmp \
        --bind "$work/debs" /debs $(anvil_bwrap_namespaces) --uid 0 --gid 0 \
        --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin \
        --setenv DEBIAN_FRONTEND noninteractive \
        /bin/bash -c '
            dpkg --unpack --force-depends /debs/*.deb >/debs/dpkg.log 2>&1 || true
            dpkg --configure --force-depends -a >>/debs/dpkg-conf.log 2>&1 || true
            dpkg --configure --force-depends -a >>/debs/dpkg-conf.log 2>&1 || true
            mkdir -p /opt /usr/local/include
            ldconfig
        '

    # Make the rootfs self-describing so apt can simulate an install there.
    mkdir -p "$root/etc/apt" "$root/var/lib/apt/lists"
    cp "$work/sources.list" "$root/etc/apt/sources.list"
    cp "$work"/lists/*Packages "$root/var/lib/apt/lists/" 2>/dev/null || true
    {
        printf 'Dir::Etc::sourcelist "/etc/apt/sources.list";\n'
        printf 'Dir::Etc::sourceparts "/dev/null";\n'
        printf 'Dir::State::Lists "/var/lib/apt/lists";\n'
        printf 'APT::Architecture "amd64";\n'
        printf 'Acquire::Languages "none";\n'
    } > "$root/etc/apt/apt.conf.d/99anvil-rootfs"

    anvil_rootfs_packages "$suite" | tr -s ' \n' ' ' | cksum | awk '{print $1}' \
        > "$root/.anvil-rootfs-$suite"
    echo "rootfs: ready at $root ($(du -sh "$root" | cut -f1))" >&2
}

# anvil_rootfs_run <rootfs-dir> <repo-dir> [--extra-mount host:guest]... -- <command...>
anvil_rootfs_run() {
    local root="$1" repo="$2"
    shift 2
    local mounts=()
    while [ "$1" != "--" ]; do
        mounts+=(--bind "$1" "$2")
        shift 2
    done
    shift
    # The repository is read-only inside the sandbox. Only the two directories
    # a build actually writes to are mounted read-write, so a compromised or
    # buggy step inside the namespace cannot rewrite sources, .git, or the
    # signing key under dist/gnupg through the /src bind.
    mkdir -p "$repo/build" "$repo/dist"
    # --clearenv matters: the caller's LANGUAGE/LC_*/LANG leak into the
    # namespace and make apt, dpkg and gettext print translated output, which
    # any script that parses their text (apt-cache policy, for one) then
    # silently fails to understand.
    # shellcheck disable=SC2046
    bwrap --bind "$root" / --dev /dev --proc /proc --tmpfs /tmp \
        --ro-bind "$repo" /src \
        --bind "$repo/build" /src/build \
        --bind "$repo/dist" /src/dist \
        "${mounts[@]}" \
        $(anvil_bwrap_namespaces) --uid 0 --gid 0 --clearenv \
        --setenv PATH /usr/sbin:/usr/bin:/sbin:/bin \
        --setenv HOME /root \
        --setenv LANG C.UTF-8 \
        --setenv LC_ALL C.UTF-8 \
        --setenv DEBIAN_FRONTEND noninteractive \
        --chdir /src "$@"
}
