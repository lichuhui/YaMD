#!/usr/bin/env python3
"""Summarise missed branches from an llvm-cov LCOV tracefile.

Usage: python tools/mutate/branch_gaps.py <lcov> [prefix...]
"""
import sys
from collections import defaultdict

path = sys.argv[1]
prefixes = sys.argv[2:]

cur = None
missed = defaultdict(int)
total = defaultdict(int)
f_missed = defaultdict(int)
f_total = defaultdict(int)

with open(path, encoding="utf-8") as f:
    for raw in f:
        line = raw.rstrip("\n")
        if line.startswith("SF:"):
            cur = line[3:]
        elif line.startswith("BRDA:") and cur:
            parts = line[5:].split(",")
            ln = int(parts[0])
            taken = parts[3]
            total[(cur, ln)] += 1
            f_total[cur] += 1
            if taken in ("-", "0"):
                missed[(cur, ln)] += 1
                f_missed[cur] += 1


def keep(fn):
    if not prefixes:
        return True
    p = fn.replace("\\", "/")
    return any(p.endswith(x) or x in p for x in prefixes)


rows = [(fn, ln, m, total[(fn, ln)]) for (fn, ln), m in missed.items() if keep(fn)]
rows.sort(key=lambda r: (-r[2], r[0], r[1]))
for fn, ln, m, t in rows:
    print(f"{fn}:{ln} missed={m}/{t}")

print("=== per file ===")
tm = tf = 0
for fn in sorted(f_total):
    if not keep(fn):
        continue
    m, t = f_missed[fn], f_total[fn]
    tm += m
    tf += t
    print(f"{fn}: {m}/{t} missed = {100.0 * (t - m) / t:.2f}%")
print(f"TOTAL: {tm}/{tf} missed = {100.0 * (tf - tm) / tf:.2f}%")
