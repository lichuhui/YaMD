/* FR-IO-009 pagination on the PDF export side: `page_break_before_h1` and
 * forced page breaks inserted from raw HTML blocks (inline CSS page-break-*
 * and break-* styles plus the `page-break` class). */

#include "test.h"

#include "core/inflate.h"
#include "service/pdf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PB_PDF_MAX_OBJS 512

typedef struct pb_pdf {
    const unsigned char *data; /* borrowed; caller keeps the buffer alive */
    size_t len;
    size_t xref;
    size_t obj_offsets[PB_PDF_MAX_OBJS]; /* 1-based object number */
    int count;                         /* highest object number */
} pb_pdf;

static size_t pb_mem_find(const unsigned char *hay, size_t hay_len, const char *needle,
                          size_t from) {
    size_t n = strlen(needle), i;
    if (n == 0 || from > hay_len || n > hay_len - from) return (size_t)-1;
    for (i = from; i + n <= hay_len; i++) {
        if (hay[i] == (unsigned char)needle[0] && memcmp(hay + i, needle, n) == 0)
            return i;
    }
    return (size_t)-1;
}

static long pb_parse_long(const unsigned char *s, size_t len, size_t at, size_t *end) {
    unsigned long v = 0;
    int neg = 0;
    if (at >= len) return 0;
    if (s[at] == '-') {
        neg = 1;
        at++;
    }
    while (at < len && s[at] >= '0' && s[at] <= '9') {
        v = v * 10ul + (unsigned long)(s[at] - '0');
        at++;
    }
    if (end) *end = at;
    return neg ? -(long)v : (long)v;
}

static int pb_pdf_has_magic_eof(const unsigned char *data, size_t len) {
    size_t start, i;
    int eof = 0;
    if (!data || len < 32) return 0;
    if (memcmp(data, "%PDF-", 5) != 0) return 0;
    start = len - 32;
    for (i = start; i + 5 <= len; i++) {
        if (memcmp(data + i, "%%EOF", 5) == 0) eof = 1;
    }
    return eof;
}

/* Parses the classic xref table of a PDF produced by service/pdf.c. */
static int pb_pdf_load(pb_pdf *p, const unsigned char *data, size_t len) {
    size_t i, pos, sx = (size_t)-1;
    long count1 = 0;
    memset(p, 0, sizeof *p);
    if (!pb_pdf_has_magic_eof(data, len)) return 0;
    for (i = 0; i + 9 <= len; i++) {
        if (memcmp(data + i, "startxref", 9) == 0) sx = i;
    }
    if (sx == (size_t)-1) return 0;
    pos = sx + 9;
    while (pos < len && (data[pos] == '\n' || data[pos] == '\r' || data[pos] == ' ')) pos++;
    p->xref = (size_t)pb_parse_long(data, len, pos, NULL);
    if (p->xref >= len || len - p->xref < 16) return 0;
    if (memcmp(data + p->xref, "xref\n0 ", 7) != 0) return 0;
    count1 = pb_parse_long(data, len, p->xref + 7, &pos);
    p->count = (int)count1 - 1;
    if (p->count < 1 || p->count >= PB_PDF_MAX_OBJS) return 0;
    while (pos < len && data[pos] != '\n') pos++;
    pos++;
    if (pos > len || len - pos < 20) return 0;
    pos += 20; /* free entry 0 */
    for (i = 1; i <= (size_t)p->count; i++) {
        size_t off;
        if (pos > len || len - pos < 20) return 0;
        off = (size_t)pb_parse_long(data, len, pos, NULL);
        if (off >= len || data[pos + 17] != 'n') return 0;
        p->obj_offsets[i] = off;
        pos += 20;
    }
    p->data = data;
    p->len = len;
    return 1;
}

/* Uncompressed object body between "<id> 0 obj\n" and "\nendobj". */
static const unsigned char *pb_pdf_obj(const pb_pdf *p, int id, size_t *out_len) {
    size_t start, end, hdr_end = 0;
    long obj_id;
    if (!p || !p->data || id < 1 || id > p->count) return NULL;
    start = p->obj_offsets[id];
    end = (id < p->count) ? p->obj_offsets[id + 1] : p->xref;
    if (start >= end || end > p->len) return NULL;
    obj_id = pb_parse_long(p->data, end, start, &hdr_end);
    if (obj_id != (long)id) return NULL;
    while (hdr_end < end && p->data[hdr_end] == ' ') hdr_end++;
    if (hdr_end > end || end - hdr_end < 6 ||
        memcmp(p->data + hdr_end, "0 obj\n", 6) != 0)
        return NULL;
    start = hdr_end + 6;
    if (end >= start + 8 && memcmp(p->data + end - 8, "\nendobj\n", 8) == 0) end -= 8;
    if (end < start) return NULL;
    if (out_len) *out_len = end - start;
    return p->data + start;
}

static int pb_pdf_kids(const pb_pdf *p, int *ids, int cap) {
    int i, n = 0, pages_id = 0;
    const unsigned char *obj;
    size_t olen = 0, at, close;
    if (!p || !ids || cap <= 0) return 0;
    for (i = 1; i <= p->count; i++) {
        obj = pb_pdf_obj(p, i, &olen);
        if (obj && olen >= sizeof("<< /Type /Pages ") - 1 &&
            memcmp(obj, "<< /Type /Pages ", sizeof("<< /Type /Pages ") - 1) == 0) {
            pages_id = i;
            break;
        }
    }
    if (!pages_id) return 0;
    obj = pb_pdf_obj(p, pages_id, &olen);
    at = pb_mem_find(obj, olen, "/Kids [", 0);
    if (at == (size_t)-1) return 0;
    at += 7;
    close = at;
    while (close < olen && obj[close] != ']') close++;
    while (at < close && n < cap) {
        size_t next = at;
        long oid;
        while (at < close && obj[at] == ' ') at++;
        if (at >= close) break;
        oid = pb_parse_long(obj, close, at, &next);
        at = next;
        while (at < close && obj[at] == ' ') at++;
        if (at + 3 > close || memcmp(obj + at, "0 R", 3) != 0) break;
        at += 3;
        ids[n++] = (int)oid;
    }
    return n;
}

/* Counts page objects from uncompressed page dictionaries and cross-checks
 * both the page tree `/Kids` array and its `/Count` entry. Returns -1 on any
 * inconsistency so tests fail immediately on a desynced page tree. */
static int pb_pdf_page_count(const pb_pdf *p) {
    int ids[PB_PDF_MAX_OBJS];
    int kids_n, i, direct = 0, tree_count = -1;
    const unsigned char *obj;
    size_t olen = 0, at;
    kids_n = pb_pdf_kids(p, ids, PB_PDF_MAX_OBJS);
    for (i = 1; i <= p->count; i++) {
        obj = pb_pdf_obj(p, i, &olen);
        if (!obj) continue;
        if (olen >= sizeof("<< /Type /Page ") - 1 &&
            memcmp(obj, "<< /Type /Page ", sizeof("<< /Type /Page ") - 1) == 0)
            direct++;
        if (olen >= sizeof("<< /Type /Pages ") - 1 &&
            memcmp(obj, "<< /Type /Pages ", sizeof("<< /Type /Pages ") - 1) == 0) {
            at = pb_mem_find(obj, olen, "/Count ", 0);
            if (at != (size_t)-1) tree_count = (int)pb_parse_long(obj, olen, at + 7, NULL);
        }
    }
    if (kids_n <= 0 || kids_n != tree_count || tree_count != direct) return -1;
    return tree_count;
}

static int pb_pdf_page_stream(const pb_pdf *p, int page_index, unsigned char **out,
                              size_t *out_len) {
    int ids[PB_PDF_MAX_OBJS];
    int pages = pb_pdf_kids(p, ids, PB_PDF_MAX_OBJS);
    const unsigned char *pd, *co;
    size_t pdl = 0, col = 0, st, n = 0;
    long content_id;
    if (!out || !out_len || page_index < 0 || page_index >= pages) return 0;
    pd = pb_pdf_obj(p, ids[page_index], &pdl);
    if (!pd) return 0;
    st = pb_mem_find(pd, pdl, "/Contents ", 0);
    if (st == (size_t)-1) return 0;
    content_id = pb_parse_long(pd, pdl, st + 10, NULL);
    co = pb_pdf_obj(p, (int)content_id, &col);
    if (!co) return 0;
    st = pb_mem_find(co, col, "\nstream\n", 0);
    if (st == (size_t)-1 || col - st < 8) return 0;
    {
        size_t lpos = pb_mem_find(co, st, "/Length ", 0);
        if (lpos == (size_t)-1) return 0;
        n = (size_t)pb_parse_long(co, st, lpos + 8, NULL);
    }
    if (n > col - (st + 8)) return 0;
    {
        const unsigned char *data = co + st + 8;
        if (pb_mem_find(co, st, "/Filter /FlateDecode", 0) != (size_t)-1) {
            if (n < 6 || data[0] != 0x78) return 0;
            return yamd_inflate_raw(data + 2, n - 2, out, out_len);
        }
        *out = (unsigned char *)malloc(n + 1);
        if (!*out) return 0;
        if (n) memcpy(*out, data, n);
        (*out)[n] = '\0';
        *out_len = n;
        return 1;
    }
}

static int pb_pdf_page_has_text(const pb_pdf *p, int page_index, const char *needle) {
    unsigned char *buf = NULL;
    size_t len = 0;
    int found = 0;
    if (pb_pdf_page_stream(p, page_index, &buf, &len)) {
        found = pb_mem_find(buf, len, needle, 0) != (size_t)-1;
        free(buf);
    }
    return found;
}

static int pb_render(const char *md, const yamd_pdf_options *opt, unsigned char **raw,
                     size_t *raw_len) {
    char err[256];
    *raw = NULL;
    *raw_len = 0;
    err[0] = '\0';
    if (!yamd_export_pdf(md, strlen(md), opt, NULL, NULL, NULL, NULL, raw, raw_len,
                         err, sizeof err))
        return 0;
    return pb_pdf_has_magic_eof(*raw, *raw_len);
}

static int pb_count_buf(const unsigned char *raw, size_t raw_len) {
    pb_pdf pdf;
    if (!pb_pdf_load(&pdf, raw, raw_len)) return -1;
    return pb_pdf_page_count(&pdf);
}

static int pb_has_text_buf(const unsigned char *raw, size_t raw_len, int page,
                           const char *needle) {
    pb_pdf pdf;
    if (!pb_pdf_load(&pdf, raw, raw_len)) return -1;
    return pb_pdf_page_has_text(&pdf, page, needle);
}

/* Renders "AlphaPara ... <marker> ... BetaPara ..." and returns the page count
 * through *pages (borrowed buffer freed before return). */
static void pb_render_marker_doc(const char *marker, int *pages, int *p0_alpha,
                                 int *p0_beta, int *p1_beta, int *p1_alpha,
                                 int *has_marker_src) {
    char md[1024];
    int n = snprintf(md, sizeof md,
                     "AlphaPara text here.\n\n%s\n\nBetaPara text here.\n",
                     marker ? marker : "");
    unsigned char *raw = NULL;
    size_t raw_len = 0;
    *pages = -1;
    *p0_alpha = *p0_beta = *p1_beta = *p1_alpha = 0;
    *has_marker_src = 0;
    YAMD_CHECK_INT(n > 0 && (size_t)n < sizeof md, 1);
    if (n <= 0 || (size_t)n >= sizeof md) return;
    YAMD_CHECK_INT(pb_render(md, NULL, &raw, &raw_len), 1);
    *pages = pb_count_buf(raw, raw_len);
    if (*pages >= 1) *p0_alpha = pb_has_text_buf(raw, raw_len, 0, "AlphaPara");
    if (*pages >= 1) *p0_beta = pb_has_text_buf(raw, raw_len, 0, "BetaPara");
    if (*pages >= 2) {
        *p1_beta = pb_has_text_buf(raw, raw_len, 1, "BetaPara");
        *p1_alpha = pb_has_text_buf(raw, raw_len, 1, "AlphaPara");
    }
    *has_marker_src = pb_has_text_buf(raw, raw_len, 0, "page-break") == 1 ||
                      pb_has_text_buf(raw, raw_len, 0, "break-before") == 1 ||
                      pb_has_text_buf(raw, raw_len, 0, "break-after") == 1 ||
                      (*pages >= 2 && (pb_has_text_buf(raw, raw_len, 1, "page-break") == 1 ||
                                       pb_has_text_buf(raw, raw_len, 1, "break-before") == 1 ||
                                       pb_has_text_buf(raw, raw_len, 1, "break-after") == 1));
    free(raw);
}

static void case_m11p_h1_option(void) {
    /* FR-IO-009 */
    static const char *const k_md =
        "# OneH1\n\nAlphaPara body.\n\n# TwoH1\n\nBetaPara body.\n"
        "\n# ThreeH1\n\nGammaPara body.\n";
    yamd_pdf_options opts;
    unsigned char *raw = NULL;
    size_t raw_len = 0;

    yamd_pdf_options_init(&opts);
    YAMD_CHECK_INT(opts.page_break_before_h1, 0);
    opts.page_break_before_h1 = 0;
    YAMD_CHECK_INT(pb_render(k_md, &opts, &raw, &raw_len), 1);
    YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 1);
    free(raw);

    /* With page_break_before_h1 = 1 every H1 starts a new page. A leading H1
     * at the document start opens page 1 itself (no empty page before it), so
     * three H1s produce exactly three pages. */
    raw = NULL;
    raw_len = 0;
    opts.page_break_before_h1 = 1;
    YAMD_CHECK_INT(pb_render(k_md, &opts, &raw, &raw_len), 1);
    YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 3);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "OneH1"), 1);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "AlphaPara"), 1);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "TwoH1"), 0);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "TwoH1"), 1);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "BetaPara"), 1);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "ThreeH1"), 0);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 2, "ThreeH1"), 1);
    YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 2, "GammaPara"), 1);
    free(raw);

    /* Level-2 headings do not break; a leading-H1-only document stays 1 page. */
    {
        static const char *const k_h2 = "# OneH1\n\nText.\n\n## SubTwo\n\nMore.\n";
        raw = NULL;
        raw_len = 0;
        YAMD_CHECK_INT(pb_render(k_h2, &opts, &raw, &raw_len), 1);
        YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 1);
        free(raw);
    }
}

static void case_m11p_break_before_html(void) {
    /* FR-IO-009 */
    static const char *const k_markers[] = {
        "<div style=\"page-break-before: always;\"></div>",
        "<div style=\"page-break-before:always\"></div>",
        "<div style=\"PAGE-BREAK-BEFORE :   Always\"></div>",
        "<p style=\"page-break-before:always\">break</p>",
        "<hr class=\"page-break\">",
        "<div class=\"page-break\"></div>"
    };
    size_t i;
    int pages, p0a, p0b, p1b, p1a, src;
    for (i = 0; i < sizeof k_markers / sizeof k_markers[0]; i++) {
        pb_render_marker_doc(k_markers[i], &pages, &p0a, &p0b, &p1b, &p1a, &src);
        YAMD_CHECK_INT(pages, 2);
        YAMD_CHECK_INT(p0a, 1);
        YAMD_CHECK_INT(p0b, 0);
        YAMD_CHECK_INT(p1b, 1);
        YAMD_CHECK_INT(p1a, 0);
        YAMD_CHECK_INT(src, 0);
    }
}

static void case_m11p_break_after_and_css_variants(void) {
    /* FR-IO-009 */
    static const char *const k_markers[] = {
        "<div style=\"page-break-after: always;\"></div>",
        "<div style=\"page-break-after:always\"></div>",
        "<div style=\"Page-Break-After:  Always\"></div>",
        "<div style=\"break-before: page;\"></div>",
        "<div style=\"break-before: always\"></div>",
        "<div style=\"break-after: page\"></div>",
        "<div style=\"break-after: always\"></div>",
        "<div style=\"BREAK-BEFORE:  Page\"></div>"
    };
    size_t i;
    int pages, p0a, p0b, p1b, p1a, src;
    for (i = 0; i < sizeof k_markers / sizeof k_markers[0]; i++) {
        pb_render_marker_doc(k_markers[i], &pages, &p0a, &p0b, &p1b, &p1a, &src);
        YAMD_CHECK_INT(pages, 2);
        YAMD_CHECK_INT(p0a, 1);
        YAMD_CHECK_INT(p0b, 0);
        YAMD_CHECK_INT(p1b, 1);
        YAMD_CHECK_INT(p1a, 0);
        YAMD_CHECK_INT(src, 0);
    }
}

static void case_m11p_non_breaking_and_errors(void) {
    /* FR-IO-009 */
    static const char *const k_plain_html[] = {
        "<div class=\"note\">keep</div>",
        "<div style=\"color: red;\">keep</div>",
        "<div style=\"page-break-before: auto;\"></div>",
        "<div style=\"page-break-after: avoid;\"></div>",
        "<div style=\"break-before: auto\"></div>",
        "<div style=\"break-after: avoid-page\"></div>",
        "<div class=\"page-breaker\">keep</div>",
        "<span style=\"color: blue\">inline</span>",
        "<!-- <div style=\"page-break-before: always\"></div> -->"
    };
    static const char *const k_base = "AlphaPara text here.\n\nBetaPara text here.\n";
    size_t i;
    int pages, p0a, p0b, p1b, p1a, src;
    unsigned char *raw = NULL;
    size_t raw_len = 0;
    char err[128];
    yamd_pdf_options opts;

    YAMD_CHECK_INT(pb_render(k_base, NULL, &raw, &raw_len), 1);
    YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 1);
    free(raw);
    raw = NULL;
    raw_len = 0;

    for (i = 0; i < sizeof k_plain_html / sizeof k_plain_html[0]; i++) {
        pb_render_marker_doc(k_plain_html[i], &pages, &p0a, &p0b, &p1b, &p1a, &src);
        YAMD_CHECK_INT(pages, 1);
        YAMD_CHECK_INT(p0a, 1);
    }

    /* NULL and invalid parameter safety on the export entry point. */
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_export_pdf(NULL, 3, NULL, NULL, NULL, NULL, NULL, &raw, &raw_len,
                                   err, sizeof err),
                   0);
    YAMD_CHECK(raw == NULL);
    YAMD_CHECK_INT(raw_len, 0);
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, NULL, NULL, NULL, NULL, NULL, NULL, &raw_len,
                                   err, sizeof err),
                   0);
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, NULL, NULL, NULL, NULL, NULL, &raw, NULL,
                                   err, sizeof err),
                   0);
    yamd_pdf_options_init(&opts);
    opts.paper = "bogus";
    YAMD_CHECK_INT(yamd_export_pdf(
                       "Alpha\n\n<div style=\"page-break-before: always\"></div>\n\nBeta\n",
                       strlen("Alpha\n\n<div style=\"page-break-before: always\"></div>\n\nBeta\n"),
                       &opts, NULL, NULL, NULL, NULL, &raw, &raw_len, err, sizeof err),
                   0);
    YAMD_CHECK(raw == NULL);
    yamd_pdf_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_pdf(NULL, 0, &opts, NULL, NULL, NULL, NULL, &raw, &raw_len,
                                   err, sizeof err),
                   1);
    YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 1);
    free(raw);
}

static void case_m11p_break_composition(void) {
    /* FR-IO-009 */
    yamd_pdf_options opts;
    unsigned char *raw = NULL;
    size_t raw_len = 0;

    /* Two markers with content between them -> three pages in document order. */
    {
        static const char *const k_two =
            "AlphaPara.\n\n<div style=\"page-break-before: always\"></div>\n\n"
            "BetaPara.\n\n<div style=\"page-break-after: always\"></div>\n\nGammaPara.\n";
        YAMD_CHECK_INT(pb_render(k_two, NULL, &raw, &raw_len), 1);
        YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 3);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "AlphaPara"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "BetaPara"), 0);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "BetaPara"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "GammaPara"), 0);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 2, "GammaPara"), 1);
        free(raw);
    }

    /* Adjacent markers collapse instead of inserting an empty page. */
    raw = NULL;
    raw_len = 0;
    {
        static const char *const k_adj =
            "AlphaPara.\n\n<div style=\"page-break-before: always\"></div>\n\n"
            "<div style=\"page-break-after: always\"></div>\n\nBetaPara.\n";
        YAMD_CHECK_INT(pb_render(k_adj, NULL, &raw, &raw_len), 1);
        YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 2);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "AlphaPara"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "BetaPara"), 1);
        free(raw);
    }

    /* Marker at the very start of the document adds no empty first page. */
    raw = NULL;
    raw_len = 0;
    {
        static const char *const k_lead =
            "<div style=\"page-break-before: always\"></div>\n\nAlphaPara.\n\nBetaPara.\n";
        YAMD_CHECK_INT(pb_render(k_lead, NULL, &raw, &raw_len), 1);
        YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "AlphaPara"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "BetaPara"), 1);
        free(raw);
    }

    /* HTML break right before an H1 plus page_break_before_h1: the H1 starts on
     * the already-fresh page rather than opening a second empty page. */
    raw = NULL;
    raw_len = 0;
    {
        static const char *const k_mix =
            "# H1Alpha\n\nParaA.\n\n<div style=\"page-break-before: always\"></div>\n\n"
            "# H1Beta\n\nParaB.\n\n# H1Gamma\n\nParaC.\n";
        yamd_pdf_options_init(&opts);
        opts.page_break_before_h1 = 1;
        YAMD_CHECK_INT(pb_render(k_mix, &opts, &raw, &raw_len), 1);
        YAMD_CHECK_INT(pb_count_buf(raw, raw_len), 3);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "H1Alpha"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 0, "H1Beta"), 0);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "H1Beta"), 1);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 1, "H1Gamma"), 0);
        YAMD_CHECK_INT(pb_has_text_buf(raw, raw_len, 2, "H1Gamma"), 1);
        free(raw);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-M11P-001", "PDF 一级标题前分页选项关/开精确页数与分页位置（首页不空页）", 1,
      case_m11p_h1_option },
    { "TC-M11P-002", "PDF HTML page-break-before 内联样式与 page-break class 强制分页", 1,
      case_m11p_break_before_html },
    { "TC-M11P-003", "PDF HTML page-break-after 与 CSS break-before/after 及大小写变体分页", 1,
      case_m11p_break_after_and_css_variants },
    { "TC-M11P-004", "PDF 普通 HTML/auto/avoid/注释不误分页且导出空指针与错误参数安全", 1,
      case_m11p_non_breaking_and_errors },
    { "TC-M11P-005", "PDF 多个 HTML 分页标记与 H1 分页组合时页数精确且无多余空白页", 1,
      case_m11p_break_composition }
};

const yamd_test_suite yamd_suite_m11_pagebreak = {
    "m11_pagebreak", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
