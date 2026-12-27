#!/usr/bin/env python3
"""Measure NFR-MEM-001..004 on real yamd.exe processes with isolated APPDATA.

Reports Private Working Set ("Working Set - Private" PDH counter, the Windows
metric docs/05-nfr.md 5.2.3 specifies), total Working Set and Private Bytes,
sampled after --settle-sec seconds (default 60 per NFR 5.2.3). Each round
starts one process per scenario concurrently (minimized, no focus steal) and
computes median and max across --rounds independent rounds.

Usage:
  python tools/verify/m11_mem_nfr.py [--bin-dir build-release/bin]
      [--rounds 5] [--settle-sec 60] [--out out/m11/mem_nfr.json]
      [--renderer auto|software]   # default: leave CUI_RENDERER unset (CUI AUTO)
"""
import argparse
import ctypes as c
import json
import os
import statistics
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
pdh = c.windll.pdh
psapi = c.windll.psapi
k32 = c.windll.kernel32

PDH_FMT_DOUBLE = 0x00000200
PDH_RETRY = 0x800007D2


class PMC(c.Structure):
    _fields_ = [("cb", c.c_uint32), ("PageFaultCount", c.c_uint32),
                ("PeakWorkingSetSize", c.c_size_t), ("WorkingSetSize", c.c_size_t),
                ("QuotaPeakPagedPoolUsage", c.c_size_t), ("QuotaPagedPoolUsage", c.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", c.c_size_t), ("QuotaNonPagedPoolUsage", c.c_size_t),
                ("PagefileUsage", c.c_size_t), ("PeakPagefileUsage", c.c_size_t)]


class FmtVal(c.Structure):
    _fields_ = [("CStatus", c.c_ulong), ("d", c.c_double)]


pdh.PdhOpenQueryW.argtypes = [c.c_wchar_p, c.c_size_t, c.POINTER(c.c_void_p)]
pdh.PdhEnumObjectItemsW.argtypes = [c.c_wchar_p, c.c_wchar_p, c.c_wchar_p, c.c_wchar_p,
    c.POINTER(c.c_ulong), c.c_wchar_p, c.POINTER(c.c_ulong), c.c_ulong, c.c_ulong]
pdh.PdhAddCounterW.argtypes = [c.c_void_p, c.c_wchar_p, c.c_ulong, c.POINTER(c.c_void_p)]
pdh.PdhCollectQueryData.argtypes = [c.c_void_p]
pdh.PdhGetFormattedCounterValue.argtypes = [c.c_void_p, c.c_ulong, c.c_void_p, c.c_void_p]
pdh.PdhCloseQuery.argtypes = [c.c_void_p]
psapi.GetProcessMemoryInfo.argtypes = [c.c_void_p, c.c_void_p, c.c_uint32]
k32.OpenProcess.argtypes = [c.c_uint32, c.c_int, c.c_uint32]
k32.CloseHandle.argtypes = [c.c_void_p]


def read_pws_by_pid(pids):
    """Return {pid: private_working_set_bytes} for the given PIDs via CIM."""
    if not pids:
        return {}
    id_list = ",".join(str(int(p)) for p in pids)
    cmd = (
        "$ids=@(" + id_list + "); "
        "Get-CimInstance Win32_PerfFormattedData_PerfProc_Process | "
        "Where-Object { $ids -contains [int]$_.IDProcess } | "
        "Select-Object IDProcess,WorkingSetPrivate | ConvertTo-Json -Compress"
    )
    for _ in range(3):
        cp = subprocess.run(["powershell", "-NoProfile", "-Command", cmd],
                            capture_output=True, text=True, timeout=45)
        txt = (cp.stdout or "").strip()
        if txt.startswith("{") or txt.startswith("["):
            arr = json.loads(txt)
            if isinstance(arr, dict):
                arr = [arr]
            out = {}
            for item in arr:
                if item.get("IDProcess") and item.get("WorkingSetPrivate") is not None:
                    out[int(item["IDProcess"])] = int(item["WorkingSetPrivate"])
            if out:
                return out
        time.sleep(1)
    return {}


def sample(pid, pws_map):
    h = k32.OpenProcess(0x0400 | 0x0010, False, pid)
    if not h:
        return None
    pmc = PMC()
    pmc.cb = c.sizeof(PMC)
    ok = psapi.GetProcessMemoryInfo(h, c.byref(pmc), pmc.cb)
    k32.CloseHandle(h)
    if not ok:
        return None
    pws = pws_map.get(pid)
    return {
        "ws_mb": round(pmc.WorkingSetSize / 1048576.0, 2),
        "pws_mb": round(pws / 1048576.0, 2) if pws is not None else None,
        "priv_bytes_mb": round(pmc.PagefileUsage / 1048576.0, 2),
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default="build-release/bin")
    ap.add_argument("--rounds", type=int, default=5)
    ap.add_argument("--settle-sec", type=int, default=60)
    ap.add_argument("--renderer", choices=["auto", "software"], default="auto")
    ap.add_argument("--out", default="out/m11/mem_nfr.json")
    args = ap.parse_args()

    bin_dir = (ROOT / args.bin_dir).resolve()
    exe = bin_dir / "yamd.exe"
    datasets = {
        "empty": None,
        "D-S": ROOT / "out/m11/data/D-S.md",
        "D-M": ROOT / "out/m11/data/D-M.md",
        "D-L": ROOT / "out/m11/data/D-L.md",
    }
    dl_size = datasets["D-L"].stat().st_size
    # NFR-MEM budgets in MiB (1024^2); D-L also check decimal MB interpretation in report
    budgets = {
        "empty": {"max_mb": 30.0, "median_mb": 25.0},
        "D-S": {"max_mb": 35.0},
        "D-M": {"max_mb": 60.0},
        "D-L": {"max_mb": round(min(15 * dl_size, 200 * 1048576.0) / 1048576.0, 2), "file_bytes": dl_size},
    }

    iso_root = (ROOT / args.out).resolve().parent / ("iso_mem_nfr_" + args.renderer)
    base_env = dict(os.environ)
    if args.renderer == "software":
        base_env["CUI_RENDERER"] = "software"
    else:
        base_env.pop("CUI_RENDERER", None)

    rounds_data = []
    for r in range(args.rounds):
        procs = {}
        for name, doc in datasets.items():
            iso = iso_root / f"r{r}" / name
            (iso / "Roaming").mkdir(parents=True, exist_ok=True)
            (iso / "Local").mkdir(parents=True, exist_ok=True)
            (iso / "cwd").mkdir(parents=True, exist_ok=True)
            env = dict(base_env, APPDATA=str(iso / "Roaming"), LOCALAPPDATA=str(iso / "Local"))
            st = subprocess.STARTUPINFO()
            st.dwFlags |= 1
            st.wShowWindow = 7  # SW_SHOWMINNOACTIVE
            p = subprocess.Popen([str(exe)] + ([str(doc)] if doc else []),
                                 env=env, cwd=str(iso / "cwd"), startupinfo=st)
            procs[name] = p
        t0 = time.monotonic()
        while time.monotonic() - t0 < args.settle_sec:
            time.sleep(min(2.0, max(0.2, args.settle_sec - (time.monotonic() - t0))))
        pws_map = read_pws_by_pid([p.pid for p in procs.values()])
        snap = {}
        for name, p in procs.items():
            snap[name] = sample(p.pid, pws_map) or {}
        rounds_data.append(snap)
        for p in procs.values():
            try:
                p.terminate()
                p.wait(timeout=10)
            except Exception:
                pass
        time.sleep(2)
        print(f"round {r+1}/{args.rounds}: " + json.dumps({k: (v.get("pws_mb"), v.get("ws_mb")) for k, v in snap.items()}), flush=True)

    summary = {}
    for name in datasets:
        s = {}
        for key in ("pws_mb", "ws_mb", "priv_bytes_mb"):
            vals = [rd[name][key] for rd in rounds_data if rd[name].get(key) is not None]
            s[key] = {"median": round(statistics.median(vals), 2) if vals else None,
                      "min": min(vals) if vals else None,
                      "max": max(vals) if vals else None,
                      "all": vals}
        b = budgets[name]
        metric = s["pws_mb"]
        if name == "empty":
            ok = metric["median"] is not None and metric["median"] <= b["median_mb"] and metric["max"] <= b["max_mb"]
        else:
            ok = metric["median"] is not None and metric["median"] <= b["max_mb"]
        s["budget"] = b
        s["pws_pass"] = ok
        summary[name] = s
        print(name, "PWS median/max MB:", metric["median"], metric["max"], "WS median:", s["ws_mb"]["median"],
              "budget", b, "PASS" if ok else "FAIL", flush=True)

    result = {
        "renderer_arg": args.renderer,
        "cui_renderer_env": base_env.get("CUI_RENDERER"),
        "settle_sec": args.settle_sec,
        "rounds": args.rounds,
        "metric": "Private Working Set (Working Set - Private) median/max across rounds; ws_mb is total resident set (MiB)",
        "summary": summary,
        "rounds_data": rounds_data,
    }
    out_path = (ROOT / args.out).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(result, indent=2), encoding="utf-8")
    print("WROTE", out_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
