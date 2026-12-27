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
            "design": cells[2],
            "level_mark": cells[3],
            "priority": cells[4],
            "milestone": cells[5],
        })
    return rows


def _matching_brace(src: str, open_idx: int) -> int:
    """Return index just past the closing brace, skipping strings/chars/comments."""
    depth = 0
    i = open_idx
    n = len(src)
    while i < n:
        c = src[i]
        if c in ('"', "'"):
            quote = c
            i += 1
            while i < n:
                if src[i] == "\\":
                    i += 2
                    continue
                if src[i] == quote:
                    i += 1
                    break
                i += 1
            continue
        if c == "/" and i + 1 < n and src[i + 1] == "/":
            nl = src.find("\n", i + 2)
            i = n if nl < 0 else nl + 1
            continue
        if c == "/" and i + 1 < n and src[i + 1] == "*":
            end = src.find("*/", i + 2)
            i = n if end < 0 else end + 2
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return -1


def extract_functions(src: str):
    # Map function name -> body text by brace matching (literal/comment aware).
    funcs = {}
    for m in re.finditer(r"^static\s+(?:void|int)\s+(\w+)\s*\([^;{}]*?\)\s*\{", src, re.M):
        end = _matching_brace(src, m.end() - 1)
        if end > m.end():
            funcs[m.group(1)] = src[m.start():end]
    return funcs


def parse_tests(tests_dir: Path):
    cases = []
    for f in sorted(tests_dir.glob("suite_*.c")):
        src = f.read_text(encoding="utf-8")
        funcs = extract_functions(src)
        for m in re.finditer(
            r'\{\s*"(TC-[A-Za-z0-9-]+)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*,\s*(\d+)\s*,\s*(\w+)\s*\}',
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


CASE_LINE_RE = re.compile(r"^\s+(TC-[A-Za-z0-9-]+)\s+L\d+\s")


def parse_run_log(path: Path):
    """Parse real yamd_tests output: '  TC-ID L<n> desc' headers and FAILED markers."""
    passed, failed = set(), set()
    if not path or not path.exists():
        return passed, failed
    current = None
    summary_ok = False
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = CASE_LINE_RE.match(line)
        if m:
            current = m.group(1)
            passed.add(current)
            continue
        s = line.strip()
        if current and (s.startswith("-> FAILED") or s.startswith("FAIL ")):
            failed.add(current)
            passed.discard(current)
        if re.search(r"\d+ cases, \d+ checks, 0 failed", s):
            summary_ok = True
    return passed, failed, summary_ok


# Verified partial-coverage caveats from function-body audits (explicit TC link
# verifies the tested behavior, not unimplemented sub-clauses listed here).
COVERAGE_NOTES = {
    "FR-FILE-002": "已测工作区根/目录树打开；“打开”对话框直接选文件夹未实现/未测",
    "FR-FILE-014": "已测拖入图片文件插入相对链接；文件树内拖动移动与非图片拖入未覆盖",
    "FR-FILE-017": "已测 Ctrl+P 当前工作区模糊匹配；最近文件与固定文件夹来源未实现",
    "FR-FILE-019": "已测恢复上次会话/文件与开关；独立“恢复文件夹/指定文件夹”模式未实现",
    "FR-FILE-021": "扩展名识别已测；默认扩展名可配置项未实现",
    "FR-FIND-001": "Ctrl+F/F3/Shift+F3/Esc 已测；回车/Shift+回车跳转未单独断言",
    "FR-FIND-002": "全词/正则/$1 分组/替换与撤销已测；区分大小写复选框未单独点选断言",
    "FR-FIND-003": "跨文件字面搜索/大小写/全词已测；全局搜索正则未实现",
    "FR-FIND-005": "词缀/大小写/所有格/学习词/右键替换等已测",
    "FR-WYS-003": "Ctrl+/ 切换与源码视图剪贴板已测；切换前后 scroll_y 数值未单独断言",
    "FR-WYS-007": "缩放三快捷键已测；macOS 捏合与可选 Ctrl+滚轮未单列断言",
    "FR-WYS-012": "有序/无序列表互转与快捷键已测；任务列表互转未单独断言",
    "FR-UI-002": "自定义主题 CSS/级联/热重载已测；“打开主题文件夹”按钮未实现",
    "FR-UI-004": "浅/深主题分别设置与切换已测；跟随系统明暗未实现",
    "FR-UI-005": "字体族与字号设置持久化已测；行距由主题控制、写作区宽度未单独断言",
    "FR-MD-006": "行内/参考/尖括号/裸网址/锚点链接已测；裸链接关闭开关未单独断言",
    "FR-MD-015": "脚注编号/文末列表/排版已测；悬停预览未实现",
    "FR-MD-018": "下标/上标/高亮/行内公式解析已测；独立开关默认关闭组合未逐项单测",
    "FR-MATH-005": "经“导出显示结果为图片”覆盖公式像素输出；非剪贴板位图接口",
    "FR-IMG-003": "本地相对图加载与像素缓存已测；按显示尺寸降采样未单列断言",
    "FR-IMG-005": "拖柄改宽/高与撤销已测；直接拖动缩放比例未实现",
    "FR-IMG-009": "PNG/JPEG/BMP/TGA/GIF/WebP/AVIF/SVG 像素样例已测；SVG 渐变/蒙版未单列夹具",
    "FR-IO-007": "外部命令导出（含变量模板/确认/超时取消）已测；外部命令导入方向未实现",
    "FR-IO-008": "主题 CSS 在 HTML/图片/PDF 导出着色已测；主题为共享字段（PDF 页无独立主题输入框）",
    "FR-CODE-009": "注释词法状态恢复与增量重扫一致性已测；括号配对状态未单列断言",
    # Closed in round 186; residual sub-item boundaries stated explicitly:
    "FR-WYS-006": "无边框全屏（F11）与窗口置顶已实现并测命令/标志/键位（TC-M11A-009）；多显示器不同 DPI 实窗视觉未自动截图比对",
    "FR-WYS-016": "无选区整行复制/剪切含换行并单次撤销已测（TC-M11A-001）",
    "FR-WYS-018": "冒号前缀 Emoji 补全弹窗与键盘导航/单次撤销已测（TC-M11A-006）；内置候选为常用 Emoji 子集而非 Unicode 全表",
    "FR-WYS-022": "代码块整块/选区自动缩进已实现并测（TC-M11A-010、m11_edit），为基础缩进规则而非 AST 级格式化",
    "FR-MD-004": "软换行/连续空格保留开关与 HTML 导出独立选项已测（TC-M11A-012）",
    "FR-TBL-007": "剪贴板 HTML 表格转 GFM 表格已测（TC-M11A-005）；rowspan/colspan 合并单元格不展开",
    "FR-TBL-008": "表格内选行与选单元格及快捷键已测（TC-M11A-010）",
    "FR-IMG-004": "网络图片默认关闭、全局开启与按文档三态覆盖已测（TC-M11A-014）；按文档开关经菜单项“Document remote images”，偏好面板仅保留全局开关",
    "FR-MATH-002": "行内公式默认关闭与 $...$ / \\(...\\) 开关解析及导出已测（TC-M11A-013）；新键写入 config.jsonc，偏好面板未新增复选框",
    "FR-MATH-003": "\\cancel/\\bcancel/\\bbox/\\binom/\\overline/\\underline 四路绘制已测（m11_math）；\\hat/\\vec 等其它重音命令未实现，\\underline 按简化框线绘制",
    "FR-DIA-001": "flowchart.js `st=>start:` 语法解析与渲染已测（m11_diag）",
    "FR-DIA-004": "类图/状态图/甘特图/饼图/ER 图解析与绘制已测（m11_diag TC-M11D-101..106），覆盖常用语法子集而非 Mermaid 全规范",
    "FR-DIA-007": "图表另存 SVG/PNG/JPG 已测（TC-M11D-005..008）",
    "FR-FILE-008": "回到最后保存版本（Revert）丢弃未保存修改并从磁盘重载已测（TC-M11A-008）",
    "FR-FILE-009": "三平台本地跨保存版本快照（settings 同级 versions/<key>/ 保留最新 20 份）已测（TC-M11A-016）；未做应用内版本时间线浏览面板（macOS 原生 Versions 由本地快照等价替代）",
    "FR-FILE-018": "最近文件记录/持久化/置顶/清除与 Windows 跳转列表（SHAddToRecentDocs）已接入并测（m11_recent、TC-M11A-007）",
    "FR-FIND-004": "字数/字符数/阅读速度及选区统计已测（TC-M11A-011），尾随 0.4s 空闲防抖避免大文档输入路径尖刺",
    "FR-CLIP-001": "复制同时写入纯文本/HTML/RTF 剪贴板 flavor 已测（TC-M11A-002）",
    "FR-CLIP-002": "复制为 Markdown/HTML 代码/无样式/纯文本四种命令已测（TC-M11A-003）",
    "FR-CLIP-003": "粘贴优先 HTML 转 Markdown、独立纯文本粘贴（Ctrl+Shift+V）与源码模式绕过已测（TC-M11A-004）",
    "FR-IO-009": "H1 前分页及 CSS page-break/break-* 强制分页在真实 PDF 输出已测（m11_pagebreak 5 例）",
    "FR-UI-007": "悬浮工具栏显示、真实鼠标点击 Bold 生效、取消选区/关闭开关隐藏已测（TC-M11A-015）；开关为 config.jsonc `selection_toolbar`（默认关）",
    "FR-UI-009": "主题 CSS 兼容性分析 API 与报告文本格式化已测（m11_theme 6 例）；偏好对话框内嵌报告页 UI 未加",
    "FR-SYS-001": "HKCU 免管理员 NSIS 脚本结构断言（TC-M11S-001）并在 makensis 可用时编译验证；CI Windows job 实跑 makensis + `/S` 安装 + 已装 `yamd.exe --version` + 同步 `/S` 卸载清理断言；本机无 NSIS 未实跑安装器；跳转列表由 SHAddToRecentDocs 写入",
    "FR-SYS-002": "本机为 Windows x64 原生验证；CI `macos-latest` 已实测派发 Apple Silicon arm64 宿主（日志 `uname -m: arm64`、`file` 与 `lipo` 确认 `yamd` 和 `yamd_tests` 均仅为 arm64 切片、`--version` 正常输出），并在该真 arm64 机器上原生运行全量测试通过（注：`macos-14` 标签在该账户池报 unsupported configuration 不可用，故标签用 `macos-latest` 但以 `uname -m`/`lipo` 实测结果为准），另有 TC-M11S-002 运行/编译架构一致性检查",
    "FR-SYS-004": "CPack TGZ/DEB 生成器配置已测（TC-M11S-003）；CI Linux job 构建 deb/tar.gz、解包运行并实跑 `sudo dpkg -i` 安装、`/usr/bin/yamd --version` 与 `dpkg -r` 卸载后文件消失断言；本机 Windows 未实装 Linux deb",
    "FR-SYS-006": "调试日志导出（运行日志环 + 崩溃备注小节 + 敏感字段脱敏）已测（m11_log 7 例）；崩溃备注为记录段而非原生 minidump 二进制文件",
}

# Reasons for S1 (●/◐) items without an explicit FR-linked test (verified gaps).
GAP_NOTES = {
}


def write_markdown(path: Path, linked, run_log: str, summary: dict, tests_cases):
    tc_desc = {c["id"]: c["desc"] for c in tests_cases}
    lines = [
        "# FR ↔ TC 追溯表（AC-M11-2 / 需求 S1）",
        "",
        "本文件由 `python tools/verify/m11_traceability.py --run-log <全量测试日志> --out <json> --md docs/verification/fr-tc-traceability.md` 生成，请勿手工改数字。",
        "",
        "- **显式关联**：仅当某测试用例注册描述或函数体内显式标注了该 FR 编号时才计入（不采用关键词猜测充当覆盖证据）。",
        f"- **运行日志**：`{run_log or '(未提供)'}`；关联 TC 必须在该全量运行日志中出现且无失败才算「通过」。",
        f"- **P0 门槛口径**（优先级 P0 且对标 ●/◐）：共 {summary['p0_gate_count']} 项，显式关联 TC {summary['p0_gate_explicit_linked']} 项，关联 TC 在全量日志通过 {summary['p0_gate_explicit_passing']} 项。",
        f"- **S1 全量口径**（对标 ●/◐ 全部项）：共 {summary['s1_full_count']} 项，显式关联 TC {summary['s1_full_explicit_linked']} 项，关联 TC 在全量日志通过 {summary['s1_full_explicit_passing']} 项。",
        f"- 注册 TC 总数：{summary['unique_tc_cases']}（其中含显式 FR 标注 {summary['cases_with_explicit_fr']} 个）。",
        "",
        "## 逐项追溯明细",
        "",
        "| FR | 优先级 | 对标 | 功能与行为 | 显式关联 TC（仅列 ID） | 全量通过 | 缺口 / 说明 |",
        "|---|---|---|---|---|---|---|",
    ]
    for r in linked:
        if not (r["level_mark"] in ("●", "◐") or r["priority"] == "P0"):
            continue
        tc_ids = r["explicit_tests"]
        if tc_ids and run_log:
            pass_ok = all(t in r["explicit_passing_tests"] for t in tc_ids) and not r["explicit_failed_tests"]
            tc_status = "是" if pass_ok else "部分/未通过"
        elif tc_ids:
            pass_ok = None
            tc_status = "未核日志"
        else:
            pass_ok = False
            tc_status = "无"
        tcs = ", ".join(tc_ids) if tc_ids else "—"
        if tc_ids:
            note = "显式 TC 覆盖"
            if r["id"] in COVERAGE_NOTES:
                note += "；" + COVERAGE_NOTES[r["id"]]
        else:
            note = "缺口：" + GAP_NOTES.get(r["id"], "未找到显式关联该 FR 的 TC（或未纳入 ●/◐ 对标范围）")
        note = note.replace("|", "\\|")
        feat = r["feature"].replace("|", "\\|").replace("\n", " ")
        lines.append(f"| {r['id']} | {r['priority']} | {r['level_mark']} | {feat} | {tcs} | {tc_status} | {note} |")
    lines += ["", "## 各关联 TC 描述索引", ""]
    used = sorted({t for r in linked for t in r["explicit_tests"]})
    for t in used:
        lines.append(f"- `{t}`：{tc_desc.get(t, '')}")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--matrix", default="docs/02-feature-matrix.md")
    ap.add_argument("--tests", default="tests")
    ap.add_argument("--run-log", default="")
    ap.add_argument("--out", required=True)
    ap.add_argument("--md", default="")
    args = ap.parse_args()

    rows = parse_matrix(Path(args.matrix))
    cases = parse_tests(Path(args.tests))
    linked = link_features(rows, cases)

    passed, failed, summary_ok = (set(), set(), False)
    if args.run_log:
        passed, failed, summary_ok = parse_run_log(Path(args.run_log))
    for r in linked:
        r["explicit_passing_tests"] = [t for t in r["explicit_tests"] if t in passed]
        r["explicit_failed_tests"] = [t for t in r["explicit_tests"] if t in failed]
        r["explicit_missing_from_log"] = [t for t in r["explicit_tests"] if t not in passed and t not in failed]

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
    p0_explicit_passing = sum(
        1 for r in p0_gate if r["explicit_tests"] and not r["explicit_failed_tests"] and not r["explicit_missing_from_log"]
    ) if args.run_log else 0
    s1_explicit_passing = sum(
        1 for r in s1_full if r["explicit_tests"] and not r["explicit_failed_tests"] and not r["explicit_missing_from_log"]
    ) if args.run_log else 0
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
        "p0_gate_explicit_passing": p0_explicit_passing,
        "p0_gate_any_candidate": sum(1 for r in p0_gate if r["linked_tests"]),
        "p0_gate_no_candidate": [r["id"] for r in p0_gate if not r["linked_tests"]],
        "s1_full_count": len(s1_full),
        "s1_full_explicit_linked": sum(1 for r in s1_full if r["explicit_tests"]),
        "s1_full_explicit_passing": s1_explicit_passing,
        "s1_full_no_candidate": [r["id"] for r in s1_full if not r["linked_tests"]],
        "run_log_summary_0_failed": summary_ok,
        "run_log_passed_cases": len(passed),
        "run_log_failed_cases": sorted(failed),
        "unique_tc_cases": len({c["id"] for c in cases}),
        "cases_with_explicit_fr": sum(1 for c in cases if c["explicit_frs"]),
        "unique_explicit_frs": len({fr for c in cases for fr in c["explicit_frs"]}),
        "items": linked,
    }
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    if args.md:
        write_markdown(Path(args.md), linked, args.run_log, result, cases)
    slim = {k: v for k, v in result.items() if k != "items"}
    print(json.dumps(slim, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
