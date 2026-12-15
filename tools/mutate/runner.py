"""Shared runner for the mutation suites in this directory.

Each `mutateNN.py` lists mutations as (name, file, old, new, case, why). The
runner snapshots every touched file's current bytes in memory, checks that the
named cases are green, then for each mutation replaces the pattern, rebuilds
the test executable and expects the named case to go red. A mutation that stays
green is a finding: the case does not test what its name says.

The baseline is the working tree's own copy when the run starts - kept in
memory and written back after every mutation and in `finally` - so uncommitted
work is preserved and nothing lives under `.box-agent-scratch/`. Run on a clean
tree when possible; a crash (not a Python exception) can leave a file mutated,
in which case `git checkout -- <file>` restores it.

    python tools/mutate/mutate25.py

Environment:
    YAMD_BUILD  build directory (default: <repo>/build)
"""
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD_DIR = Path(os.environ.get("YAMD_BUILD", str(ROOT / "build")))
EXE = "yamd_tests.exe" if os.name == "nt" else "yamd_tests"
TESTS = BUILD_DIR / "bin" / EXE


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def build():
    r = run(
        ["cmake", "--build", str(BUILD_DIR), "--target", "yamd_tests", "--parallel"],
        cwd=str(ROOT),
        timeout=600,
    )
    return r.returncode == 0, (r.stdout or "") + (r.stderr or "")


def case_fails(case):
    try:
        r = run([str(TESTS), "--filter", case], cwd=str(ROOT), timeout=300)
    except subprocess.TimeoutExpired:
        return True, "timed out (a runaway loop is still a caught mutation)"
    out = (r.stdout or "") + (r.stderr or "")
    return r.returncode != 0, out.strip().splitlines()[-1] if out.strip() else "(no output)"


def run_suite(mutations, files):
    """Runs `mutations` against `files`; returns the process exit code."""
    baseline = {}
    for rel in files:
        baseline[rel] = (ROOT / rel).read_bytes()

    results = []
    try:
        ok, out = build()
        if not ok:
            print("baseline does not build:")
            print(out[-2000:])
            return 1
        for case in sorted({m[4] for m in mutations}):
            fails, line = case_fails(case)
            if fails:
                print("BASELINE RED: %s -> %s" % (case, line))
                return 1
        print("baseline: green for every case the mutations target")
        print()

        for name, rel, old, new, case, why in mutations:
            path = ROOT / rel
            src = path.read_text(encoding="utf-8")
            if src.count(old) != 1:
                print("[%s] SKIP: pattern appears %d times, not 1" % (name, src.count(old)))
                results.append((name, "skip", ""))
                continue
            path.write_text(src.replace(old, new), encoding="utf-8", newline="\n")
            ok, out = build()
            if not ok:
                print("[%s] build failed (counts as caught)" % name)
                print(out[-800:])
                results.append((name, "caught(build)", why))
            else:
                fails, line = case_fails(case)
                print("[%s] %s: %s -> %s" % (name, "CAUGHT" if fails else "GREEN!", case, line))
                results.append((name, "caught" if fails else "GREEN", why))
            path.write_bytes(baseline[rel])
    finally:
        for rel, data in baseline.items():
            (ROOT / rel).write_bytes(data)
        build()

    print()
    green = [r for r in results if r[1] == "GREEN"]
    for name, state, why in results:
        print("  %-16s %-12s %s" % (name, state, why))
    print()
    print("%d mutations, %d caught, %d green" % (len(results), len(results) - len(green), len(green)))
    return 1 if green else 0
