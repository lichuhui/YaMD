#!/usr/bin/env python3
"""Run YaMD's Release benchmark executables and L6 perf tests sequentially.

Collects raw stdout/stderr logs and machine/power metadata for the M11
verification report (docs/05 NFR-PERF, docs/06 TC-NFR-001). Never edits any
baseline file or source file.

Usage:
  python tools/verify/m11_bench_run.py [--bin-dir build-release/bin]
      [--out out/m11/bench] [--data-dir out/m11/data]
"""
import argparse
import datetime as dt
import json
import os
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def run_cmd(label, argv, log_dir, cwd, env, timeout=900):
    t0 = time.monotonic()
    log_path = log_dir / f"{label}.log"
    timed_out = False
    try:
        proc = subprocess.Popen(
            [str(a) for a in argv], cwd=str(cwd), env=env,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            encoding="utf-8", errors="replace",
        )
        try:
            out, err = proc.communicate(timeout=timeout)
            rc = proc.returncode
        except subprocess.TimeoutExpired:
            timed_out = True
            if os.name == "nt":
                subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                               capture_output=True)
            else:
                proc.kill()
            out, err = proc.communicate()
            rc = -9
    except Exception as exc:  # noqa: BLE001
        out, err, rc = "", str(exc), -1
    wall_s = round(time.monotonic() - t0, 3)
    log_path.write_text(
        f"$ {' '.join(str(a) for a in argv)}\nexit={rc} timed_out={timed_out} wall_s={wall_s}\n"
        f"--- stdout ---\n{out}\n--- stderr ---\n{err}\n",
        encoding="utf-8",
    )
    json_lines = []
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("{") and line.endswith("}"):
            try:
                json_lines.append(json.loads(line))
            except json.JSONDecodeError:
                pass
    return {
        "label": label, "argv": [str(a) for a in argv], "exit": rc,
        "timed_out": timed_out, "wall_s": wall_s, "json": json_lines,
        "stdout_tail": out.strip().splitlines()[-8:],
        "log": str(log_path.relative_to(ROOT)),
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default="build-release/bin")
    ap.add_argument("--out", default="out/m11/bench")
    ap.add_argument("--data-dir", default="out/m11/data")
    args = ap.parse_args()

    bin_dir = (ROOT / args.bin_dir).resolve()
    out = (ROOT / args.out).resolve()
    data = (ROOT / args.data_dir).resolve()
    log_dir = out / "logs"
    tmp_dir = out / "tmp"
    for d in (out, log_dir, tmp_dir, data):
        d.mkdir(parents=True, exist_ok=True)

    env = dict(os.environ)
    env.pop("YAMD_TEST_TIMING", None)  # timing assertions must stay active

    results = []
    power_scheme = subprocess.run(["powercfg", "/getactivescheme"], capture_output=True,
                                  text=True).stdout.strip()
    bat = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         "(Get-CimInstance Win32_Battery | Select-Object -First 1 -ExpandProperty BatteryStatus)"],
        capture_output=True, text=True).stdout.strip()

    def run(label, exe, *argv, cwd=None, timeout=900):
        exe_path = bin_dir / (exe + (".exe" if os.name == "nt" else ""))
        r = run_cmd(label, [exe_path, *argv], log_dir, cwd or ROOT, env, timeout)
        results.append(r)
        print(f"{label}: exit={r['exit']} wall={r['wall_s']}s", flush=True)

    for kind in ("D-S", "D-M", "D-L", "D-XL"):
        f = data / f"{kind}.md"
        if not f.exists():
            run(f"gen-{kind}", "yamd_dataset", "--kind", kind, "--seed", "1", "--out", f)

    run("yamd_bench_gate", "yamd_bench", "--baseline",
        str(ROOT / "tests/data/bench-baseline-windows.tsv"), "--max-regression", "25")

    for kind, reps in (("D-S", 10), ("D-M", 10), ("D-L", 10), ("D-XL", 3)):
        run(f"open-{kind}", "yamd_open_bench", data / f"{kind}.md", str(reps))

    for kind in ("D-S", "D-M", "D-L"):
        run(f"edit-{kind}", "yamd_edit_bench", data / f"{kind}.md", "10000")

    for kind in ("D-M", "D-L"):
        run(f"scroll-{kind}", "yamd_scroll_bench", data / f"{kind}.md", "3600")
        run(f"scroll-raster-{kind}", "yamd_scroll_bench", data / f"{kind}.md", "3600", "--raster")

    for kind in ("D-M", "D-L"):
        run(f"export-{kind}", "yamd_export_bench", data / f"{kind}.md", "5")

    run("save-10m", "yamd_save_bench", "10", "10", cwd=tmp_dir)
    run("recovery-1m", "yamd_recovery_bench", "1", "10", cwd=tmp_dir)
    run("highlight-5000", "yamd_highlight_bench", "50")
    run("math-html-render", "yamd_render_bench", "50", "30")

    for tc in ("TC-LAY-013", "TC-LAY-014", "TC-IO-014", "TC-WYS-018", "TC-CODE-005", "TC-INFRA-005"):
        run(f"test-{tc}", "yamd_tests", "--filter", tc, timeout=900)

    summary = {
        "generated_at": dt.datetime.now().isoformat(timespec="seconds"),
        "power_scheme": power_scheme,
        "battery_status": bat,
        "bin_dir": str(bin_dir),
        "results": results,
    }
    (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2),
                                      encoding="utf-8")
    failed = [r["label"] for r in results if r["exit"] != 0]
    print(f"TOTAL={len(results)} NONZERO_EXIT={len(failed)} {failed}")
    return 0 if not failed else 1


if __name__ == "__main__":
    raise SystemExit(main())
