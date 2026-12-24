#!/usr/bin/env python3
"""Run fault-injection, roundtrip, recovery, OOM-safety and D-P checks for M11.

Invokes Release yamd_tests (timing assertions enabled) on selected test IDs
and measures yamd_open_bench on the six D-P pathological datasets. Captures
raw logs and writes a JSON summary.

Usage:
  python tools/verify/m11_fault_run.py [--bin-dir build-release/bin]
      [--out out/m11/fault] [--data-dir out/m11/data]
"""
import argparse
import datetime as dt
import json
import os
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

FILTERS = [
    # TC-NFR-007 / NFR-STAB-009..013 fault matrix
    ("fault-write-fail", "TC-FILE-M0-004"),
    ("fault-replace-fail", "TC-FILE-M0-006"),
    ("fault-kill-mid-save", "TC-FILE-003"),
    ("fault-readonly-dir", "TC-FILE-004"),
    ("fault-disk-full", "TC-FILE-005"),
    ("fault-network-and-lock", "TC-FILE-025"),
    ("fault-external-autoreload", "TC-FILE-006"),
    ("fault-external-conflict", "TC-FILE-007"),
    ("fault-export-html-atomic", "TC-IO-001"),
    ("fault-export-pdf-atomic", "TC-IO-003"),
    ("fault-export-img-atomic", "TC-IO-007"),
    ("fault-close-prompts", "TC-FILE-035"),
    # Recovery / S5 / NFR-PERF-034
    ("recovery-snapshot-kill", "TC-FILE-008"),
    ("recovery-writer-ui-budget", "TC-FILE-024"),
    # TC-NFR-008 / NFR-PERF-036 roundtrip byte identity
    ("roundtrip-unmodified", "TC-FILE-M0-001"),
    ("roundtrip-lossless-matrix", "TC-FILE-002"),
    ("roundtrip-one-edit", "TC-FILE-026"),
    ("roundtrip-encoding-matrix", "TC-TXT-014-EOL"),
    ("roundtrip-legacy-encodings", "TC-TXT-014"),
    # D-P complexity limit and OOM allocation-failure safety
    ("complexity-limit", "TC-MD-LIMIT"),
    ("oom-md-alloc-fail", "TC-MD-ALLOC-FAIL"),
    ("oom-md-alloc-ret", "TC-MD-ALLOC-RET"),
    ("oom-md-block-guard", "TC-MD-BLOCK-GUARD"),
    ("oom-text-alloc", "TC-TXT-M1-OOM"),
    ("oom-encoding-alloc", "TC-TXT-014-OOM"),
    ("regex-pathological-100ms", "TC-FIND-003"),
    # Crash-fixture recovery tests
    ("recovery-crash-fixture", "TC-FILE-009"),
]


def run_cmd(label, argv, log_dir, env, timeout=300):
    t0 = time.monotonic()
    log_path = log_dir / f"{label}.log"
    timed_out = False
    try:
        proc = subprocess.Popen([str(a) for a in argv], cwd=str(ROOT), env=env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, encoding="utf-8", errors="replace")
        try:
            out, err = proc.communicate(timeout=timeout)
            rc = proc.returncode
        except subprocess.TimeoutExpired:
            timed_out = True
            if os.name == "nt":
                subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"], capture_output=True)
            else:
                proc.kill()
            out, err = proc.communicate()
            rc = -9
    except Exception as exc:  # noqa: BLE001
        out, err, rc = "", repr(exc), -1
    wall = round(time.monotonic() - t0, 3)
    log_path.write_text(
        f"$ {' '.join(str(a) for a in argv)}\nexit={rc} timed_out={timed_out} wall_s={wall}\n"
        f"--- stdout ---\n{out}\n--- stderr ---\n{err}\n", encoding="utf-8")
    json_lines = []
    for line in out.splitlines():
        s = line.strip()
        if s.startswith("{") and s.endswith("}"):
            try:
                json_lines.append(json.loads(s))
            except json.JSONDecodeError:
                pass
    summary_lines = [l for l in out.splitlines()
                     if ("cases" in l and ("pass" in l or "fail" in l) or "checks" in l)]
    return {
        "label": label, "exit": rc, "timed_out": timed_out, "wall_s": wall,
        "json": json_lines, "summary_lines": summary_lines[-6:],
        "log": str(log_path.relative_to(ROOT)),
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default="build-release/bin")
    ap.add_argument("--out", default="out/m11/fault")
    ap.add_argument("--data-dir", default="out/m11/data")
    args = ap.parse_args()

    bin_dir = (ROOT / args.bin_dir).resolve()
    out = (ROOT / args.out).resolve()
    data = (ROOT / args.data_dir).resolve()
    log_dir = out / "logs"
    log_dir.mkdir(parents=True, exist_ok=True)
    tests_exe = bin_dir / ("yamd_tests.exe" if os.name == "nt" else "yamd_tests")
    bench_exe = bin_dir / ("yamd_open_bench.exe" if os.name == "nt" else "yamd_open_bench")

    env = dict(os.environ)
    env.pop("YAMD_TEST_TIMING", None)  # keep timing assertions active

    results = []
    for label, tc in FILTERS:
        r = run_cmd(label, [tests_exe, "--filter", tc], log_dir, env)
        r["test_id"] = tc
        results.append(r)
        print(f"{label} ({tc}): exit={r['exit']} wall={r['wall_s']}s {r['summary_lines']}", flush=True)

    dp_results = []
    for f in sorted(data.glob("D-P*")):
        r = run_cmd(f"dp-open-{f.name}", [bench_exe, str(f), "3"], log_dir, env, timeout=120)
        dp_results.append(r)
        first_json = r["json"][0] if r["json"] else {}
        print(f"dp {f.name}: exit={r['exit']} wall={r['wall_s']}s "
              f"first={first_json.get('first_frame_median_ms')} ready={first_json.get('ready_median_ms')}",
              flush=True)

    power = subprocess.run(["powercfg", "/getactivescheme"], capture_output=True, text=True).stdout.strip()
    summary = {
        "generated_at": dt.datetime.now().isoformat(timespec="seconds"),
        "power_scheme": power,
        "tests": results,
        "dp_open": dp_results,
        "tests_passed": sum(1 for r in results if r["exit"] == 0),
        "tests_total": len(results),
        "dp_passed": sum(1 for r in dp_results if r["exit"] == 0),
        "dp_total": len(dp_results),
    }
    (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"FAULT_SUMMARY tests={summary['tests_passed']}/{summary['tests_total']} dp={summary['dp_passed']}/{summary['dp_total']}")


if __name__ == "__main__":
    raise SystemExit(main())
