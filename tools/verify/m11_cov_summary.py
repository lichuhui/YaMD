#!/usr/bin/env python3
"""Aggregate LCOV line and branch coverage into explicit NFR-MAINT-001/002 buckets.

Line coverage = count(DA hits > 0) / count(DA lines).
Branch coverage = count(BRDA taken not in {'-', '0', ''}) / count(BRDA lines)
(consistent with m2-coverage.md rule where '-' or '0' are uncovered).
Outputs both explicit six-category groups AND full directory totals
(src/core, src/service, src/shell) so grouping choices cannot hide anything.
"""
import argparse
import json
from pathlib import Path

GROUPS = {
    "core_解析": ["src/core/md.c", "src/core/md_block.c", "src/core/md_inline.c",
                  "src/core/md_html.c", "src/core/md_ref.c"],
    "core_文本模型": ["src/core/doc.c", "src/core/model.c", "src/core/edit_rules.c",
                      "src/core/format.c", "src/core/table.c", "src/core/cmd.c",
                      "src/core/utf8.c", "src/core/text_util.c", "src/core/grapheme.c",
                      "src/core/encoding.c"],
    "core_布局": ["src/core/layout.c", "src/core/display.c", "src/core/lazy.c",
                  "src/core/render.c", "src/core/math.c", "src/core/visual_svg.c",
                  "src/core/font.c", "src/core/font_chain.c", "src/core/font_file.c",
                  "src/core/glyph_cache.c", "src/core/canvas.c", "src/core/raster.c",
                  "src/core/syntax.c", "src/core/theme.c"],
    "core_序列化": ["src/service/io.c", "src/service/file.c", "src/service/recovery.c",
                    "src/service/session.c"],
    "core_配置": ["src/service/settings.c", "src/service/keymap.c", "src/service/i18n.c",
                  "src/service/theme.c"],
}
CORE_FILES = None  # computed below for full src/core + service serialization/config/io rules


def parse_lcov(path: Path):
    files = {}
    sf = None
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if raw.startswith("SF:"):
            p = raw[3:].strip().replace("\\", "/")
            idx = p.find("src/")
            sf = p[idx:] if idx >= 0 else p
            files.setdefault(sf, {"lines": set(), "hit_lines": set(), "br_total": 0, "br_hit": 0})
        elif sf is not None and raw.startswith("DA:"):
            parts = raw[3:].split(",")
            ln, hits = int(parts[0]), int(parts[1])
            files[sf]["lines"].add(ln)
            if hits > 0:
                files[sf]["hit_lines"].add(ln)
        elif sf is not None and raw.startswith("BRDA:"):
            taken = raw[5:].split(",")[3]
            files[sf]["br_total"] += 1
            if taken not in ("-", "0", ""):
                files[sf]["br_hit"] += 1
    return files


def agg(files, paths):
    lh = ln = bh = bt = 0
    present = 0
    for p in paths:
        d = files.get(p)
        if not d:
            continue
        present += 1
        ln += len(d["lines"])
        lh += len(d["hit_lines"])
        bt += d["br_total"]
        bh += d["br_hit"]
    return {
        "files_present": present,
        "line_cov_pct": round(lh * 100.0 / ln, 2) if ln else None,
        "lines_hit": lh, "lines_total": ln,
        "branch_cov_pct": round(bh * 100.0 / bt, 2) if bt else None,
        "branches_hit": bh, "branches_total": bt,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lcov", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    files = parse_lcov(Path(args.lcov))
    core_files = sorted(p for p in files if p.startswith("src/core/"))
    service_files = sorted(p for p in files if p.startswith("src/service/"))
    shell_files = sorted(p for p in files if p.startswith("src/shell/"))

    io_cfg = [
        "src/service/export_docx.c", "src/service/export_epub.c", "src/service/export_external.c",
        "src/service/export_latex.c", "src/service/export_mediawiki.c", "src/service/export_odt.c",
        "src/service/export_rtf.c", "src/service/export_util.c", "src/service/pdf.c",
        "src/service/image_export.c", "src/service/image.c", "src/service/image_jpeg.c",
        "src/service/import.c", "src/service/import_common.c", "src/service/import_docx.c",
        "src/service/import_epub.c", "src/service/import_html.c", "src/service/import_latex.c",
        "src/service/import_opml.c", "src/service/import_rst.c", "src/service/import_dokuwiki.c",
        "src/service/import_mediawiki.c", "src/service/import_org.c", "src/service/import_textile.c",
        "src/core/png.c", "src/core/zip.c", "src/core/zlib.c", "src/core/inflate.c",
    ]
    # Six-group aggregate over the explicitly listed six groups (overlaps allowed? None overlap here).
    six_union = []
    for v in list(GROUPS.values()) + [io_cfg]:
        six_union.extend(v)
    six_union = sorted(set(six_union))

    groups = {name: agg(files, lst) for name, lst in GROUPS.items()}
    groups["core_导入导出"] = agg(files, io_cfg)
    groups["六组并集合计(去重)"] = agg(files, six_union)
    groups["目录_全部src_core"] = agg(files, core_files)
    groups["目录_全部src_service"] = agg(files, service_files)
    groups["目录_全部src_core加src_service"] = agg(files, core_files + service_files)
    groups["界面层_全部src_shell"] = agg(files, shell_files)

    per_file = {
        p: {
            "line_cov_pct": round(len(d["hit_lines"]) * 100.0 / len(d["lines"]), 2) if d["lines"] else None,
            "lines_hit": len(d["hit_lines"]), "lines_total": len(d["lines"]),
            "branch_cov_pct": round(d["br_hit"] * 100.0 / d["br_total"], 2) if d["br_total"] else None,
            "branches_hit": d["br_hit"], "branches_total": d["br_total"],
        }
        for p, d in sorted(files.items()) if p.startswith("src/")
    }
    result = {
        "note": "All yamd_tests cases run with YAMD_TEST_TIMING=0 (timing budgets disabled for coverage build).",
        "summary": groups,
        "per_file": per_file,
    }
    out = Path(args.out)
    out.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    for k, v in groups.items():
        print(f"{k}: 行={v['line_cov_pct']}% ({v['lines_hit']}/{v['lines_total']}) 分支={v['branch_cov_pct']}% ({v['branches_hit']}/{v['branches_total']}) files={v['files_present']}")


if __name__ == "__main__":
    main()
