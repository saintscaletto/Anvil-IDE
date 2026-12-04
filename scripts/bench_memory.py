#!/usr/bin/env python3
"""Sum proportional set size (PSS) for a process and all its descendants."""
import os
import sys


def pss_kb(pid: int) -> int:
    try:
        with open(f"/proc/{pid}/smaps_rollup", encoding="ascii") as handle:
            for line in handle:
                if line.startswith("Pss:"):
                    return int(line.split()[1])
    except OSError:
        return 0
    return 0


def children(pid: int) -> list[int]:
    result = []
    for entry in os.listdir("/proc"):
        if not entry.isdigit():
            continue
        try:
            with open(f"/proc/{entry}/stat", encoding="ascii") as handle:
                fields = handle.read().split()
            if int(fields[3]) == pid:
                result.append(int(entry))
        except (OSError, IndexError, ValueError):
            continue
    return result


def collect(pid: int, found: dict[int, int]) -> None:
    value = pss_kb(pid)
    if value > 0:
        found[pid] = value
    for child in children(pid):
        if child not in found:
            collect(child, found)


root = int(sys.argv[1])
found: dict[int, int] = {}
collect(root, found)
total = sum(found.values())
print(f"{total / 1024:.0f}")
