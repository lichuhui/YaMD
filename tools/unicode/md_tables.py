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
        " * Unicode whitespace character. Do not edit by hand; regenerate with",
        " * tools/unicode/md_tables.py. */",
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
    lines += ["#endif", ""]
    with open(os.path.join(OUT, "md_unicode.inc"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    return len(punct), len(space)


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
    punct, space = write_unicode()
    casefold = write_casefold()
    emoji = write_emoji()
    print("entities: %d" % entities)
    print("punctuation ranges: %d, whitespace ranges: %d" % (punct, space))
    print("case folding mappings: %d" % casefold)
    if emoji:
        print("emoji aliases: %d" % emoji)
    print("Unicode version: %s" % unicodedata.unidata_version)
    return 0


if __name__ == "__main__":
    sys.exit(main())
