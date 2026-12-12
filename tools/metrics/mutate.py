#!/usr/bin/env python3
"""Deterministic mutation runner for the Markdown core, designed for small
batches so an interactive session never waits on one long command.

Safety properties learned from the two freezes:
  * every build/test runs at below-normal priority;
  * builds are capped with CMAKE_BUILD_PARALLEL_LEVEL=2;
  * a timed-out test is killed with taskkill /T /F, not just by killing the
    parent (the test binary starts child processes);
  * the source is snapshotted under .box-agent-scratch/mutation-backup and
    restored by the next invocation if a previous run was interrupted;
  * results are appended to a JSONL file, so a run can be resumed in batches.

    python tools/metrics/mutate.py --mutants 50 --skip 0 --seed 42
"""
import argparse
import json
import os
import random
import re
import signal
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FILES = ["src/core/md.c", "src/core/md_block.c", "src/core/md_inline.c"]
BACKUP_DIR = ROOT / ".box-agent-scratch" / "mutation-backup"
DEFAULT_RESULTS = ROOT / ".box-agent-scratch" / "mutation-results.jsonl"
DEFAULT_EQUIVALENT = ROOT / "tools" / "metrics" / "md_inline_equivalent.txt"
OPS = [
    ("==", "!="),
    ("!=", "=="),
    ("<=", "<"),
    (">=", ">"),
    ("&&", "||"),
    ("||", "&&"),
    ("return 1;", "return 0;"),
    ("return 0;", "return 1;"),
]

BACKUP = {}
_restoring = False


def restore_pending():
    """Recover a source tree left mutated by a previous, killed run."""
    if not BACKUP_DIR.exists():
        return
    for target in (ROOT / name for name in FILES):
        saved = BACKUP_DIR / target.name
        if saved.exists():
            target.write_bytes(saved.read_bytes())
            saved.unlink()
    BACKUP_DIR.rmdir()


def restore_all():
    global _restoring
    if _restoring:
        return
    _restoring = True
    for path, data in BACKUP.items():
        path.write_bytes(data)
    if BACKUP_DIR.exists():
        for path in BACKUP_DIR.iterdir():
            path.unlink()
        BACKUP_DIR.rmdir()
    _restoring = False


def on_signal(_signum, _frame):
    restore_all()
    sys.exit(130)


def candidates(path):
    text = path.read_text(encoding="utf-8")
    out = []
    in_block = False
    for lineno, line in enumerate(text.splitlines(keepends=True), 1):
        stripped = line.lstrip()
        if in_block or stripped.startswith("/*") or stripped.startswith("*"):
            if "*/" in line:
                in_block = False
            elif stripped.startswith("/*") and "*/" not in line:
                in_block = True
            continue
        if "#" in stripped or '"' in line or "'" in line or "//" in line:
            continue
        for old, new in OPS:
            start = 0
            while True:
                pos = line.find(old, start)
                if pos < 0:
                    break
                out.append((lineno, pos, old, new))
                start = pos + len(old)
    return out


def flags():
    if os.name != "nt":
        return 0
    return 0x00004000 | 0x00000200  # BELOW_NORMAL_PRIORITY_CLASS | CREATE_NEW_PROCESS_GROUP


def kill_tree(pid):
    if os.name == "nt":
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)],
                       capture_output=True, text=True)
    else:
        try:
            os.killpg(os.getpgid(pid), signal.SIGKILL)
        except OSError:
            pass


def run_limited(cmd, cwd, timeout, env=None):
    proc = subprocess.Popen(cmd, cwd=cwd, shell=True, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, text=True, errors="replace",
                            creationflags=flags(), env=env)
    try:
        out, err = proc.communicate(timeout=timeout)
        return proc.returncode, out, err, False
    except subprocess.TimeoutExpired:
        kill_tree(proc.pid)
        try:
            out, err = proc.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            out = err = ""
        return -999, out, err, True



def load_equivalent(path):
    keys = set()
    if not path or not path.exists():
        return keys
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            keys.add(line)
    return keys


def report(results_path, equivalent):
    latest = {}
    if not results_path.exists():
        print(f"missing {results_path}")
        return 2
    for line in results_path.read_text(encoding="utf-8").splitlines():
        try:
            row = json.loads(line)
        except ValueError:
            continue
        latest[row["key"]] = row["status"]
    rows = [(k, v) for k, v in latest.items() if k not in equivalent]
    counts = {"killed": 0, "survived": 0, "timeout": 0, "invalid": 0}
    by_file = {}
    for key, status in rows:
        name = key.split(":", 1)[0]
        c = by_file.setdefault(name, {"total": 0, "killed": 0, "survived": 0, "timeout": 0})
        c["total"] += 1
        if status == "timeout":
            counts["timeout"] += 1
            c["timeout"] += 1
        elif status in ("survived", "killed"):
            counts[status] += 1
            c[status] += 1
        else:
            counts["invalid"] += 1
    valid = counts["killed"] + counts["survived"] + counts["timeout"]
    score = (100.0 * (counts["killed"] + counts["timeout"]) / valid) if valid else 0.0
    print(f"results={results_path} excluded_equivalent={len(latest) - len(rows)} "
          f"valid={valid} killed={counts['killed']} survived={counts['survived']} "
          f"timeout={counts['timeout']} invalid={counts['invalid']} score={score:.1f}%")
    for name in sorted(by_file):
        c = by_file[name]
        s2 = 100.0 * (c["killed"] + c["timeout"]) / c["total"] if c["total"] else 0.0
        print(f"  {name}: total={c['total']} killed={c['killed']} survived={c['survived']} "
              f"timeout={c['timeout']} score={s2:.1f}%")
    return 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mutants", type=int, default=50)
    parser.add_argument("--skip", type=int, default=0)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--file", choices=FILES, help="only mutate one source file")
    parser.add_argument("--only", help="only keys matching this regular expression")
    parser.add_argument("--build-cmd", default=r".box-agent-scratch\build.bat yamd_tests")
    parser.add_argument("--test-cmd", default=r"build\bin\yamd_tests.exe")
    parser.add_argument("--results", type=Path, default=DEFAULT_RESULTS)
    parser.add_argument("--equivalent", type=Path, default=DEFAULT_EQUIVALENT)
    parser.add_argument("--report-only", action="store_true")
    args = parser.parse_args()

    equivalent = load_equivalent(args.equivalent)
    if args.report_only:
        return report(args.results, equivalent)

    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGTERM, on_signal)
    restore_pending()

    sites = []
    selected = [args.file] if args.file else FILES
    for name in selected:
        path = ROOT / name
        for lineno, col, old, new in candidates(path):
            key = f"{path.name}:{lineno}:{col}:{old}->{new}"
            if key not in equivalent:
                sites.append((path, lineno, col, old, new))
    random.Random(args.seed).shuffle(sites)
    if args.only:
        sites = [s for s in sites if re.search(args.only, f"{s[0].name}:{s[1]}:{s[2]}:{s[3]}->{s[4]}")]
    sites = sites[args.skip:args.skip + args.mutants]
    if not sites:
        print("no mutation sites")
        return 2

    args.results.parent.mkdir(parents=True, exist_ok=True)
    seen = set()
    if args.results.exists():
        for line in args.results.read_text(encoding="utf-8").splitlines():
            try:
                seen.add(json.loads(line)["key"])
            except (ValueError, KeyError):
                pass

    for path in {s[0] for s in sites}:
        BACKUP[path] = path.read_bytes()
    BACKUP_DIR.mkdir(parents=True, exist_ok=True)
    for path, data in BACKUP.items():
        (BACKUP_DIR / path.name).write_bytes(data)

    env = dict(os.environ, CMAKE_BUILD_PARALLEL_LEVEL="2")
    counts = {"killed": 0, "survived": 0, "invalid": 0, "timeout": 0}
    try:
        for index, (path, lineno, col, old, new) in enumerate(sites, 1):
            key = f"{path.name}:{lineno}:{col}:{old}->{new}"
            if key in seen:
                continue
            lines = BACKUP[path].decode("utf-8").splitlines(keepends=True)
            line = lines[lineno - 1]
            if line[col:col + len(old)] != old:
                status = "invalid"
            else:
                lines[lineno - 1] = line[:col] + new + line[col + len(old):]
                path.write_text("".join(lines), encoding="utf-8", newline="")
                rc, out, err, timed_out = run_limited(args.build_cmd, ROOT, 120, env)
                if timed_out or rc != 0:
                    status = "build-fail"
                else:
                    trc, tout, terr, timed_out = run_limited(args.test_cmd, ROOT,
                                                             args.timeout, env)
                    if timed_out:
                        status = "timeout"
                    elif trc == 0:
                        status = "survived"
                    else:
                        status = "killed"
                path.write_bytes(BACKUP[path])
            if status == "build-fail":
                counts["invalid"] += 1
            elif status == "timeout":
                counts["killed"] += 1
                counts["timeout"] += 1
            elif status == "invalid":
                counts["invalid"] += 1
            else:
                counts[status] += 1
            with args.results.open("a", encoding="utf-8") as f:
                f.write(json.dumps({"key": key, "status": status}, ensure_ascii=False) + "\n")
            print(f"{args.skip + index}/{args.skip + len(sites)} {status.upper()} "
                  f"{path.name}:{lineno} {old}->{new}")
    finally:
        restore_all()
        run_limited(args.build_cmd, ROOT, 120, env)

    valid = counts["killed"] + counts["survived"]
    score = (100.0 * counts["killed"] / valid) if valid else 0.0
    print(f"skip={args.skip} batch={len(sites)} valid={valid} "
          f"killed={counts['killed']} survived={counts['survived']} "
          f"invalid={counts['invalid']} timeouts={counts['timeout']} score={score:.1f}%")
    return 0 if valid and score >= 70.0 else 1


if __name__ == "__main__":
    sys.exit(main())
