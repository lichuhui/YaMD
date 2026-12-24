#!/usr/bin/env python3
"""Measure real yamd.exe startup proxy and 60s-settled memory/handles/threads.

Isolates APPDATA and LOCALAPPDATA for every spawned editor process and checks
the user's real %APPDATA%\\YaMD folder is untouched. On Windows uses
CREATE_MINIMIZED startup via STARTUPINFO so editor windows do not steal focus.

Writes JSON to --out. Never edits repository baselines or user configuration.

Usage:
  python tools/verify/m11_startup_mem.py [--bin-dir build-release/bin]
      [--out out/m11/startup_mem.json] [--settle-sec 60]
"""
import argparse
import ctypes
import json
import math
import os
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def pct(sorted_vals, p):
    if not sorted_vals:
        return None
    idx = min(len(sorted_vals) - 1, max(0, math.ceil(p / 100.0 * len(sorted_vals)) - 1))
    return round(sorted_vals[idx], 3)


def stats(vals):
    s = sorted(vals)
    return {
        "n": len(s), "min": round(s[0], 3) if s else None,
        "p50": pct(s, 50), "p95": pct(s, 95), "p99": pct(s, 99),
    }


def snapshot_tree(path):
    p = Path(path)
    if not p.exists():
        return {"exists": False, "entries": {}}
    entries = {}
    for f in p.rglob("*"):
        try:
            st = f.stat()
            entries[str(f.relative_to(p))] = (st.st_size, st.st_mtime_ns)
        except OSError:
            pass
    return {"exists": True, "entries": entries}


def measure_startup(pid):
    k32 = ctypes.windll.kernel32
    PROCESS_MEMORY_COUNTERS = ctypes.c_ulonglong * 10
    buf = (ctypes.c_ulonglong * 12)()
    # Use psapi GetProcessMemoryInfo via ctypes structure
    class PMC(ctypes.Structure):
        _fields_ = [("cb", ctypes.c_uint32), ("PageFaultCount", ctypes.c_uint32),
                    ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                    ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                    ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                    ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]
    pmc = PMC()
    pmc.cb = ctypes.sizeof(PMC)
    psapi = ctypes.windll.psapi
    h = k32.OpenProcess(0x0400 | 0x0010, False, pid)  # QUERY_INFORMATION | VM_READ
    if not h:
        return None
    ws = priv = None
    try:
        if psapi.GetProcessMemoryInfo(ctypes.c_void_p(h), ctypes.byref(pmc), pmc.cb):
            ws = pmc.WorkingSetSize
            priv = pmc.PagefileUsage  # private bytes (commit charge of process)
    finally:
        k32.CloseHandle(ctypes.c_void_p(h))
    # Handles and threads via PowerShell CIM for the exact process
    out = subprocess.run(
        ["powershell", "-NoProfile", "-Command",
         f"$p=Get-Process -Id {pid} -ErrorAction SilentlyContinue; "
         "if($p){\"$($p.HandleCount),$($p.Threads.Count)\"}"],
        capture_output=True, text=True).stdout.strip()
    handles = threads = None
    if "," in out:
        a, b = out.split(",", 1)
        try:
            handles, threads = int(a.strip()), int(b.strip())
        except ValueError:
            pass
    return {
        "working_set_bytes": ws,
        "private_bytes": priv,
        "working_set_mb": round(ws / 1048576.0, 2) if ws else None,
        "private_mb": round(priv / 1048576.0, 2) if priv else None,
        "handles": handles, "threads": threads,
    }


def launch_hidden(yamd_exe, args_list, env, cwd):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= 1  # STARTF_USESHOWWINDOW
    startup.wShowWindow = 7  # SW_SHOWMINNOACTIVE
    p = subprocess.Popen([str(yamd_exe)] + [str(a) for a in args_list],
                         env=env, cwd=str(cwd), startupinfo=startup)
    return p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default="build-release/bin")
    ap.add_argument("--out", default="out/m11/startup_mem.json")
    ap.add_argument("--settle-sec", type=int, default=60)
    args = ap.parse_args()

    bin_dir = (ROOT / args.bin_dir).resolve()
    yamd_exe = bin_dir / "yamd.exe"
    measure_exe = bin_dir / "yamd_measure.exe"
    startup_exe = bin_dir / "yamd_startup.exe"
    out_path = (ROOT / args.out).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    user_appdata_before = snapshot_tree(os.environ.get("APPDATA", "") + r"\YaMD")

    result = {"user_appdata_before_snapshot_count": len(user_appdata_before["entries"])}

    # 1. CUI shell window first frame: GPU default and software renderer
    for label, extra in (("cui_window_gpu", []), ("cui_window_software", ["--software"])):
        vals = []
        for _ in range(50):
            r = subprocess.run([str(startup_exe), "--frames", "1", *extra],
                               capture_output=True, text=True, timeout=30)
            for line in r.stdout.splitlines():
                if line.strip().startswith("{"):
                    try:
                        obj = json.loads(line)
                        if obj.get("first_frame_ms") is not None:
                            vals.append(float(obj["first_frame_ms"]))
                    except json.JSONDecodeError:
                        pass
        result[label] = {**stats(vals), "samples": vals[:5]}
        print(label, result[label]["p50"], result[label]["p99"], flush=True)

    # 2. Real yamd.exe CreateProcess -> WaitForInputIdle proxy (yamd_measure)
    for label, extra in (("app_measure_empty", []), ("app_measure_ds", [str(ROOT / "out/m11/data/D-S.md")])):
        first_vals, ws_vals = [], []
        iso = out_path.parent / "iso_measure" / label
        iso.mkdir(parents=True, exist_ok=True)
        env = dict(os.environ)
        env["APPDATA"] = str(iso / "Roaming")
        env["LOCALAPPDATA"] = str(iso / "Local")
        Path(env["APPDATA"]).mkdir(parents=True, exist_ok=True)
        Path(env["LOCALAPPDATA"]).mkdir(parents=True, exist_ok=True)
        for _ in range(50):
            r = subprocess.run([str(measure_exe), "run", str(yamd_exe), *extra],
                               capture_output=True, text=True, timeout=30, env=env)
            import re
            for line in r.stdout.splitlines():
                m1 = re.search(r'"first_frame_ms":([0-9.]+)', line)
                m2 = re.search(r'"working_set_kb":(\d+)', line)
                if m1:
                    first_vals.append(float(m1.group(1)))
                if m2:
                    ws_vals.append(int(m2.group(1)) / 1024.0)
        result[label] = {"startup_ms": stats(first_vals), "early_working_set_mb": stats(ws_vals)}
        print(label, result[label]["startup_ms"], flush=True)

    # 3. 60s-settled real editor memory for empty, D-S, D-M, D-L (run concurrently, isolated env)
    procs = {}
    datasets = {
        "empty": None,
        "D-S": ROOT / "out/m11/data/D-S.md",
        "D-M": ROOT / "out/m11/data/D-M.md",
        "D-L": ROOT / "out/m11/data/D-L.md",
    }
    iso_root = out_path.parent / "iso_steady"
    for name, doc in datasets.items():
        iso = iso_root / name
        (iso / "Roaming").mkdir(parents=True, exist_ok=True)
        (iso / "Local").mkdir(parents=True, exist_ok=True)
        env = dict(os.environ)
        env["APPDATA"] = str(iso / "Roaming")
        env["LOCALAPPDATA"] = str(iso / "Local")
        cwd = iso / "cwd"
        cwd.mkdir(parents=True, exist_ok=True)
        args_list = [str(doc)] if doc else []
        p = launch_hidden(yamd_exe, args_list, env, cwd)
        procs[name] = p
    # Sample trajectory at 20s intervals up to settle-sec
    trajectory = {k: [] for k in datasets}
    t_start = time.monotonic()
    for mark in (10, 30, args.settle_sec):
        wait_left = mark - (time.monotonic() - t_start)
        if wait_left > 0:
            time.sleep(wait_left)
        for name, p in procs.items():
            m = measure_startup(p.pid)
            if m:
                m["t_s"] = round(time.monotonic() - t_start, 1)
                trajectory[name].append(m)
    result["steady_memory"] = {}
    for name, samples in trajectory.items():
        last = samples[-1] if samples else None
        result["steady_memory"][name] = {"last": last, "trajectory": samples}
        print("steady", name, last, flush=True)
    for p in procs.values():
        try:
            p.terminate()
            p.wait(timeout=10)
        except Exception:
            pass

    time.sleep(1)
    user_appdata_after = snapshot_tree(os.environ.get("APPDATA", "") + r"\YaMD")
    result["user_appdata_unchanged"] = (user_appdata_before == user_appdata_after)
    result["remaining_yamd_processes"] = [
        line for line in subprocess.run(["tasklist", "/FI", "IMAGENAME eq yamd.exe", "/FO", "CSV"],
                                        capture_output=True, text=True).stdout.splitlines()
        if "yamd.exe" in line.lower()
    ]

    out_path.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    print("WROTE", out_path, "USER_APPDATA_UNCHANGED", result["user_appdata_unchanged"])


if __name__ == "__main__":
    raise SystemExit(main())
