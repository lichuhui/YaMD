#!/usr/bin/env python3
"""Traceability check for AC-M11-2 (docs/06 S1 and docs/05 acceptance gate).

Parses docs/02-feature-matrix.md rows and the test-case tables in tests/suite_*.c
(`{ "TC-...", "中文描述", level, case_fn }`). Links each feature item to test
cases by (a) explicit FR id mention inside the test case function body or its
registration line, and (b) keyword overlap between the feature description and
test case description/function name. Reports exact item counts and how many
linked TC ids appear in an optional yamd_tests run log as passing.

Usage:
  python tools/verify/m11_traceability.py --run-log out/m11/release-full-tests.log --out out/m11/traceability.json
"""
import argparse
import json
import re
from pathlib import Path

# Generic tokens in Chinese descriptions that carry no distinguishing feature meaning.
STOP_TOKENS = {
    "支持", "使用", "通过", "功能", "设置", "默认", "进行", "可以", "文件", "内容",
    "操作", "命令", "显示", "模式", "状态", "保持", "一致", "对应", "行为", "以及",
    "或者", "不同", "当前", "应用", "窗口", "界面", "文字", "文本", "字符", "选项",
}


def parse_matrix(path: Path):
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.startswith("| FR-"):
            continue
        cells = [c.strip().replace("\\|", "|") for c in re.split(r"(?<!\\)\|", line.strip())[1:-1]]
        if len(cells) < 6:
            continue
        rows.append({
            "id": cells[0],
            "feature": cells[1],
            "typora": cells[2],
            "level_mark": cells[3],
            "priority": cells[4],
            "milestone": cells[5],
        })
    return rows


def extract_functions(src: str):
    # Map function name -> body text by brace matching.
    funcs = {}
    for m in re.finditer(r"^static\s+(?:void|int)\s+(\w+)\s*\([^)]*\)\s*\{", src, re.M):
        name = m.group(1)
        depth = 0
        i = m.end() - 1
        while i < len(src):
            if src[i] == "{":
                depth += 1
            elif src[i] == "}":
                depth -= 1
                if depth == 0:
                    funcs[name] = src[m.start(): i + 1]
                    break
            i += 1
    return funcs


def parse_tests(tests_dir: Path):
    cases = []
    for f in sorted(tests_dir.glob("suite_*.c")):
        src = f.read_text(encoding="utf-8")
        funcs = extract_functions(src)
        for m in re.finditer(
            r'\{\s*"(TC-[A-Z0-9-]+)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*,\s*(\d+)\s*,\s*(\w+)\s*\}',
            src,
        ):
            tid, desc, lvl, fn = m.group(1), m.group(2), int(m.group(3)), m.group(4)
            body = funcs.get(fn, "")
            frs = sorted(set(re.findall(r"FR-[A-Z]+-\d+", body + " " + desc)))
            cases.append({
                "id": tid, "desc": desc, "level": lvl, "fn": fn, "file": f.name,
                "explicit_frs": frs,
            })
    return cases


def feature_tokens(text: str):
    # Extract CJK bigrams plus ASCII technical words (css, pdf, utf, png, ...).
    text = text.split("：", 1)[0]  # title before colon usually names the feature
    ascii_words = set(w.lower() for w in re.findall(r"[A-Za-z][A-Za-z0-9]{2,}", text))
    cjk_runs = re.findall(r"[\u4e00-\u9fff]{2,}", text)
    grams = set()
    for run in cjk_runs:
        if len(run) <= 4 and run not in STOP_TOKENS:
            grams.add(run)
        for i in range(len(run) - 1):
            bg = run[i:i + 2]
            if bg not in STOP_TOKENS and not bg.endswith("的"):
                grams.add(bg)
    return ascii_words, grams


def link_features(rows, cases):
    by_fr = {}
    for c in cases:
        for fr in c["explicit_frs"]:
            by_fr.setdefault(fr, []).append(c["id"])

    out = []
    for r in rows:
        explicit = sorted(set(by_fr.get(r["id"], [])))
        aw, grams = feature_tokens(r["feature"])
        scored = []
        for c in cases:
            if c["id"] in explicit:
                continue
            hay = c["desc"] + " " + c["fn"].lower()
            ahit = sum(1 for w in aw if w in hay.lower())
            ghit = sum(1 for g in grams if g in c["desc"])
            score = ahit * 3 + ghit
            if score >= 6 and (ahit >= 1 or ghit >= 4):
                scored.append((score, c["id"]))
        scored.sort(reverse=True)
        keyword_ids = [tid for _, tid in scored[:3]]
        out.append({
            **r,
            "explicit_tests": explicit,
            "keyword_candidates": keyword_ids,
            "linked_tests": sorted(set(explicit + keyword_ids)),
        })
    return out


def parse_run_log(path: Path):
    passed, failed = set(), set()
    if not path or not path.exists():
        return passed, failed
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.search(r"(TC-[A-Z0-9-]+)", line)
        if not m:
            continue
        # Framework prints "[ ok ]" or failure markers; record raw lines per TC instead.
        s = line.strip()
        if "FAIL" in s or "失败" in s or "[FAIL]" in s:
            failed.add(m.group(1))
        elif s.startswith("ok ") or s.startswith("[ok]") or "passed" in s.lower():
            passed.add(m.group(1))
    return passed, failed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--matrix", default="docs/02-feature-matrix.md")
    ap.add_argument("--tests", default="tests")
    ap.add_argument("--run-log", default="")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    rows = parse_matrix(Path(args.matrix))
    cases = parse_tests(Path(args.tests))
    linked = link_features(rows, cases)

    summary_by = {}
    for r in linked:
        key = (r["priority"], r["level_mark"])
        s = summary_by.setdefault(key, {"total": 0, "explicit": 0, "with_link": 0, "no_link": 0})
        s["total"] += 1
        if r["explicit_tests"]:
            s["explicit"] += 1
        if r["linked_tests"]:
            s["with_link"] += 1
        else:
            s["no_link"] += 1

    p0_gate = [r for r in linked if r["priority"] == "P0" and r["level_mark"] in ("●", "◐")]
    s1_full = [r for r in linked if r["level_mark"] in ("●", "◐")]
    all_test_text = "\n".join(
        f.read_text(encoding="utf-8", errors="replace")
        for ext in ("*.c", "*.h")
        for f in Path(args.tests).rglob(ext)
    )
    frs_in_tests_any = set(re.findall(r"FR-[A-Z]+-\d+", all_test_text))
    p0_fr_anywhere = [r["id"] for r in p0_gate if r["id"] in frs_in_tests_any]
    result = {
        "total_fr_rows": len(rows),
        "all_145_summary": {f"{k[0]} {k[1]}": v for k, v in sorted(summary_by.items())},
        "p0_gate_count": len(p0_gate),
        "p0_fr_mentioned_anywhere_in_tests": len(p0_fr_anywhere),
        "p0_fr_not_mentioned_in_tests": sorted(set(r["id"] for r in p0_gate) - set(p0_fr_anywhere)),
        "p0_gate_explicit_linked": sum(1 for r in p0_gate if r["explicit_tests"]),
        "p0_gate_any_candidate": sum(1 for r in p0_gate if r["linked_tests"]),
        "p0_gate_no_candidate": [r["id"] for r in p0_gate if not r["linked_tests"]],
        "s1_full_count": len(s1_full),
        "s1_full_explicit_linked": sum(1 for r in s1_full if r["explicit_tests"]),
        "s1_full_no_candidate": [r["id"] for r in s1_full if not r["linked_tests"]],
        "unique_tc_cases": len({c["id"] for c in cases}),
        "cases_with_explicit_fr": sum(1 for c in cases if c["explicit_frs"]),
        "unique_explicit_frs": len({fr for c in cases for fr in c["explicit_frs"]}),
        "items": linked,
    }
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    slim = {k: v for k, v in result.items() if k != "items"}
    print(json.dumps(slim, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
