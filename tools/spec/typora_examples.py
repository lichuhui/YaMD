#!/usr/bin/env python3
"""Generates tests/data/typora-extensions.json.

The set covers the Typora dialect features implemented by the M2 kernel:
Front Matter, admonitions, highlight, sub/superscript, Emoji, footnotes,
[TOC], math, diagram blocks and raw HTML. Expected HTML is written from the
dialect rules below, not by recording parser output, so the C suite acts as
an independent check.

    python tools/spec/typora_examples.py
"""
import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "tests", "data", "typora-extensions.json")
EMOJI = os.path.join(ROOT, "tools", "unicode", "gemoji_aliases.json")


def esc(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def p(inner):
    return "<p>" + inner + "</p>\n"


def heading(level, text):
    return "<h%d>%s</h%d>\n" % (level, text, level)


def slugify(text):
    out = []
    for ch in text:
        cp = ord(ch)
        if cp >= 0x80:
            out.append(ch)
        elif ch.isalnum():
            out.append(ch.lower())
        elif ch in " \t-":
            if out and out[-1] != "-":
                out.append("-")
    value = "".join(out).strip("-")
    return value or "section"


def render_inline_markdown(text):
    """Only the formatting used by the generated headings/definitions."""
    text = esc(text)
    text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"(?<!\*)\*(?!\*)(.+?)(?<!\*)\*(?!\*)", r"<em>\1</em>", text)
    text = re.sub(r"`([^`]+)`", r"<code>\1</code>", text)
    return text


def plain_text(text):
    text = re.sub(r"\*\*(.+?)\*\*", r"\1", text)
    text = re.sub(r"(?<!\*)\*(?!\*)(.+?)(?<!\*)\*(?!\*)", r"\1", text)
    text = re.sub(r"`([^`]+)`", r"\1", text)
    return text


class TocBuilder:
    def __init__(self):
        self.used = set()

    def anchor(self, text):
        base = slugify(plain_text(text))
        value = base
        suffix = 1
        while value in self.used:
            value = base + "-" + str(suffix)
            suffix += 1
        self.used.add(value)
        return value


def render_toc(headings, index, level, out):
    out.append("<ul>\n")
    while index[0] < len(headings):
        h = headings[index[0]]
        if h[0] < level:
            break
        if h[0] > level:
            render_toc(headings, index, h[0], out)
            continue
        out.append('<li><a href="#%s">%s</a>' % (esc(h[2]), esc(plain_text(h[1]))))
        index[0] += 1
        if index[0] < len(headings) and headings[index[0]][0] > level:
            out.append("\n")
            render_toc(headings, index, headings[index[0]][0], out)
        out.append("</li>\n")
    out.append("</ul>\n")


def add(cases, section, markdown, html):
    cases.append({"markdown": markdown, "html": html, "section": section})


def front_matter(cases):
    for i in range(30):
        close = "---" if i % 2 == 0 else "..."
        body = i % 6
        md = "---\ntitle: Case %d\ntags:\n  - a\n  - b\n%s\n" % (i + 1, close)
        html = ""
        if body == 0:
            md += "\nBody %d.\n" % (i + 1)
            html = p("Body %d." % (i + 1))
        elif body == 1:
            md += "\n## Section %d\n" % (i + 1)
            html = '<h2 id="section-%d">Section %d</h2>\n' % (i + 1, i + 1)
        elif body == 2:
            md += "\n- one\n- two\n"
            html = "<ul>\n<li>one</li>\n<li>two</li>\n</ul>\n"
        elif body == 3:
            md += "\n> quoted %d\n" % (i + 1)
            html = "<blockquote>\n" + p("quoted %d" % (i + 1)) + "</blockquote>\n"
        elif body == 4:
            md += "\n**bold %d** and `code`\n" % (i + 1)
            html = p("<strong>bold %d</strong> and <code>code</code>" % (i + 1))
        else:
            md += "\n[link](https://example.com/%d)\n" % (i + 1)
            html = p('<a href="https://example.com/%d">link</a>' % (i + 1))
        add(cases, "Front Matter", md, html)


def admonitions(cases):
    kinds = [("NOTE", "note", "Note"), ("TIP", "tip", "Tip"),
             ("IMPORTANT", "important", "Important"), ("WARNING", "warning", "Warning"),
             ("CAUTION", "caution", "Caution")]
    bodies = [
        ("> text\n", p("text")),
        ("> line one\n> line two\n", p("line one\nline two")),
        ("> **bold**\n", p("<strong>bold</strong>")),
        ("> - a\n> - b\n", "<ul>\n<li>a</li>\n<li>b</li>\n</ul>\n"),
        ("> `code`\n", p("<code>code</code>")),
        ("> [link](url)\n", p('<a href="url">link</a>')),
    ]
    for kind, name, title in kinds:
        for body_md, body_html in bodies:
            md = "> [!%s]\n%s" % (kind, body_md)
            html = ('<div class="admonition %s">\n'
                    '<p class="admonition-title">%s</p>\n%s</div>\n'
                    % (name, title, body_html))
            add(cases, "Admonitions", md, html)


def highlights(cases):
    for i in range(25):
        left = ["前", "A", "word ", "**b** ", "("][i % 5]
        right = ["后", "B", " tail", " **c**", ")"][i % 5]
        content = ["高亮", "highlight", "a b", "中文，标点", "**bold**"][i % 5]
        md = "%s==%s==%s\n" % (left, content, right)
        html = (render_inline_markdown(left) + "<mark>" +
                render_inline_markdown(content) + "</mark>" +
                render_inline_markdown(right))
        add(cases, "Highlight", md, p(html))
    for i in range(5):
        text = "==unclosed %d\n" % i
        add(cases, "Highlight", text, p("==unclosed %d" % i))


def scripts(cases):
    subs = ["H~2~O", "CO~2~", "a~i~", "x~n+1~", "水~2~", "A~b~C",
            "m~10~", "x~i-1~", "1~st~", "e~x~", "p~1~q", "a~α~",
            "R~2~", "z~k~", "中文~1~"]
    sups = ["X^2^", "e^10^", "a^n+1^", "x^i-1^", "2^32^", "m^2^",
            "A^b^C", "10^-3^", "x^α^", "中文^2^", "e^x^", "y^k^",
            "a^1^b", "q^m^", "z^2^"]
    for text in subs:
        inner = re.search(r"~(.*?)~", text).group(1)
        add(cases, "Subscript", text + "\n", p(text.replace("~" + inner + "~",
                                                            "<sub>" + esc(inner) + "</sub>")))
    for text in sups:
        inner = re.search(r"\^(.*?)\^", text).group(1)
        add(cases, "Superscript", text + "\n", p(text.replace("^" + inner + "^",
                                                              "<sup>" + esc(inner) + "</sup>")))


def emojis(cases):
    aliases = json.load(open(EMOJI, encoding="utf-8"))
    names = ["smile", "heart", "rocket", "tada", "fire", "star", "sunny", "coffee",
             "book", "pencil", "computer", "bug", "warning", "bulb", "memo", "lock",
             "key", "gear", "wrench", "hammer", "package", "mailbox", "phone", "camera",
             "musical_note", "art", "chart_with_upwards_trend", "white_check_mark",
             "x", "heavy_check_mark", "sparkles", "zap", "eyes", "thumbsup", "clap"]
    for i, name in enumerate(names):
        if name not in aliases:
            continue
        value = aliases[name]
        prefix = ["", "前", "A ", "**b** ", "("][i % 5]
        suffix = ["", "后", " B", " **c**", ")"][i % 5]
        md = "%s:%s:%s\n" % (prefix, name, suffix)
        html = render_inline_markdown(prefix) + value + render_inline_markdown(suffix)
        add(cases, "Emoji", md, p(html))
    for name in ["not-an-emoji", "unknown_alias", "no_such_thing", "zzz_not_real", "missing"]:
        add(cases, "Emoji", ":%s:\n" % name, p(":" + name + ":"))


def footnotes(cases):
    for i in range(20):
        label = "n%d" % (i + 1)
        note = ["note %d" % (i + 1), "**bold %d**" % (i + 1), "`code %d`" % (i + 1),
                "中文脚注 %d" % (i + 1), "first line"][i % 5]
        md = "Text[^%s]\n\n[^%s]: %s\n" % (label, label, note)
        html = (p('Text<sup><a href="#fn:%s" id="fnref:%s">1</a></sup>' % (label, label))
                + "<hr />\n<ol>\n" + '<li id="fn:%s">%s <a href="#fnref:%s">↩</a></li>\n'
                % (label, render_inline_markdown(note), label) + "</ol>\n")
        add(cases, "Footnotes", md, html)
    # Two definitions and two references in reverse declaration order.
    md = "B[^y] A[^x]\n\n[^x]: first\n[^y]: second\n"
    html = (p('B<sup><a href="#fn:y" id="fnref:y">2</a></sup> '
              'A<sup><a href="#fn:x" id="fnref:x">1</a></sup>')
            + "<hr />\n<ol>\n"
            + '<li id="fn:x">first <a href="#fnref:x">↩</a></li>\n'
            + '<li id="fn:y">second <a href="#fnref:y">↩</a></li>\n'
            + "</ol>\n")
    add(cases, "Footnotes", md, html)
    # Multi-line definition.
    md = "Ref[^m]\n\n[^m]: first\n    second\n"
    html = (p('Ref<sup><a href="#fn:m" id="fnref:m">1</a></sup>')
            + "<hr />\n<ol>\n"
            + '<li id="fn:m">first\nsecond <a href="#fnref:m">↩</a></li>\n'
            + "</ol>\n")
    add(cases, "Footnotes", md, html)
    # Definition without a reference.
    md = "Body\n\n[^d]: note\n"
    html = (p("Body") + "<hr />\n<ol>\n"
            + '<li id="fn:d">note <a href="#fnref:d">↩</a></li>\n' + "</ol>\n")
    add(cases, "Footnotes", md, html)
    # Unresolved reference stays literal and adds no section.
    add(cases, "Footnotes", "Text[^missing]\n", p("Text[^missing]"))
    # Two references to the same definition.
    md = "A[^z] B[^z]\n\n[^z]: note\n"
    html = (p('A<sup><a href="#fn:z" id="fnref:z">1</a></sup> '
              'B<sup><a href="#fn:z" id="fnref:z">1</a></sup>')
            + "<hr />\n<ol>\n"
            + '<li id="fn:z">note <a href="#fnref:z">↩</a></li>\n' + "</ol>\n")
    add(cases, "Footnotes", md, html)
    # Remaining cases: varying labels and inline content.
    for i in range(5):
        label = "a%d" % i
        note = "note %d **b**" % i
        md = "X[^%s]\n\n[^%s]: %s\n" % (label, label, note)
        html = (p('X<sup><a href="#fn:%s" id="fnref:%s">1</a></sup>' % (label, label))
                + "<hr />\n<ol>\n"
                + '<li id="fn:%s">%s <a href="#fnref:%s">↩</a></li>\n'
                % (label, render_inline_markdown(note), label) + "</ol>\n")
        add(cases, "Footnotes", md, html)


def toc(cases):
    structures = [
        [(1, "Alpha")],
        [(1, "Alpha"), (2, "Beta")],
        [(2, "Beta"), (3, "Gamma")],
        [(1, "Alpha"), (3, "Gamma")],
        [(1, "Alpha"), (2, "Beta"), (3, "Gamma")],
        [(1, "Alpha"), (2, "Beta"), (2, "Gamma")],
        [(1, "A"), (2, "B"), (3, "C"), (4, "D"), (5, "E"), (6, "F")],
        [(1, "Same"), (1, "Same")],
        [(1, "中文标题"), (2, "二级 标题")],
        [(1, "Punct: a, b!"), (2, "Dash - dash")],
        [(1, "Hello *World*"), (2, "Code `x`")],
        [(1, "Alpha"), (2, "Beta"), (2, "Gamma"), (3, "Delta")],
        [(1, "A"), (2, "B"), (1, "C"), (2, "D")],
        [(1, "One"), (3, "Three"), (2, "Two")],
        [(3, "Only three")],
    ]
    for i in range(30):
        structure = structures[i % len(structures)]
        builder = TocBuilder()
        headings = []
        body_md = ""
        body_html = ""
        for level, text in structure:
            anchor = builder.anchor(text)
            headings.append((level, text, anchor))
            body_md += "#" * level + " " + text + "\n"
            body_html += '<h%d id="%s">%s</h%d>\n' % (
                level, esc(anchor), render_inline_markdown(text), level)
        toc_parts = []
        if headings:
            index = [0]
            render_toc(headings, index, headings[0][0], toc_parts)
        toc_html = "".join(toc_parts)
        position = i % 3
        if position == 0:
            md = "[TOC]\n\n" + body_md
            html = toc_html + body_html
        elif position == 1:
            md = "Intro.\n\n[TOC]\n\n" + body_md
            html = p("Intro.") + toc_html + body_html
        else:
            md = body_md + "\n[TOC]\n"
            html = body_html + toc_html
        add(cases, "TOC", md, html)


def math_cases(cases):
    inline = ["x^2", "a+b", r"\frac{a}{b}", "E=mc^2", "x_1", "α+β",
              "a \\cdot b", "\\sqrt{x}", "\\sum_{i=1}^n i", "f(x)=x^2",
              "中文 E=mc^2", "a \\le b", "\\int_0^1 x", "x^{n+1}", "\\pi r^2"]
    for i, tex in enumerate(inline):
        prefix = ["", "前 ", "A ", "值 ", "("][i % 5]
        suffix = ["", " 后", " B", "。", ")"][i % 5]
        md = "%s$%s$%s\n" % (prefix, tex, suffix)
        html = p(esc(prefix) + '<span class="math">' + esc(tex) + "</span>" + esc(suffix))
        add(cases, "Math", md, html)
    block_tex = ["a^2+b^2=c^2", "\\frac{1}{2}", "x_1+x_2", "\\sum_{i=1}^n i",
                 "A = \\pi r^2", "e^{i\\pi}+1=0", "\\sqrt{a+b}", "y = mx + b",
                 "\\int_0^1 x^2 dx", "\\alpha + \\beta = \\gamma"]
    for i, tex in enumerate(block_tex):
        md = "$$\n%s\n$$\n" % tex
        html = '<div class="math">' + esc(tex) + "\n</div>\n"
        add(cases, "Math", md, html)
    add(cases, "Math", "价格 \\$5\n", p("价格 $5"))
    add(cases, "Math", "$x\n", p("$x"))
    add(cases, "Math", "$$\n$$\n", '<div class="math"></div>\n')
    add(cases, "Math", "前 $a$ 后 $b$\n", p('前 <span class="math">a</span> 后 <span class="math">b</span>'))
    add(cases, "Math", "$a+b$ 与 $c$\n", p('<span class="math">a+b</span> 与 <span class="math">c</span>'))


def diagrams(cases):
    for i in range(15):
        src = "graph TD\nA[Start %d] --> B[End %d]\n" % (i + 1, i + 1)
        md = "```mermaid\n%s```\n" % src
        html = '<div class="diagram mermaid">' + esc(src) + "</div>\n"
        add(cases, "Diagrams", md, html)
    for i in range(10):
        src = "A[One %d] --> B[Two %d]\n" % (i + 1, i + 1)
        md = "```flow\n%s```\n" % src
        html = '<div class="diagram flow">' + esc(src) + "</div>\n"
        add(cases, "Diagrams", md, html)
    for i in range(5):
        src = "Alice->>Bob: hello %d\n" % (i + 1)
        md = "```sequence\n%s```\n" % src
        html = '<div class="diagram sequence">' + esc(src) + "</div>\n"
        add(cases, "Diagrams", md, html)


def raw_html(cases):
    for i in range(10):
        text = "underline %d" % (i + 1)
        md = "<u>%s</u>\n" % text
        add(cases, "Raw HTML", md, p("<u>" + text + "</u>"))
    for tag in ["script", "iframe", "style", "title", "xmp"]:
        md = "X <%s>alert</%s>\n" % (tag, tag)
        html = p("X &lt;%s>alert&lt;/%s>" % (tag, tag))
        add(cases, "Raw HTML", md, html)
        md = "X <%s>中文</%s>\n" % (tag, tag)
        html = p("X &lt;%s>中文&lt;/%s>" % (tag, tag))
        add(cases, "Raw HTML", md, html)


def main():
    cases = []
    front_matter(cases)
    admonitions(cases)
    highlights(cases)
    scripts(cases)
    emojis(cases)
    footnotes(cases)
    toc(cases)
    math_cases(cases)
    diagrams(cases)
    raw_html(cases)
    for i, case in enumerate(cases, 1):
        case["example"] = i
    ordered = [{"markdown": c["markdown"], "html": c["html"], "example": c["example"],
                "section": c["section"]} for c in cases]
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        json.dump(ordered, f, ensure_ascii=False, indent=2)
        f.write("\n")
    counts = {}
    for c in ordered:
        counts[c["section"]] = counts.get(c["section"], 0) + 1
    print("wrote", len(ordered), "examples")
    for name, count in counts.items():
        print("  %-14s %d" % (name, count))
    return 0


if __name__ == "__main__":
    sys.exit(main())
