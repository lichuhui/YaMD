#!/usr/bin/env python3
"""Bounded mutation-testing sample over clean core files (NFR-MAINT-003 proxy).

Safety rules:
- Only uses files that are clean vs HEAD (`git diff` and `git diff --cached` empty)
  so uncommitted work can never be touched by tools/mutate/runner.py.
- Passes ONLY the exact touched file list for the selected mutations to run_suite.
- Uses YAMD_BUILD passed by caller (an isolated build dir, never build-release).

Note: run_suite returns exit code 1 when >=1 mutation survives (stays green);
that is a measured mutation result, not a script crash. This is a bounded sample
of N mutations, NOT the full core-module mutation score required by NFR-MAINT-003.
"""
import argparse
import contextlib
import importlib.util
import io
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MUT_DIR = ROOT / "tools" / "mutate"
ALLOWED_FILES = [
    "src/core/md.c", "src/core/doc.c", "src/core/md_block.c", "src/core/md_inline.c",
    "src/core/utf8.c", "src/core/grapheme.c", "src/core/encoding.c", "src/core/format.c",
]


def is_clean(rel: str) -> bool:
    p = subprocess.run(["git", "diff", "--quiet", "HEAD", "--", rel], cwd=ROOT)
    q = subprocess.run(["git", "diff", "--cached", "--quiet", "--", rel], cwd=ROOT)
    untracked = subprocess.run(["git", "ls-files", "--error-unmatch", rel], cwd=ROOT, capture_output=True).returncode == 0
    return p.returncode == 0 and q.returncode == 0 and untracked


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--max", type=int, default=12)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    sys.path.insert(0, str(MUT_DIR))
    clean_files = {f for f in ALLOWED_FILES if is_clean(f)}
    print("clean eligible files:", sorted(clean_files))

    per_file = {}
    for py in sorted(MUT_DIR.glob("mutate*.py")):
        spec = importlib.util.spec_from_file_location(py.stem, py)
        mod = importlib.util.module_from_spec(spec)
        try:
            spec.loader.exec_module(mod)
        except Exception:
            continue
        muts = getattr(mod, "MUTATIONS", None)
        if not isinstance(muts, list):
            continue
        for m in muts:
            if not (isinstance(m, tuple) and len(m) == 6):
                continue
            name, rel, old, new, case, why = m
            if rel not in clean_files or not isinstance(case, str):
                continue
            if not (case.startswith("TC-MD-") or case.startswith("TC-TXT-")):
                continue
            src = (ROOT / rel).read_text(encoding="utf-8")
            if src.count(old) != 1:
                continue
            per_file.setdefault(rel, []).append(m)

    selected = []
    round_idx = 0
    while len(selected) < args.max:
        added = 0
        for rel in sorted(per_file):
            if round_idx < len(per_file[rel]) and len(selected) < args.max:
                selected.append(per_file[rel][round_idx])
                added += 1
        if added == 0:
            break
        round_idx += 1

    files = sorted({m[1] for m in selected})
    print(f"selected {len(selected)} mutations across {len(files)} files:", files, flush=True)
    if not selected:
        Path(args.out).write_text(json.dumps({"error": "no mutations selected"}), encoding="utf-8")
        return 2

    import runner  # tools/mutate/runner.py
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = runner.run_suite(selected, files)
    text = buf.getvalue()
    print(text)

    m = re.findall(r"(\d+) mutations, (\d+) caught, (\d+) green", text)
    summary = {
        "note": "Bounded mutation sample on clean core files; NOT the full NFR-MAINT-003 suite.",
        "selected": len(selected),
        "files": files,
        "mutations": [{"name": x[0], "file": x[1], "case": x[4], "why": x[5]} for x in selected],
        "runner_exit_code": rc,
        "parsed_summary": [list(map(int, g)) for g in m],
        "log_tail": text[-4000:],
    }
    out = Path(args.out)
    out.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
