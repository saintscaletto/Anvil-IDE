#!/usr/bin/env bash
# Assert that a binary does not require a glibc newer than its target release.
#
# Usage: check-glibc-symbols.sh <suite|codename|version> <binary>...
#
# glibc is forward-compatible, never backward: a binary built on 20.04 runs on
# 26.04, but not the other way round. This check is what makes "built on the
# oldest release" verifiable instead of a promise.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=scripts/lib/distro.sh
. "$ROOT/scripts/lib/distro.sh"

TARGET="${1:?usage: check-glibc-symbols.sh <suite> <binary>...}"
shift

SUITE="$(anvil_codename_of "$TARGET")" || {
    echo "error: unknown release '$TARGET'" >&2
    exit 1
}
FLOOR="$(anvil_glibc_floor "$SUITE")"

if [ "$#" -eq 0 ]; then
    echo "error: no binaries given" >&2
    exit 1
fi

status=0
for binary in "$@"; do
    if [ ! -f "$binary" ]; then
        echo "fail: $binary does not exist" >&2
        status=1
        continue
    fi

    needed="$(objdump -T "$binary" 2>/dev/null |
        grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/^GLIBC_//' | sort -uV)"
    if [ -z "$needed" ]; then
        echo "fail: no versioned GLIBC symbols found in $binary" >&2
        status=1
        continue
    fi
    highest="$(printf '%s\n' "$needed" | tail -n 1)"

    # highest > floor ?
    if [ "$(printf '%s\n%s\n' "$highest" "$FLOOR" | sort -V | tail -n 1)" != "$FLOOR" ]; then
        echo "fail: $(basename "$binary") requires GLIBC_$highest but $(anvil_release_label "$SUITE") ships $FLOOR" >&2
        printf '%s\n' "$needed" | awk -v floor="$FLOOR" '
            function vcmp(a, b,   x, y, i, n) {
                n = split(a, x, "."); split(b, y, ".")
                for (i = 1; i <= 4; i++) {
                    if ((x[i] + 0) != (y[i] + 0)) return (x[i] + 0) < (y[i] + 0) ? -1 : 1
                }
                return 0
            }
            vcmp($0, floor) > 0 { printf "  too new: GLIBC_%s\n", $0 }' >&2
        status=1
        continue
    fi

    printf 'ok: %s -> GLIBC_%s (floor %s, %s)\n' \
        "$(basename "$binary")" "$highest" "$FLOOR" "$(anvil_release_label "$SUITE")"

    # Informational: a statically linked libstdc++ leaves no GLIBCXX requirement.
    libstdcxx="$(objdump -T "$binary" 2>/dev/null |
        grep -o 'GLIBCXX_[0-9][0-9.]*' | sed 's/^GLIBCXX_//' | sort -uV | tail -n 1 || true)"
    if [ -n "$libstdcxx" ]; then
        printf '   libstdc++ symbol floor: GLIBCXX_%s\n' "$libstdcxx"
    fi
done

exit "$status"
