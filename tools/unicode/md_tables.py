#!/usr/bin/env python3
"""Regenerates the data tables used by the Markdown kernel.

    python tools/unicode/md_tables.py

Outputs, all under src/core/:

  md_entities.inc  HTML 5 named character references (semicolon form only)
  md_unicode.inc   Unicode punctuation/symbol and whitespace ranges
  md_casefold.inc  simple case folding for link-label normalization
  md_emoji.inc     :alias: table from tools/unicode/gemoji_aliases.json

The Unicode tables follow the version of Python's unicodedata that runs this
script; CommonMark's tests are written against Unicode 17.0.0, which is what
Python 3.14 ships.
"""
import html.entities
import json
import os
import sys
import unicodedata

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "src", "core")

# CJK characters for the CJK-friendly CommonMark emphasis amendment
# (tats-u/markdown-cjk-friendly, ranges.md, Unicode 18): East Asian Width
# W/F/H excluding default-emoji-presentation characters, plus Hangul. Kept as
# the published range list because Python's unicodedata does not expose the
# emoji-presentation or Script properties directly.
CJK_RANGES = [
    (0x1100, 0x11FF), (0x20A9, 0x20A9), (0x2329, 0x232A), (0x2630, 0x2637),
    (0x268A, 0x268F), (0x2E80, 0x2E99), (0x2E9B, 0x2EF3), (0x2F00, 0x2FD5),
    (0x2FF0, 0x303E), (0x3041, 0x3096), (0x3099, 0x30FF), (0x3105, 0x312F),
    (0x3131, 0x318E), (0x3190, 0x31E5), (0x31EF, 0x321E), (0x3220, 0x3247),
    (0x3250, 0xA48C), (0xA490, 0xA4C6), (0xA960, 0xA97C), (0xAC00, 0xD7A3),
    (0xD7B0, 0xD7C6), (0xD7CB, 0xD7FB), (0xF900, 0xFAFF), (0xFE10, 0xFE19),
    (0xFE30, 0xFE52), (0xFE54, 0xFE66), (0xFE68, 0xFE6B), (0xFF01, 0xFFBE),
    (0xFFC2, 0xFFC7), (0xFFCA, 0xFFCF), (0xFFD2, 0xFFD7), (0xFFDA, 0xFFDC),
    (0xFFE0, 0xFFE6), (0xFFE8, 0xFFEE), (0x16FE0, 0x16FE4), (0x16FF0, 0x16FF6),
    (0x17000, 0x18CDA), (0x18CFF, 0x18D20), (0x18D80, 0x18DF2),
    (0x18E00, 0x19191), (0x191A0, 0x191D2), (0x1AFF0, 0x1AFF3),
    (0x1AFF5, 0x1AFFB), (0x1AFFD, 0x1AFFE), (0x1B000, 0x1B128), (0x1B132, 0x1B132),
    (0x1B150, 0x1B152), (0x1B155, 0x1B155), (0x1B164, 0x1B168),
    (0x1B170, 0x1B2FB), (0x1D300, 0x1D356), (0x1D360, 0x1D376),
    (0x1F1AE, 0x1F1AE), (0x1F200, 0x1F200), (0x1F202, 0x1F202),
    (0x1F210, 0x1F219), (0x1F21B, 0x1F22E), (0x1F230, 0x1F231),
    (0x1F237, 0x1F237), (0x1F23B, 0x1F23B), (0x1F240, 0x1F248),
    (0x1F260, 0x1F265), (0x1F7DA, 0x1F7DA), (0x20000, 0x3FFFD),
]


def c_bytes(text):
    out = []
    for b in text.encode("utf-8"):
        if 32 <= b < 127 and b not in (34, 92):
            out.append(chr(b))
        else:
            out.append("\\x%02x" % b)
    return '"' + "".join(out) + '"'


def write_entities():
    items = [(name[:-1], value) for name, value in html.entities.html5.items()
             if name.endswith(";")]
    items.sort(key=lambda pair: pair[0].encode())
    lines = [
        "/* Generated from Python's html.entities.html5 (HTML 5.1 named character",
        " * references). Only the semicolon-terminated names are listed because",
        " * CommonMark requires the terminating semicolon. Do not edit by hand;",
        " * regenerate with tools/unicode/md_tables.py. */",
        "#ifndef YAMD_CORE_MD_ENTITIES_INC",
        "#define YAMD_CORE_MD_ENTITIES_INC",
        "",
        "typedef struct md_entity {",
        "    const char *name;",
        "    const char *utf8;",
        "} md_entity;",
        "",
        "static const md_entity k_md_entities[] = {",
    ]
    for name, value in items:
        lines.append('    { "%s", %s },' % (name, c_bytes(value)))
    lines += [
        "};",
        "",
        "enum { MD_ENTITY_COUNT = (int)(sizeof k_md_entities / sizeof k_md_entities[0]) };",
        "",
        "#endif",
        "",
    ]
    with open(os.path.join(OUT, "md_entities.inc"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return len(items)


def ranges(predicate):
    result = []
    start = None
    previous = None
    for cp in range(0x110000):
        if predicate(cp):
            if start is None:
                start = cp
            previous = cp
        elif start is not None:
            result.append((start, previous))
            start = None
    if start is not None:
        result.append((start, previous))
    return result


def category(cp):
    if 0xD800 <= cp <= 0xDFFF:
        return "Cs"
    return unicodedata.category(chr(cp))


def range_lines(name, values):
    lines = ["static const md_cp_range %s[] = {" % name]
    for lo, hi in values:
        lines.append("    { 0x%05X, 0x%05X }," % (lo, hi))
    lines += ["};", ""]
    return lines


def write_unicode():
    punct = ranges(lambda cp: category(cp)[:1] in ("P", "S"))
    space = ranges(lambda cp: category(cp) == "Zs" or cp in (0x09, 0x0A, 0x0C, 0x0D))
    lines = [
        "/* Generated from the Unicode %s character database via Python's" % unicodedata.unidata_version,
        " * unicodedata. Punctuation and symbols follow CommonMark's definition of a",
        " * Unicode punctuation character; whitespace follows its definition of a",
        " * Unicode whitespace character. CJK character ranges follow the CJK-friendly",
        " * CommonMark emphasis amendment (tats-u/markdown-cjk-friendly, Unicode 18).",
        " * Do not edit by hand; regenerate with tools/unicode/md_tables.py. */",
        "#ifndef YAMD_CORE_MD_UNICODE_INC",
        "#define YAMD_CORE_MD_UNICODE_INC",
        "",
        "typedef struct md_cp_range {",
        "    unsigned int lo;",
        "    unsigned int hi;",
        "} md_cp_range;",
        "",
    ]
    lines += range_lines("k_md_punct_ranges", punct)
    lines += range_lines("k_md_space_ranges", space)
    lines += range_lines("k_md_cjk_ranges", CJK_RANGES)
    lines += ["#endif", ""]
    with open(os.path.join(OUT, "md_unicode.inc"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return len(punct), len(space), len(CJK_RANGES)


def write_casefold():
    items = []
    for cp in range(0x110000):
        if 0xD800 <= cp <= 0xDFFF:
            continue
        ch = chr(cp)
        folded = ch.casefold()
        if folded != ch:
            items.append((cp, folded))
    lines = [
        "/* Generated from Unicode %s case folding via Python's str.casefold()." % unicodedata.unidata_version,
        " * Used to normalize link labels (CommonMark's case-insensitive matching).",
        " * Do not edit by hand; regenerate with tools/unicode/md_tables.py. */",
        "#ifndef YAMD_CORE_MD_CASEFOLD_INC",
        "#define YAMD_CORE_MD_CASEFOLD_INC",
        "",
        "typedef struct md_casefold {",
        "    unsigned int cp;",
        "    const char *folded;",
        "} md_casefold;",
        "",
        "static const md_casefold k_md_casefold[] = {",
    ]
    for cp, folded in items:
        lines.append("    { 0x%05X, %s }," % (cp, c_bytes(folded)))
    lines += [
        "};",
        "",
        "enum { MD_CASEFOLD_COUNT = (int)(sizeof k_md_casefold / sizeof k_md_casefold[0]) };",
        "",
        "#endif",
        "",
    ]
    with open(os.path.join(OUT, "md_casefold.inc"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return len(items)


def write_emoji():
    path = os.path.join(ROOT, "tools", "unicode", "gemoji_aliases.json")
    if not os.path.exists(path):
        return 0
    with open(path, encoding="utf-8") as f:
        aliases = json.load(f)
    items = sorted(aliases.items())
    lines = [
        "/* Generated from GitHub's gemoji database (MIT). Aliases are sorted by",
        " * name; do not edit by hand. Regenerate with tools/unicode/md_tables.py",
        " * after updating tools/unicode/gemoji_aliases.json. */",
        "#ifndef YAMD_CORE_MD_EMOJI_INC",
        "#define YAMD_CORE_MD_EMOJI_INC",
        "",
        "typedef struct md_emoji {",
        "    const char *name;",
        "    const char *utf8;",
        "} md_emoji;",
        "",
        "static const md_emoji k_md_emoji[] = {",
    ]
    for name, value in items:
        lines.append('    { "%s", %s },' % (name, c_bytes(value)))
    lines += [
        "};",
        "",
        "enum { MD_EMOJI_COUNT = (int)(sizeof k_md_emoji / sizeof k_md_emoji[0]) };",
        "",
        "#endif",
        "",
    ]
    with open(os.path.join(OUT, "md_emoji.inc"), "w", encoding="utf-8", newline=chr(10)) as f:
        f.write(chr(10).join(lines))
    return len(items)


def main():
    entities = write_entities()
    punct, space, cjk = write_unicode()
    casefold = write_casefold()
    emoji = write_emoji()
    print("entities: %d" % entities)
    print("punctuation ranges: %d, whitespace ranges: %d, cjk ranges: %d"
          % (punct, space, cjk))
    print("case folding mappings: %d" % casefold)
    if emoji:
        print("emoji aliases: %d" % emoji)
    print("Unicode version: %s" % unicodedata.unidata_version)
    return 0


if __name__ == "__main__":
    sys.exit(main())
