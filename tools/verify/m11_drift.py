#!/usr/bin/env python3
"""Bounded resource-drift proxy using yamd_wys_fuzz soak mode (TC-NFR-005).

Runs `yamd_wys_fuzz --seconds N` continuously in an isolated temporary working
directory and samples WorkingSetSize, private bytes (PagefileUsage), handle
count and thread count with ctypes from outside the process. This is a bounded
proxy ONLY: a 300 s run does NOT prove NFR-MEM-007 (1 h) or NFR-MEM-008/011 (24 h).
"""
import argparse
import ctypes
import json
import subprocess
import tempfile
import time
from pathlib import Path

PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
PROCESS_VM_READ = 0x0010
SYNCHRONIZE = 0x00100000
TH32CS_SNAPTHREAD = 0x00000004


class PROCESS_MEMORY_COUNTERS_EX(ctypes.Structure):
    _fields_ = [
        ("cb", ctypes.c_ulong),
        ("PageFaultCount", ctypes.c_ulong),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
        ("PrivateUsage", ctypes.c_size_t),
    ]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [
        ("dwSize", ctypes.c_ulong),
        ("cntUsage", ctypes.c_ulong),
        ("th32ThreadID", ctypes.c_ulong),
        ("th32OwnerProcessID", ctypes.c_ulong),
        ("tpBasePri", ctypes.c_long),
        ("tpDeltaPri", ctypes.c_long),
        ("dwFlags", ctypes.c_ulong),
    ]


def sample_process(pid: int):
    k32 = ctypes.windll.kernel32
    psapi = ctypes.windll.psapi
    h = k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ | SYNCHRONIZE, False, pid)
    if not h:
        return None
    try:
        pmc = PROCESS_MEMORY_COUNTERS_EX()
        pmc.cb = ctypes.sizeof(pmc)
        ws = priv = None
        if psapi.GetProcessMemoryInfo(ctypes.c_void_p(h), ctypes.byref(pmc), pmc.cb):
            ws = pmc.WorkingSetSize
            priv = pmc.PagefileUsage
        hc = ctypes.c_ulong(0)
        handles = None
        if k32.GetProcessHandleCount(ctypes.c_void_p(h), ctypes.byref(hc)):
            handles = hc.value
        snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
        threads = 0
        if snap and snap != -1:
            try:
                te = THREADENTRY32()
                te.dwSize = ctypes.sizeof(te)
                ok = k32.Thread32First(ctypes.c_void_p(snap), ctypes.byref(te))
                while ok:
                    if te.th32OwnerProcessID == pid:
                        threads += 1
                    te.dwSize = ctypes.sizeof(te)
                    ok = k32.Thread32Next(ctypes.c_void_p(snap), ctypes.byref(te))
            finally:
                k32.CloseHandle(ctypes.c_void_p(snap))
        return {
            "working_set_mb": round(ws / (1024 * 1024), 3) if ws is not None else None,
            "private_mb": round(priv / (1024 * 1024), 3) if priv is not None else None,
            "handles": handles,
            "threads": threads,
        }
    finally:
        k32.CloseHandle(ctypes.c_void_p(h))


def median(vals):
    s = sorted(v for v in vals if v is not None)
    return round(s[len(s) // 2], 3) if s else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default="build-release/bin/yamd_wys_fuzz.exe")
    ap.add_argument("--seconds", type=int, default=300)
    ap.add_argument("--sample-sec", type=float, default=15.0)
    ap.add_argument("--seed", type=int, default=20261224)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    log_path = out_path.with_suffix(".log")
    samples = []
    with tempfile.TemporaryDirectory(prefix="yamd-drift-") as tmp, open(log_path, "w", encoding="utf-8") as lf:
        t0 = time.monotonic()
        proc = subprocess.Popen(
            [str(Path(args.exe).resolve()), "--seconds", str(args.seconds), "--seed", str(args.seed)],
            cwd=tmp, stdout=lf, stderr=subprocess.STDOUT,
        )
        next_sample = t0 + 2.0
        end_time = t0 + args.seconds + 30
        while time.monotonic() < end_time:
            now = time.monotonic()
            if now >= next_sample:
                s = sample_process(proc.pid)
                if s is not None:
                    s["t_s"] = round(now - t0, 2)
                    samples.append(s)
                    print(f"t={s['t_s']}s ws={s['working_set_mb']}MB priv={s['private_mb']}MB "
                          f"handles={s['handles']} threads={s['threads']}", flush=True)
                next_sample = now + args.sample_sec
            if proc.poll() is not None:
                break
            time.sleep(0.5)
        rc = proc.poll()
        if rc is None:
            proc.terminate()
            try:
                proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
            rc = proc.returncode
        wall = time.monotonic() - t0

    ws_vals = [s["working_set_mb"] for s in samples]
    pv_vals = [s["private_mb"] for s in samples]
    k = max(1, len(samples) // 5)  # first / last 20% of samples
    ws_first, ws_last = median(ws_vals[:k]), median(ws_vals[-k:])
    pv_first, pv_last = median(pv_vals[:k]), median(pv_vals[-k:])
    ws_growth = round((ws_last - ws_first) / ws_first * 100, 3) if ws_first else None
    pv_growth = round((pv_last - pv_first) / pv_first * 100, 3) if pv_first else None

    text = log_path.read_text(encoding="utf-8", errors="replace") if log_path.exists() else ""
    summary = {
        "note": "Bounded proxy only; NOT a 1h (NFR-MEM-007) or 24h (NFR-MEM-008/011) soak.",
        "exe": args.exe,
        "target_seconds": args.seconds,
        "wall_s": round(wall, 2),
        "exit_code": rc,
        "clean_no_failure": ("no failure" in text) and rc == 0,
        "sample_count": len(samples),
        "ws_first20pct_median_mb": ws_first,
        "ws_last20pct_median_mb": ws_last,
        "ws_drift_pct": ws_growth,
        "private_first20pct_median_mb": pv_first,
        "private_last20pct_median_mb": pv_last,
        "private_drift_pct": pv_growth,
        "handles_first_last": [samples[0]["handles"], samples[-1]["handles"]] if samples else None,
        "threads_first_last": [samples[0]["threads"], samples[-1]["threads"]] if samples else None,
        "log_tail": text[-800:],
        "samples": samples,
    }
    out_path.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps({k: v for k, v in summary.items() if k != "samples"}, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
