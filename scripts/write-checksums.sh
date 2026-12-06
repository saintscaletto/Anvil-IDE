#!/usr/bin/env bash
# Write one SHA256SUMS for a release directory.
#
# Usage: write-checksums.sh <dist-directory>
#
# Regenerates from the artifacts that are actually present instead of appending
# per build: a checksum file that keeps hashes from earlier builds invites a
# user to verify a download against a stale value, which is worse than having
# no checksum file at all. Missing artifacts are not an error (the .deb and the
# tar.gz are built by different scripts), but an empty directory is.
set -euo pipefail

DIR="${1:?usage: write-checksums.sh <dist-directory>}"
[ -d "$DIR" ] || { echo "error: $DIR does not exist" >&2; exit 1; }

(
    cd "$DIR"
    shopt -s nullglob
    artifacts=(anvil_*.deb anvil-*.tar.gz)
    if [ "${#artifacts[@]}" -eq 0 ]; then
        echo "error: no artifacts in $DIR" >&2
        exit 1
    fi
    # Sorted by name so the file is stable across rebuilds.
    printf '%s\n' "${artifacts[@]}" | LC_ALL=C sort | while IFS= read -r artifact; do
        sha256sum "$artifact"
    done > SHA256SUMS
    echo "checksums: $DIR/SHA256SUMS (${#artifacts[@]} artifact(s))"
)
