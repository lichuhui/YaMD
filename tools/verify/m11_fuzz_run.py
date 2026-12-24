#!/usr/bin/env python3
"""Parallel sharded fuzz driver for M11 (TC-NFR-004, NFR-STAB-002/003 proxy).

Each shard runs with a distinct seed and its own wall-clock timeout. Crashes
(non-zero exit) and timeouts are counted separately. Never reports partial
runs as the 1e8 / 24h release gate unless counts/duration actually meet it.

Usage:
  python tools/verify/m11_fuzz_run.py --fuzzers md_fuzz:100000000 --shards 16
      --out out/m11/fuzz-release --label release
  # sanitizer build example:
  python tools/verify/m11_fuzz_run.py --bin-dir build-san2/bin \
      --fuzzers md_fuzz:3200000 --shards 16 --out out/m11/fuzz-asan \
      --label asan_ubsan --sanitizers
"""
import argparse
import datetime as dt
import json
import os
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def run_one(exe, iterations, seed, timeout_s, log_path, env):
    t0 = time.monotonic()
    timed_out = False
    proc = subprocess.Popen(
        [str(exe), "--iterations", str(iterations), "--seed", str(seed)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        encoding="utf-8", errors="replace", env=env, cwd=str(ROOT),
    )
    try:
        out, err = proc.communicate(timeout=timeout_s)
        rc = proc.returncode
    except subprocess.TimeoutExpired:
        timed_out = True
        if os.name == "nt":
            subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"], capture_output=True)
        else:
            proc.kill()
        out, err = proc.communicate()
        rc = -9
    wall = time.monotonic() - t0
    log_path.write_text(
        f"$ {exe} --iterations {iterations} --seed {seed}\n"
        f"exit={rc} timed_out={int(timed_out)} wall_s={wall:.3f}\n"
        f"--- stdout ---\n{out}\n--- stderr ---\n{err}\n",
        encoding="utf-8",
    )
    return {"seed": seed, "iterations": iterations, "exit": rc, "timed_out": timed_out,
            "wall_s": round(wall, 3), "log": str(log_path.relative_to(ROOT)),
            "tail": (out.strip().splitlines() + err.strip().splitlines())[-4:]}


def run_fuzzer(bin_dir, name, total, shards, out_dir, env, timeout_s, seed_base):
    exe = bin_dir / f"yamd_{name}{'.exe' if os.name == 'nt' else ''}"
    per = total // shards
    rem = total % shards
    log_dir = out_dir / f"{name}-logs"
    log_dir.mkdir(parents=True, exist_ok=True)

    t0 = time.monotonic()
    procs = []
    # Launch all shards concurrently with threads to manage timeouts cleanly
    import concurrent.futures
    results = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=shards) as pool:
        futures = []
        for i in range(shards):
            iters = per + (1 if i < rem else 0)
            futures.append(pool.submit(run_one, exe, iters, seed_base + i,
                                       timeout_s, log_dir / f"shard-{i:02d}.log", env))
        for f in futures:
            results.append(f.result())
    wall = round(time.monotonic() - t0, 3)
    crashed = sum(1 for r in results if not r["timed_out"] and r["exit"] != 0)
    timeouts = sum(1 for r in results if r["timed_out"])
    done_iters = sum(r["iterations"] for r in results if r["exit"] == 0)
    rec = {
        "fuzzer": name, "planned_iterations": total, "completed_iterations": done_iters,
        "shards": shards, "wall_s": wall, "throughput_per_s": round(done_iters / max(wall, 1e-3), 1),
        "crashed_shards": crashed, "timeout_shards": timeouts,
        "exit_codes": sorted(set(r["exit"] for r in results)),
        "sample_tails": results[0]["tail"],
    }
    print(f"FUZZ {name}: planned={total} completed={done_iters} wall={wall}s "
          f"rate={rec['throughput_per_s']}/s crashes={crashed} timeouts={timeouts}", flush=True)
    return rec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default="build-release/bin")
    ap.add_argument("--fuzzers", nargs="+", required=True, help="name:total_iterations")
    ap.add_argument("--shards", type=int, default=16)
    ap.add_argument("--timeout", type=int, default=900, help="per-shard timeout seconds")
    ap.add_argument("--seed-base", type=int, default=2026122400)
    ap.add_argument("--out", required=True)
    ap.add_argument("--label", default="release")
    ap.add_argument("--sanitizers", action="store_true")
    args = ap.parse_args()

    bin_dir = (ROOT / args.bin_dir).resolve()
    out_dir = (ROOT / args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    env = dict(os.environ)
    if args.sanitizers:
        env["ASAN_OPTIONS"] = "halt_on_error=1:abort_on_error=1:detect_leaks=0"
        env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")

    summary = {"label": args.label, "started_at": dt.datetime.now().isoformat(timespec="seconds"),
               "bin_dir": str(bin_dir), "sanitizers": args.sanitizers, "runs": []}
    seed = args.seed_base
    for spec in args.fuzzers:
        name, total_s = spec.split(":")
        rec = run_fuzzer(bin_dir, name, int(total_s), args.shards, out_dir, env,
                         args.timeout, seed)
        summary["runs"].append(rec)
        seed += 100000
    (out_dir / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2),
                                         encoding="utf-8")


if __name__ == "__main__":
    raise SystemExit(main())
