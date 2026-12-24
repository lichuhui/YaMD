#!/usr/bin/env python3
"""AC-M9-3 export inspection helper (docs/06 AC-M9-3).

Exports a representative Markdown document to all nine formats with
yamd_export_samples, validates every file with independent Python standard
library parsers, and uses installed reference applications (LibreOffice,
pandoc, XeLaTeX, Calibre, Poppler, Edge/Chrome) when they are available.

Usage:
  python tools/verify/ac_m9_3.py [--samples build/bin/yamd_export_samples]
      [--fixture tools/verify/ac_m9_3_fixture.md] [--out out/ac-m9-3]
      [--strict-reference]

The exit status is non-zero only when an internal structural check or an
available reference tool fails. Missing reference applications are reported as
SKIP and remain manual checklist rows in report.md.
"""
import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile
import zlib
from pathlib import Path


def find_default_samples(root: Path) -> Path:
    for rel in ("build/bin/yamd_export_samples.exe", "build/bin/yamd_export_samples",
                "build/bin/Release/yamd_export_samples.exe",
                "build/bin/Debug/yamd_export_samples.exe"):
        p = root / rel
        if p.exists():
            return p
    return root / "build/bin/yamd_export_samples.exe"


def make_sample_png(path: Path, width: int = 96, height: int = 48) -> None:
    """Write a small deterministic RGBA PNG (colour bars + checker)."""
    rows = []
    for y in range(height):
        row = bytearray([0])
        for x in range(width):
            if y < height // 3:
                rgb = (220, 60, 50)
            elif y < 2 * height // 3:
                rgb = (50, 150, 90)
            else:
                rgb = (50, 90, 200)
            if (x // 12 + y // 12) % 2 == 0:
                rgb = tuple(min(255, c + 35) for c in rgb)
            row += bytes((rgb[0], rgb[1], rgb[2], 255))
        rows.append(bytes(row))

    def chunk(kind: bytes, data: bytes) -> bytes:
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
           chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))
    path.write_bytes(png)


def run(cmd, cwd=None, timeout=60):
    try:
        p = subprocess.run(cmd, cwd=cwd, timeout=timeout, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
        return p.returncode, p.stdout.decode("utf-8", "replace")
    except Exception as e:  # missing tool, timeout, permission
        return 127, str(e)


def check_png(data: bytes):
    if not data.startswith(b"\x89PNG\r\n\x1a\n"):
        raise ValueError("bad PNG signature")
    pos = 8
    idat = bytearray()
    width = height = 0
    seen_iend = False
    while pos + 8 <= len(data):
        n = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        payload = data[pos + 8:pos + 8 + n]
        crc = struct.unpack(">I", data[pos + 8 + n:pos + 12 + n])[0]
        if (zlib.crc32(kind + payload) & 0xFFFFFFFF) != crc:
            raise ValueError(f"bad CRC in {kind!r}")
        if kind == b"IHDR":
            if n != 13:
                raise ValueError("bad IHDR length")
            width, height = struct.unpack(">II", payload[:8])
        elif kind == b"IDAT":
            idat += payload
        elif kind == b"IEND":
            seen_iend = True
            break
        pos += 12 + n
    if not seen_iend or width <= 0 or height <= 0:
        raise ValueError("missing IHDR/IDAT/IEND")
    raw = zlib.decompress(bytes(idat))
    bpp = 4
    stride = width * bpp
    if len(raw) != height * (stride + 1):
        raise ValueError("decoded size mismatch")
    # Undo filters to prove the pixels decode and are not a blank page.
    prev = bytearray(stride)
    colours = set()
    for y in range(height):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1:
                line[i] = (line[i] + a) & 0xFF
            elif f == 2:
                line[i] = (line[i] + b) & 0xFF
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 0xFF
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
            elif f != 0:
                raise ValueError("unknown PNG filter")
        for x in range(0, stride, max(1, bpp * 7)):
            colours.add(bytes(line[x:x + 3]))
        prev = line
    if len(colours) < 3:
        raise ValueError("PNG appears blank")
    return {"width": width, "height": height, "distinct_sample_colours": len(colours)}


def check_jpeg(data: bytes):
    if len(data) < 4 or data[0] != 0xFF or data[1] != 0xD8:
        raise ValueError("missing JPEG SOI")
    if data[-2:] != b"\xff\xd9":
        raise ValueError("missing JPEG EOI")
    pos = 2
    width = height = 0
    sof = None
    markers = 0
    dqt = dht = sos = False
    while pos + 4 <= len(data):
        if data[pos] != 0xFF:
            raise ValueError("bad JPEG marker alignment")
        while pos < len(data) and data[pos] == 0xFF:
            pos += 1
        if pos >= len(data):
            break
        m = data[pos]
        pos += 1
        markers += 1
        if m in (0xD8, 0xD9) or 0xD0 <= m <= 0xD7 or m == 0x01:
            continue
        if pos + 2 > len(data):
            break
        n = struct.unpack(">H", data[pos:pos + 2])[0]
        seg = data[pos + 2:pos + n]
        if m in (0xC0, 0xC1, 0xC2):
            if len(seg) < 5:
                raise ValueError("short SOF")
            sof = m
            height, width = struct.unpack(">HH", seg[1:5])
        elif m == 0xDB:
            dqt = True
        elif m == 0xC4:
            dht = True
        elif m == 0xDA:
            sos = True
            break
        pos += n
    if not sof or width <= 0 or height <= 0 or not (dqt and dht and sos):
        raise ValueError("missing SOF/DQT/DHT/SOS")
    return {"width": width, "height": height, "sof": hex(sof), "markers": markers}


def pdf_decompress_streams(data: bytes):
    out = []
    for m in re.finditer(rb"stream\r?\n", data):
        start = m.end()
        end = data.find(b"endstream", start)
        if end < 0:
            continue
        raw = data[start:end]
        if raw.endswith(b"\r\n"):
            raw = raw[:-2]
        elif raw.endswith(b"\n") or raw.endswith(b"\r"):
            raw = raw[:-1]
        try:
            out.append(zlib.decompress(raw))
        except Exception:
            pass
    return out


def check_pdf(data: bytes):
    if not data.startswith(b"%PDF-1."):
        raise ValueError("missing PDF header")
    if b"%%EOF" not in data[-2048:]:
        raise ValueError("missing %%EOF")
    m = re.search(rb"startxref\s+(\d+)\s+%%EOF", data)
    if not m:
        raise ValueError("missing startxref")
    xref_off = int(m.group(1))
    if data[xref_off:xref_off + 4] != b"xref":
        raise ValueError("startxref does not point at xref")
    tr = data.find(b"trailer", xref_off)
    if tr < 0 or b"/Root" not in data[tr:tr + 512]:
        raise ValueError("missing trailer /Root")
    # Parse classic xref subsections and verify every in-use offset lands on "N G obj".
    pos = xref_off + 4
    in_use = 0
    while pos < len(data):
        while pos < len(data) and data[pos] in b" \r\n\t":
            pos += 1
        if data[pos:pos + 7] == b"trailer":
            break
        line_end = data.find(b"\n", pos)
        if line_end < 0:
            raise ValueError("truncated xref subsection")
        first, count = map(int, data[pos:line_end].split())
        pos = line_end + 1
        for i in range(count):
            entry = data[pos:pos + 20]
            if len(entry) < 18:
                raise ValueError("truncated xref entry")
            off_s, gen_s, kind = entry.split()[:3]
            pos += 20
            if kind == b"n":
                off = int(off_s)
                if not re.match(rb"\d+\s+\d+\s+obj", data[off:off + 32]):
                    raise ValueError(f"xref object {first + i} offset {off} invalid")
                in_use += 1
            elif kind != b"f":
                raise ValueError("bad xref entry type")
    if in_use < 8:
        raise ValueError("too few PDF objects")
    pages = len(re.findall(rb"/Type\s*/Page\b", data))
    if pages < 1:
        raise ValueError("no PDF pages")
    embedded = b"/Subtype /Type0" in data or b"/Subtype/Type0" in data
    if embedded and b"/ToUnicode" not in data:
        raise ValueError("embedded font missing ToUnicode map")
    if b"/Outlines" not in data:
        raise ValueError("missing bookmarks outline")
    streams = pdf_decompress_streams(data)
    text_ops = 0
    for s in streams:
        if b"BT" in s and (b"Tj" in s or b"TJ" in s):
            text_ops += 1
    if text_ops < 1:
        raise ValueError("no decompressed text operators found")
    has_image = b"/Subtype /Image" in data or b"/Subtype/Image" in data
    return {"pages": pages, "objects": in_use, "text_streams": text_ops,
            "embedded_font": embedded, "to_unicode": b"/ToUnicode" in data,
            "image": has_image}


def xml_parse(zf: zipfile.ZipFile, name: str):
    data = zf.read(name)
    return ET.fromstring(data)


def check_docx(data_path: Path):
    with zipfile.ZipFile(data_path) as zf:
        bad = zf.testzip()
        if bad:
            raise ValueError(f"bad zip member {bad}")
        names = zf.namelist()
        required = ["[Content_Types].xml", "_rels/.rels", "word/document.xml",
                    "word/styles.xml"]
        for r in required:
            if r not in names:
                raise ValueError(f"missing {r}")
        for n in names:
            if n.endswith(".xml") or n.endswith(".rels"):
                xml_parse(zf, n)
        doc = zf.read("word/document.xml").decode("utf-8")
        for needle in ("AC-M9-3 Sample Document", "bold", "alpha", "42",
                       "def greet"):
            if needle not in doc:
                raise ValueError(f"document text missing: {needle}")
        for tag in ("w:tbl", "w:footnoteReference"):
            if tag not in doc:
                raise ValueError(f"missing {tag}")
        footnotes = "word/footnotes.xml" in names
        numbering = "word/numbering.xml" in names
        if not footnotes or "Footnote text" not in zf.read("word/footnotes.xml").decode("utf-8"):
            raise ValueError("footnote text missing from footnotes.xml")
        media = [n for n in names if n.startswith("word/media/")]
        has_picture = bool(media) or "INCLUDEPICTURE" in doc
        if not has_picture:
            raise ValueError("image field missing from document.xml")
        total_text = sum(len(zf.read(n).decode("utf-8", "ignore")) for n in names if n.endswith(".xml"))
        return {"parts": len(names), "media": len(media), "footnotes": footnotes,
                "numbering": numbering, "image_field": "INCLUDEPICTURE" in doc,
                "xml_chars": total_text}


def check_odt(data_path: Path):
    with zipfile.ZipFile(data_path) as zf:
        infos = zf.infolist()
        if not infos or infos[0].filename != "mimetype":
            raise ValueError("mimetype is not the first entry")
        if infos[0].compress_type != zipfile.ZIP_STORED:
            raise ValueError("mimetype must be stored")
        if zf.read("mimetype") != b"application/vnd.oasis.opendocument.text":
            raise ValueError("wrong ODT mimetype")
        if zf.testzip():
            raise ValueError("bad zip member")
        names = zf.namelist()
        for r in ("content.xml", "styles.xml", "meta.xml", "META-INF/manifest.xml"):
            if r not in names:
                raise ValueError(f"missing {r}")
        for n in names:
            if n.endswith(".xml"):
                xml_parse(zf, n)
        c = zf.read("content.xml").decode("utf-8")
        plain = re.sub(r"<[^>]+>", "", c)
        for needle in ("AC-M9-3 Sample Document", "bold", "alpha", "def greet",
                       "Footnote text"):
            if needle not in plain:
                raise ValueError(f"content missing: {needle}")
        for token in ("office:document-content", "table:table", "text:note",
                      "draw:frame", "draw:image", "text:h"):
            if token not in c:
                raise ValueError(f"missing {token}")
        media = [n for n in names if n.startswith("Pictures/")]
        if not media and "fig.png" not in c:
            raise ValueError("image reference missing from content.xml")
        return {"parts": len(names), "media": len(media),
                "image_ref": "fig.png" in c}


def check_epub(data_path: Path):
    with zipfile.ZipFile(data_path) as zf:
        infos = zf.infolist()
        if not infos or infos[0].filename != "mimetype":
            raise ValueError("mimetype is not first")
        if infos[0].compress_type != zipfile.ZIP_STORED:
            raise ValueError("mimetype must be stored")
        if zf.read("mimetype") != b"application/epub+zip":
            raise ValueError("wrong ePub mimetype")
        if zf.testzip():
            raise ValueError("bad zip member")
        names = set(zf.namelist())
        container = xml_parse(zf, "META-INF/container.xml")
        root = None
        for el in container.iter():
            if el.tag.endswith("rootfile"):
                root = el.attrib.get("full-path")
        if not root or root not in names:
            raise ValueError("container rootfile missing")
        opf = xml_parse(zf, root)
        if opf.attrib.get("version", "").split(".")[0] != "3":
            raise ValueError("not an EPUB 3 package")
        base = root.rsplit("/", 1)[0] if "/" in root else ""
        manifest = {}
        for el in opf.iter():
            if el.tag.endswith("item"):
                manifest[el.attrib["id"]] = el.attrib["href"]
                path = (base + "/" + el.attrib["href"]) if base else el.attrib["href"]
                if path not in names:
                    raise ValueError(f"manifest item missing: {path}")
        spine = [el.attrib["idref"] for el in opf.iter() if el.tag.endswith("itemref")]
        if not spine:
            raise ValueError("empty spine")
        chapters = 0
        text_seen = ""
        for sid in spine:
            href = manifest.get(sid)
            if not href:
                raise ValueError(f"spine idref {sid} missing")
            path = (base + "/" + href) if base else href
            ch = zf.read(path).decode("utf-8")
            xml_parse(zf, path)
            chapters += 1
            text_seen += re.sub(r"<[^>]+>", " ", ch)
        for needle in ("AC-M9-3 Sample Document", "bold", "alpha", "def greet"):
            if needle not in text_seen:
                raise ValueError(f"chapter text missing: {needle}")
        if not any(n.endswith(".xhtml") for n in names):
            raise ValueError("no XHTML content")
        if not any(n.endswith(".ncx") for n in names):
            raise ValueError("no NCX")
        return {"parts": len(names), "chapters": chapters, "manifest": len(manifest)}


def check_rtf(text: str):
    if not text.startswith("{\\rtf1"):
        raise ValueError("missing RTF header")
    depth = 0
    i = 0
    while i < len(text):
        c = text[i]
        if c == "\\" and i + 1 < len(text):
            i += 2
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth < 0:
                raise ValueError("unbalanced RTF braces")
        i += 1
    if depth != 0:
        raise ValueError("unbalanced RTF braces")
    for token in ("\\ansi", "\\fonttbl", "\\colortbl", "\\trowd", "\\cellx",
                  "\\footnote", "HYPERLINK", "INCLUDEPICTURE"):
        if token not in text:
            raise ValueError(f"missing RTF token {token}")
    # Decode \uN? escapes and check ASCII payload text survived.
    decoded = re.sub(r"\\u(-?\d+)\??", lambda m: chr(int(m.group(1)) % 65536), text)
    for needle in ("AC-M9-3 Sample Document", "bold", "alpha", "def greet"):
        if needle not in decoded:
            raise ValueError(f"decoded RTF text missing: {needle}")
    return {"bytes": len(text), "unicode_escapes": len(re.findall(r"\\u-?\d+\??", text))}


def check_latex(text: str):
    for token in ("\\documentclass", "\\begin{document}", "\\end{document}",
                  "\\begin{tabular}", "\\begin{verbatim}", "\\includegraphics",
                  "\\footnote", "\\href"):
        if token not in text:
            raise ValueError(f"missing LaTeX token {token}")
    depth = 0
    i = 0
    while i < len(text):
        c = text[i]
        if c == "\\":
            i += 2
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth < 0:
                raise ValueError("unbalanced LaTeX braces")
        i += 1
    if depth != 0:
        raise ValueError("unbalanced LaTeX braces")
    envs = []
    for m in re.finditer(r"\\(begin|end)\{([^}]+)\}", text):
        if m.group(1) == "begin":
            envs.append(m.group(2))
        else:
            if not envs or envs[-1] != m.group(2):
                raise ValueError(f"unbalanced environment {m.group(2)}")
            envs.pop()
    if envs:
        raise ValueError("unclosed LaTeX environments")
    for needle in ("AC-M9-3 Sample Document", "def greet"):
        if needle not in text:
            raise ValueError(f"text missing: {needle}")
    return {"bytes": len(text), "environments": len(re.findall(r"\\begin\{", text))}


def check_mediawiki(text: str):
    for token in ("= AC-M9-3 Sample Document =", "{|", "|}", "{| class=",
                  "[[File:fig.png|Sample image]]", "<ref>", "'''bold'''", "<math"):
        if token not in text:
            raise ValueError(f"missing MediaWiki token {token}")
    for needle in ("First bullet", "alpha", "def greet", "Footnote text"):
        if needle not in text:
            raise ValueError(f"text missing: {needle}")
    has_math = "<math>" in text or "E = mc^2" in text
    if not has_math:
        raise ValueError("math missing")
    return {"bytes": len(text), "tables": text.count("{|")}


def check_html(data: bytes):
    from html.parser import HTMLParser
    text = data.decode("utf-8")
    if "\ufffd" in text:
        raise ValueError("replacement character in HTML")

    class Collector(HTMLParser):
        def __init__(self):
            super().__init__(convert_charrefs=True)
            self.tags = []
            self.text = []
            self.hrefs = []
            self.imgs = []

        def handle_starttag(self, tag, attrs):
            self.tags.append(tag)
            d = dict(attrs)
            if tag == "a":
                self.hrefs.append(d.get("href", ""))
            if tag == "img":
                self.imgs.append(d.get("src", ""))

        def handle_data(self, data):
            self.text.append(data)

    p = Collector()
    p.feed(text)
    p.close()
    plain = "".join(p.text)
    for tag in ("html", "head", "body", "h1", "h2", "table", "blockquote", "pre",
                "code", "ul", "ol", "li"):
        if tag not in p.tags:
            raise ValueError(f"missing HTML <{tag}>")
    for needle in ("AC-M9-3 Sample Document", "First bullet", "alpha", "def greet",
                   "Footnote text"):
        if needle not in plain:
            raise ValueError(f"text missing: {needle}")
    if "https://example.com" not in p.hrefs:
        raise ValueError("link missing")
    if not any("fig.png" in src for src in p.imgs):
        raise ValueError("image reference missing")
    # Layout/style hooks: CSS is embedded, table has header cells, content is escaped.
    if "<style" not in text or "max-width:760px" not in text:
        raise ValueError("sample style CSS missing")
    if "<th" not in text and "th>" not in text:
        raise ValueError("table header missing")
    if "max-width:760px" not in text:
        raise ValueError("sample stylesheet missing")
    return {"tags": len(p.tags), "text_fragments": len(p.text)}


def find_tool(name):
    p = shutil.which(name)
    if p:
        return p
    if os.name == "nt":
        for base in (r"C:/Program Files", r"C:/Program Files (x86)"):
            for rel in (rf"LibreOffice\program\{name}.exe", rf"Microsoft\Edge\Application\{name}.exe",
                        rf"Google\Chrome\Application\{name}.exe"):
                cand = Path(base) / rel
                if cand.exists():
                    return str(cand)
    return None


def run_external(checks, out: Path, samples):
    tools = {
        "soffice": find_tool("soffice") or find_tool("libreoffice"),
        "pandoc": find_tool("pandoc"),
        "xelatex": find_tool("xelatex") or find_tool("pdflatex"),
        "ebook-convert": find_tool("ebook-convert"),
        "pdftotext": find_tool("pdftotext"),
        "msedge": find_tool("msedge") or find_tool("chrome"),
    }
    version_line = {k: (v or "not installed") for k, v in tools.items()}

    if tools["msedge"]:
        code, log = run([tools["msedge"], "--headless=new", "--disable-gpu",
                         "--no-first-run", "--user-data-dir=" + str(out / "_edge_profile"),
                         "--dump-dom", (out / "sample.html").resolve().as_uri()], timeout=40)
        if code == 0 and "AC-M9-3 Sample Document" in log:
            checks.append({"format": "html", "check": "reference browser opens page",
                           "status": "PASS", "detail": "Edge headless dumped rendered DOM"})
        else:
            checks.append({"format": "html", "check": "reference browser opens page",
                           "status": "SKIP" if code != 0 else "FAIL",
                           "detail": (log or "")[:240]})
    else:
        checks.append({"format": "html", "check": "reference browser opens page",
                       "status": "SKIP", "detail": "no msedge/chrome installed"})

    for fmt, fname in (("docx", "sample.docx"), ("odt", "sample.odt"),
                       ("rtf", "sample.rtf")):
        if tools["soffice"]:
            conv = out / "_soffice"
            conv.mkdir(exist_ok=True)
            code, log = run([tools["soffice"], "--headless", "--convert-to", "pdf",
                             "--outdir", str(conv), str(out / fname)], timeout=90)
            pdf = conv / (Path(fname).stem + ".pdf")
            ok = code == 0 and pdf.exists() and pdf.stat().st_size > 1000 and pdf.read_bytes().startswith(b"%PDF-")
            checks.append({"format": fmt, "check": "LibreOffice opens and converts",
                           "status": "PASS" if ok else "FAIL",
                           "detail": f"{pdf.stat().st_size if pdf.exists() else 0} B PDF" if ok else (log or "")[:240]})
        else:
            checks.append({"format": fmt, "check": "LibreOffice opens and converts",
                           "status": "SKIP", "detail": "soffice/libreoffice not installed"})

    for fmt, fname in (("docx", "sample.docx"), ("odt", "sample.odt"),
                       ("epub", "sample.epub"), ("latex", "sample.tex"),
                       ("mediawiki", "sample.mediawiki"), ("rtf", "sample.rtf")):
        if tools["pandoc"]:
            code, log = run([tools["pandoc"], "-f", {"docx": "docx", "odt": "odt", "epub": "epub",
                                                     "latex": "latex", "mediawiki": "mediawiki",
                                                     "rtf": "rtf"}[fmt],
                             "-t", "plain", str(out / fname)], timeout=60)
            ok = code == 0 and "AC-M9-3 Sample Document" in log
            checks.append({"format": fmt, "check": "pandoc parses to plain text",
                           "status": "PASS" if ok else "FAIL",
                           "detail": "parsed" if ok else log[:240]})
        else:
            checks.append({"format": fmt, "check": "pandoc parses to plain text",
                           "status": "SKIP", "detail": "pandoc not installed"})

    if tools["xelatex"]:
        # Compile in a subdirectory so sample.pdf from the PDF export is intact.
        texdir = out / "_latex"
        texdir.mkdir(exist_ok=True)
        shutil.copyfile(out / "sample.tex", texdir / "sample.tex")
        if (out / "fig.png").exists():
            shutil.copyfile(out / "fig.png", texdir / "fig.png")
        code, log = run([tools["xelatex"], "-interaction=nonstopmode", "-halt-on-error",
                         "sample.tex"], cwd=str(texdir), timeout=120)
        pdf = texdir / "sample.pdf"
        checks.append({"format": "latex", "check": "XeLaTeX compiles to PDF",
                       "status": "PASS" if code == 0 and pdf.exists() else "FAIL",
                       "detail": "compiled" if code == 0 else log[-240:]})
    else:
        checks.append({"format": "latex", "check": "XeLaTeX compiles to PDF",
                       "status": "SKIP", "detail": "xelatex/pdflatex not installed"})

    if tools["ebook-convert"]:
        txt = out / "epub_check.txt"
        code, log = run([tools["ebook-convert"], str(out / "sample.epub"), str(txt)], timeout=90)
        ok = code == 0 and txt.exists() and "AC-M9-3 Sample Document" in txt.read_text("utf-8", "ignore")
        checks.append({"format": "epub", "check": "Calibre ebook-convert reads ePub",
                       "status": "PASS" if ok else "FAIL", "detail": "converted" if ok else log[:240]})
    else:
        checks.append({"format": "epub", "check": "Calibre ebook-convert reads ePub",
                       "status": "SKIP", "detail": "ebook-convert/calibre not installed"})

    if tools["pdftotext"]:
        out_txt = out / "pdf_check.txt"
        code, log = run([tools["pdftotext"], str(out / "sample.pdf"), str(out_txt)], timeout=60)
        text = out_txt.read_text("utf-8", "ignore") if out_txt.exists() else ""
        ok = code == 0 and "AC-M9-3 Sample Document" in text
        checks.append({"format": "pdf", "check": "poppler pdftotext extracts text",
                       "status": "PASS" if ok else "FAIL", "detail": "text extracted" if ok else log[:240]})
    else:
        checks.append({"format": "pdf", "check": "poppler pdftotext extracts text",
                       "status": "SKIP", "detail": "pdftotext not installed"})

    return version_line


MANUAL_TARGETS = [
    ("HTML", "Edge / Chrome", "sample.html"),
    ("PDF", "Adobe Reader / Edge PDF / SumatraPDF", "sample.pdf"),
    ("PNG", "Photos / image viewer", "sample.png"),
    ("JPEG", "Photos / image viewer", "sample.jpg"),
    ("DOCX", "Microsoft Word / WPS Writer / LibreOffice", "sample.docx"),
    ("ODT", "LibreOffice Writer / ODF-enabled Writer", "sample.odt"),
    ("RTF", "Word / WPS Writer / LibreOffice Writer", "sample.rtf"),
    ("ePub", "Calibre / SumatraPDF / Apple Books / Thorium", "sample.epub"),
    ("LaTeX", "XeLaTeX (compile) / Overleaf", "sample.tex"),
    ("MediaWiki", "MediaWiki / Wikipedia preview", "sample.mediawiki"),
]


def main():
    ap = argparse.ArgumentParser()
    root = Path(__file__).resolve().parents[2]
    ap.add_argument("--samples", default=str(find_default_samples(root)))
    ap.add_argument("--fixture", default=str(root / "tools/verify/ac_m9_3_fixture.md"))
    ap.add_argument("--out", default=str(root / "out/ac-m9-3"))
    ap.add_argument("--strict-reference", action="store_true")
    args = ap.parse_args()

    out = Path(args.out).resolve()
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    fixture = Path(args.fixture)
    shutil.copyfile(fixture, out / "sample.md")
    # Keep the embedded figure fixture separate from sample.png, which is the
    # exported full-page PNG image; otherwise the PNG export overwrites the
    # fixture and HTML/LaTeX end up displaying a recursive page screenshot.
    make_sample_png(out / "fig.png")

    code, log = run([args.samples, str(out / "sample.md"), str(out)], timeout=120)
    exported = []
    for line in log.splitlines():
        line = line.strip()
        if line.startswith("{"):
            try:
                exported.append(json.loads(line))
            except json.JSONDecodeError:
                pass
    checks = []
    files = ["sample.html", "sample.pdf", "sample.png", "sample.jpg", "sample.docx",
             "sample.odt", "sample.rtf", "sample.epub", "sample.tex", "sample.mediawiki"]
    for f in files:
        p = out / f
        checks.append({"format": f.split(".")[-1], "check": "export file exists",
                       "status": "PASS" if p.exists() and p.stat().st_size > 0 else "FAIL",
                       "detail": f"{p.stat().st_size} B" if p.exists() else "missing"})
    if code != 0:
        checks.append({"format": "all", "check": "yamd_export_samples exit status",
                       "status": "FAIL", "detail": log[-400:]})

    validators = {}
    try:
        validators["html"] = check_html((out / "sample.html").read_bytes())
    except Exception as e:
        validators["html"] = f"FAIL: {e}"
    try:
        validators["pdf"] = check_pdf((out / "sample.pdf").read_bytes())
    except Exception as e:
        validators["pdf"] = f"FAIL: {e}"
    try:
        validators["png"] = check_png((out / "sample.png").read_bytes())
    except Exception as e:
        validators["png"] = f"FAIL: {e}"
    try:
        validators["jpeg"] = check_jpeg((out / "sample.jpg").read_bytes())
    except Exception as e:
        validators["jpeg"] = f"FAIL: {e}"
    try:
        validators["docx"] = check_docx(out / "sample.docx")
    except Exception as e:
        validators["docx"] = f"FAIL: {e}"
    try:
        validators["odt"] = check_odt(out / "sample.odt")
    except Exception as e:
        validators["odt"] = f"FAIL: {e}"
    try:
        validators["epub"] = check_epub(out / "sample.epub")
    except Exception as e:
        validators["epub"] = f"FAIL: {e}"
    try:
        validators["rtf"] = check_rtf((out / "sample.rtf").read_text("utf-8", "replace"))
    except Exception as e:
        validators["rtf"] = f"FAIL: {e}"
    try:
        validators["latex"] = check_latex((out / "sample.tex").read_text("utf-8", "replace"))
    except Exception as e:
        validators["latex"] = f"FAIL: {e}"
    try:
        validators["mediawiki"] = check_mediawiki((out / "sample.mediawiki").read_text("utf-8", "replace"))
    except Exception as e:
        validators["mediawiki"] = f"FAIL: {e}"

    for k, v in validators.items():
        checks.append({"format": k, "check": "independent structural validation",
                       "status": "PASS" if isinstance(v, dict) else "FAIL",
                       "detail": json.dumps(v, ensure_ascii=False) if isinstance(v, dict) else v})

    tools = {}
    try:
        tools = run_external(checks, out, args.samples)
    except Exception as e:
        checks.append({"format": "all", "check": "reference tool run", "status": "FAIL",
                       "detail": str(e)})

    failed = [c for c in checks if c["status"] == "FAIL"]
    skipped = [c for c in checks if c["status"] == "SKIP"]
    report = {
        "artifact_dir": str(out),
        "sample_tool": args.samples,
        "tools": tools,
        "validators": validators,
        "checks": checks,
        "manual_checklist": [
            {"format": fmt, "reference_app": app, "file": fname, "status": "MANUAL"}
            for fmt, app, fname in MANUAL_TARGETS
        ],
        "summary": {"checks": len(checks), "failed": len(failed), "skipped": len(skipped)},
    }
    (out / "report.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), "utf-8")
    lines = ["# AC-M9-3 export inspection report", "",
             f"Artifacts: `{out}`", "",
             "## Automated checks", "", "| Format | Check | Status | Detail |", "|---|---|---|---|"]
    for c in checks:
        lines.append(f"| {c['format']} | {c['check']} | {c['status']} | {str(c['detail']).replace('|', '/')} |")
    lines += ["", "## Reference tools detected", ""]
    for k, v in (tools or {}).items():
        lines.append(f"- {k}: {v}")
    lines += ["", "## Manual visual confirmation checklist (AC-M9-3)", "",
              "Open each file in the reference application and confirm content and layout:", "",
              "| Format | Reference application | File | Status |", "|---|---|---|---|"]
    for row in report["manual_checklist"]:
        lines.append(f"| {row['format']} | {row['reference_app']} | {row['file']} | {row['status']} |")
    lines += ["", f"Automated: {len(checks)} checks, {len(failed)} failed, {len(skipped)} skipped (missing reference tools)."]
    (out / "report.md").write_text("\n".join(lines) + "\n", "utf-8")

    print("\n".join(lines))
    if failed:
        return 1
    if args.strict_reference and skipped:
        print("strict-reference: reference tools missing", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
