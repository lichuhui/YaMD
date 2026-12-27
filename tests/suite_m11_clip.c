/* M11 clipboard multi-format conversion tests: Markdown -> HTML/RTF,
 * HTML -> Markdown (CF_HTML payloads and tables), platform-independent CF_HTML
 * byte-stream wrapping/parsing, and headless yamd_ui multi-format caching. */
#include "test.h"

#include "core/md.h"
#include "service/clipboard_html.h"
#include "service/import_html.h"
#include "shell/ui_cui.h"

#include <stdlib.h>
#include <string.h>

static int test_cf_field(const char *buf, size_t len, const char *key, size_t *out) {
    size_t klen = strlen(key);
    size_t i;
    for (i = 0; i + klen <= len; i++) {
        if ((i == 0 || buf[i - 1] == '\n') && memcmp(buf + i, key, klen) == 0) {
            size_t p = i + klen;
            size_t v = 0;
            if (p >= len || buf[p] < '0' || buf[p] > '9') return 0;
            while (p < len && buf[p] >= '0' && buf[p] <= '9') {
                v = v * 10 + (size_t)(buf[p] - '0');
                p++;
            }
            *out = v;
            return 1;
        }
    }
    return 0;
}

static int count_rows(const yamd_md_node *table, int *cells_in_first_row) {
    const yamd_md_node *row;
    int rows = 0;
    *cells_in_first_row = 0;
    if (!table) return 0;
    for (row = table->first_child; row; row = row->next) {
        if (row->type == YAMD_MD_TABLE_ROW) {
            const yamd_md_node *cell;
            int cells = 0;
            rows++;
            for (cell = row->first_child; cell; cell = cell->next) {
                if (cell->type == YAMD_MD_TABLE_CELL) cells++;
            }
            if (rows == 1) *cells_in_first_row = cells;
        }
    }
    return rows;
}

static const yamd_md_node *find_first_table(yamd_md_document *doc) {
    yamd_md_node *root = yamd_md_root(doc);
    yamd_md_node *child;
    for (child = root ? root->first_child : NULL; child; child = child->next) {
        if (child->type == YAMD_MD_TABLE) return child;
    }
    return NULL;
}

static void case_md_to_html_rtf(void) {
    const char *md = "# 标题\n\n**粗体** 文本\n\n| 列A | 列B |\n| --- | --- |\n| 1 | 2 |\n";
    const char *evil = "<script>alert(1)</script>\n\n<strong>raw</strong>\n";
    char *html = NULL;
    size_t html_len = 0;
    char *rtf = NULL;
    char *frag_only = NULL;
    size_t frag_len = 0;

    /* FR-CLIP-001 */
    /* FR-CLIP-002 */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(md, strlen(md), &html, &html_len, &rtf), 1);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK_INT((long long)html_len, (long long)strlen(html));
        YAMD_CHECK(strstr(html, "<strong>粗体</strong>") != NULL);
        YAMD_CHECK(strstr(html, "<h1") != NULL && strstr(html, "标题</h1>") != NULL);
        YAMD_CHECK(strstr(html, "<table>") != NULL);
        YAMD_CHECK(strstr(html, "<nav") == NULL);
        YAMD_CHECK(strstr(html, "<html") == NULL && strstr(html, "<body") == NULL);
    }
    YAMD_CHECK(rtf != NULL);
    if (rtf) YAMD_CHECK(strncmp(rtf, "{\\rtf1", 6) == 0);
    free(html);
    free(rtf);
    html = NULL;
    rtf = NULL;

    /* NFR-SEC-004: raw script/HTML tags must be escaped, never executable tags. */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(evil, strlen(evil), &html, &html_len, &rtf), 1);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(strstr(html, "<script") == NULL);
        YAMD_CHECK(strstr(html, "<strong>") == NULL);
        YAMD_CHECK(strstr(html, "&lt;script&gt;") != NULL);
    }
    free(html);
    free(rtf);
    html = NULL;
    rtf = NULL;

    /* out_rtf is optional; caller may pass NULL to skip RTF generation. */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html("**ok**", 6, &frag_only, &frag_len, NULL), 1);
    YAMD_CHECK(frag_only != NULL);
    if (frag_only) YAMD_CHECK(strstr(frag_only, "<strong>ok</strong>") != NULL);
    free(frag_only);
}

static void case_html_to_md_clean(void) {
    const char *html =
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Secret Title</title>"
        "<style>.x{color:red} .y{font-weight:bold}</style></head>"
        "<body><h1>标题</h1>"
        "<p><strong>粗体</strong> 和 <b>加粗</b> <a href=\"https://example.com\">示例链接</a> A &amp; B</p>"
        "<script>alert('evil')</script>"
        "<STYLE>.late{color:blue}</STYLE>"
        "</body></html>";
    char *md = NULL;
    size_t md_len = 0;

    /* FR-CLIP-003 */
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(html, strlen(html), &md, &md_len), 1);
    YAMD_CHECK(md != NULL);
    if (md) {
        YAMD_CHECK_STR(md, "# 标题\n\n**粗体** 和 **加粗** [示例链接](https://example.com) A & B\n");
        YAMD_CHECK_INT((long long)md_len, (long long)strlen(md));
        YAMD_CHECK(strstr(md, "Title") == NULL && strstr(md, "Secret") == NULL);
        YAMD_CHECK(strstr(md, "color:") == NULL && strstr(md, ".late") == NULL);
        YAMD_CHECK(strstr(md, "alert") == NULL && strstr(md, "<script") == NULL);
        YAMD_CHECK(md_len > 1 && md[md_len - 1] == '\n' && md[md_len - 2] != '\n');
    }
    free(md);
}

static void case_html_table_to_md(void) {
    const char *html =
        "<table style=\"border-collapse:collapse\"><thead><tr><th>名称</th><th>值</th></tr></thead>"
        "<tbody><tr><td>A</td><td>12</td></tr><tr><td>B</td><td>34</td></tr></tbody></table>";
    char *md = NULL;
    size_t md_len = 0;
    yamd_md_options gfm;
    yamd_md_document *doc;
    const yamd_md_node *table;
    int cells = 0, rows;

    /* FR-TBL-007 */
    /* FR-CLIP-003 */
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(html, strlen(html), &md, &md_len), 1);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    YAMD_CHECK(strstr(md, "| 名称 | 值 |") != NULL);
    YAMD_CHECK(strstr(md, "| --- | --- |") != NULL);
    YAMD_CHECK(strstr(md, "| A | 12 |") != NULL);
    YAMD_CHECK(strstr(md, "| B | 34 |") != NULL);
    YAMD_CHECK_INT(yamd_cf_html_is_html_table_md(md, md_len), 1);

    /* Independent proof: GFM parser sees a real table with expected shape. */
    yamd_md_options_gfm(&gfm);
    doc = yamd_md_parse(md, md_len, &gfm);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        table = find_first_table(doc);
        YAMD_CHECK(table != NULL);
        rows = count_rows(table, &cells);
        YAMD_CHECK_INT(rows, 3);
        YAMD_CHECK_INT(cells, 2);
        yamd_md_free(doc);
    }
    free(md);
}

static void case_cf_html_roundtrip(void) {
    const char *frag = "<p>你好 <b>world</b></p>";
    size_t frag_len = strlen(frag);
    char *cf = NULL;
    size_t cf_len = 0;
    size_t start_html = 0, end_html = 0, start_frag = 0, end_frag = 0;
    char *ex = NULL;
    size_t ex_len = 0;

    /* FR-CLIP-001 */
    YAMD_CHECK_INT(yamd_cf_html_wrap(frag, frag_len, &cf, &cf_len), 1);
    YAMD_CHECK(cf != NULL);
    if (!cf) return;
    YAMD_CHECK_INT((long long)cf_len, (long long)strlen(cf));
    YAMD_CHECK(cf[cf_len] == '\0');

    YAMD_CHECK_INT(test_cf_field(cf, cf_len, "StartHTML:", &start_html), 1);
    YAMD_CHECK_INT(test_cf_field(cf, cf_len, "EndHTML:", &end_html), 1);
    YAMD_CHECK_INT(test_cf_field(cf, cf_len, "StartFragment:", &start_frag), 1);
    YAMD_CHECK_INT(test_cf_field(cf, cf_len, "EndFragment:", &end_frag), 1);

    YAMD_CHECK(start_html < end_html && end_html == cf_len);
    if (end_html == cf_len && end_html >= 9) {
        YAMD_CHECK_MEM(cf + start_html, "<html>", 6);
        YAMD_CHECK_MEM(cf + end_html - 9, "</html>\r\n", 9);
    }
    YAMD_CHECK(start_frag <= end_frag && end_frag <= cf_len);
    if (start_frag <= end_frag && end_frag <= cf_len) {
        YAMD_CHECK_INT((long long)(end_frag - start_frag), (long long)frag_len);
        YAMD_CHECK_MEM(cf + start_frag, frag, frag_len);
        YAMD_CHECK(strncmp(cf + start_frag - strlen("<!--StartFragment-->"),
                           "<!--StartFragment-->", strlen("<!--StartFragment-->")) == 0);
    }
    {
        const char *smark = strstr(cf, "<!--StartFragment-->");
        const char *emark = strstr(cf, "<!--EndFragment-->");
        YAMD_CHECK(smark != NULL && emark != NULL);
        if (smark && emark) {
            YAMD_CHECK_INT((long long)(smark - cf) + (long long)strlen("<!--StartFragment-->"),
                           (long long)start_frag);
            YAMD_CHECK_INT((long long)(emark - cf), (long long)end_frag);
        }
    }

    YAMD_CHECK_INT(yamd_cf_html_extract(cf, cf_len, &ex, &ex_len), 1);
    YAMD_CHECK(ex != NULL);
    if (ex) {
        YAMD_CHECK_INT((long long)ex_len, (long long)frag_len);
        YAMD_CHECK_STR(ex, frag);
        YAMD_CHECK(ex[ex_len] == '\0');
    }
    free(ex);
    ex = NULL;

    /* Trailing NUL followed by non-zero allocator slack must never be scanned. */
    {
        size_t total = cf_len + 32;
        char *padded = (char *)malloc(total);
        size_t k;
        YAMD_CHECK(padded != NULL);
        if (padded) {
            memcpy(padded, cf, cf_len);
            padded[cf_len] = '\0';
            for (k = cf_len + 1; k < total; k++) padded[k] = 'Z';
            YAMD_CHECK_INT(yamd_cf_html_extract(padded, total, &ex, &ex_len), 1);
            YAMD_CHECK_STR(ex, frag);
            free(ex);
            ex = NULL;
            free(padded);
        }
    }
    free(cf);
}

static void case_cf_html_fallbacks(void) {
    char *ex = NULL;
    size_t ex_len = 0;

    /* FR-CLIP-001 */
    /* Out-of-range numeric offsets fall back safely to <body>. */
    {
        const char *bad_range =
            "Version:0.9\r\nStartFragment:999999\r\nEndFragment:1000000\r\n"
            "<html><body><b>ok</b></body></html>\r\n";
        YAMD_CHECK_INT(yamd_cf_html_extract(bad_range, strlen(bad_range), &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<b>ok</b>");
        YAMD_CHECK_INT((long long)ex_len, (long long)strlen("<b>ok</b>"));
        free(ex);
        ex = NULL;
    }

    /* Non-numeric offsets fall back safely. */
    {
        const char *bad_alpha =
            "Version:0.9\r\nStartFragment:abc\r\nEndFragment:12\r\n"
            "<body><i>alpha</i></body>";
        YAMD_CHECK_INT(yamd_cf_html_extract(bad_alpha, strlen(bad_alpha), &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<i>alpha</i>");
        free(ex);
        ex = NULL;
    }

    /* start > end is rejected and falls back to <body>. */
    {
        const char *inverted =
            "StartFragment:50\r\nEndFragment:20\r\n<body><u>inv</u></body>";
        YAMD_CHECK_INT(yamd_cf_html_extract(inverted, strlen(inverted), &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<u>inv</u>");
        free(ex);
        ex = NULL;
    }

    /* Missing headers use fragment comment markers before <body>. */
    {
        const char *markers =
            "junk\r\n<!--StartFragment--><p>标记</p><!--EndFragment-->\r\n<body>other</body>";
        YAMD_CHECK_INT(yamd_cf_html_extract(markers, strlen(markers), &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<p>标记</p>");
        free(ex);
        ex = NULL;
    }

    /* No headers/markers/body: whole input returned; leading BOM stripped. */
    {
        const char *bom_frag = "\xEF\xBB\xBF<b>frag</b>";
        YAMD_CHECK_INT(yamd_cf_html_extract(bom_frag, strlen(bom_frag), &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<b>frag</b>");
        YAMD_CHECK_INT((long long)ex_len, (long long)strlen("<b>frag</b>"));
        free(ex);
        ex = NULL;
    }

    /* Truncated tiny inputs never read out of bounds. */
    {
        const char *tiny = "<";
        YAMD_CHECK_INT(yamd_cf_html_extract(tiny, 1, &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "<");
        free(ex);
        ex = NULL;
    }
}

static void case_ui_headless_multiformat(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    char *html = NULL, *rtf = NULL;
    size_t hlen = 0;
    const char *md = "**加粗**";

    /* FR-CLIP-001 */
    /* FR-CLIP-002 */
    YAMD_CHECK(ui != NULL);
    if (!ui) return;

    yamd_ui_clipboard_set_html_rtf(ui, "plain", "<b>html</b>", "{\\rtf1 rtf}");
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "plain");
    YAMD_CHECK_STR(yamd_ui_clipboard_html(ui), "<b>html</b>");
    YAMD_CHECK_STR(yamd_ui_clipboard_rtf(ui), "{\\rtf1 rtf}");

    /* Markdown selection -> multi-format clipboard as one unit. */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(md, strlen(md), &html, &hlen, &rtf), 1);
    if (html) {
        yamd_ui_clipboard_set_html_rtf(ui, "加粗", html, rtf);
        YAMD_CHECK_STR(yamd_ui_clipboard(ui), "加粗");
        YAMD_CHECK(yamd_ui_clipboard_html(ui) != NULL &&
                   strstr(yamd_ui_clipboard_html(ui), "<strong>加粗</strong>") != NULL);
        YAMD_CHECK(yamd_ui_clipboard_rtf(ui) != NULL &&
                   strncmp(yamd_ui_clipboard_rtf(ui), "{\\rtf1", 6) == 0);
    }
    free(html);
    free(rtf);
    html = NULL;
    rtf = NULL;

    /* Plain-only set clears HTML and RTF caches (no stale rich paste). */
    yamd_ui_clipboard_set(ui, "only text");
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "only text");
    YAMD_CHECK(yamd_ui_clipboard_html(ui) == NULL);
    YAMD_CHECK(yamd_ui_clipboard_rtf(ui) == NULL);

    /* NULL rich formats omit them without disturbing plain text. */
    yamd_ui_clipboard_set_html_rtf(ui, "t", "<i>x</i>", NULL);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "t");
    YAMD_CHECK_STR(yamd_ui_clipboard_html(ui), "<i>x</i>");
    YAMD_CHECK(yamd_ui_clipboard_rtf(ui) == NULL);

    yamd_ui_clipboard_set_html_rtf(NULL, "t", "h", "r");
    YAMD_CHECK(yamd_ui_clipboard_html(NULL) == NULL);
    YAMD_CHECK(yamd_ui_clipboard_rtf(NULL) == NULL);

    yamd_ui_destroy(ui);
    yamd_ui_destroy(NULL);
}

static void case_argument_and_empty_edges(void) {
    char dummy = 0;
    char *html = &dummy, *rtf = &dummy, *md = &dummy, *cf = &dummy, *ex = &dummy;
    size_t hlen = 99, mlen = 99, clen = 99, ex_len = 99;

    /* FR-CLIP-001 */
    /* FR-CLIP-003 */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(NULL, 4, &html, &hlen, &rtf), 0);
    YAMD_CHECK(html == NULL && rtf == NULL && hlen == 0);

    html = &dummy;
    rtf = &dummy;
    hlen = 99;
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html("abc", 3, NULL, &hlen, &rtf), 0);
    YAMD_CHECK(html == &dummy && rtf == NULL && hlen == 0);

    html = &dummy;
    rtf = &dummy;
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html("abc", 3, &html, NULL, &rtf), 0);
    YAMD_CHECK(html == NULL && rtf == NULL);

    /* len == 0 allows NULL markdown and yields "" HTML and minimal RTF. */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(NULL, 0, &html, &hlen, &rtf), 1);
    YAMD_CHECK_STR(html, "");
    YAMD_CHECK_INT((long long)hlen, 0);
    YAMD_CHECK(rtf != NULL && strncmp(rtf, "{\\rtf", 5) == 0);
    free(html);
    free(rtf);
    html = NULL;
    rtf = NULL;

    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(NULL, 3, &md, &mlen), 0);
    YAMD_CHECK(md == NULL && mlen == 0);
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown("<b>x</b>", 8, NULL, &mlen), 0);
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown("<b>x</b>", 8, &md, NULL), 0);

    /* Empty or script/style-only HTML returns 1 with "". */
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown("", 0, &md, &mlen), 1);
    YAMD_CHECK_STR(md, "");
    YAMD_CHECK_INT((long long)mlen, 0);
    free(md);
    md = NULL;

    {
        const char *only_script = "<script>alert(1)</script><style>.a{}</style>";
        YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(only_script, strlen(only_script), &md, &mlen), 1);
        YAMD_CHECK_STR(md, "");
        YAMD_CHECK_INT((long long)mlen, 0);
        free(md);
        md = NULL;
    }

    /* HTML fragment without <html>/<body> converts normally. */
    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown("<b>x</b>", 8, &md, &mlen), 1);
    YAMD_CHECK_STR(md, "**x**\n");
    YAMD_CHECK_INT((long long)mlen, 6);
    free(md);
    md = NULL;

    YAMD_CHECK_INT(yamd_cf_html_wrap(NULL, 3, &cf, &clen), 0);
    YAMD_CHECK(cf == NULL && clen == 0);
    YAMD_CHECK_INT(yamd_cf_html_wrap("x", 1, NULL, &clen), 0);
    YAMD_CHECK_INT(clen, 0);

    YAMD_CHECK_INT(yamd_cf_html_wrap(NULL, 0, &cf, &clen), 1);
    YAMD_CHECK(cf != NULL && clen > 0);
    if (cf) {
        YAMD_CHECK_INT(yamd_cf_html_extract(cf, clen, &ex, &ex_len), 1);
        YAMD_CHECK_STR(ex, "");
        YAMD_CHECK_INT((long long)ex_len, 0);
        free(ex);
        ex = NULL;
    }
    free(cf);
    cf = NULL;

    ex = &dummy;
    ex_len = 99;
    YAMD_CHECK_INT(yamd_cf_html_extract(NULL, 2, &ex, &ex_len), 0);
    YAMD_CHECK(ex == NULL && ex_len == 0);
    YAMD_CHECK_INT(yamd_cf_html_extract("x", 1, NULL, &ex_len), 0);
    YAMD_CHECK_INT(ex_len, 0);
    YAMD_CHECK_INT(yamd_cf_html_extract("", 0, &ex, &ex_len), 1);
    YAMD_CHECK_STR(ex, "");
    free(ex);
}

static void case_cf_html_pipeline_and_unclosed(void) {
    const char *doc_html =
        "<html><head><STYLE type=\"text/css\">table{border:1px solid}</STYLE><title>T</title></head>"
        "<body><p>首段</p><header>页眉保留</header><p>尾段</p></body></html>";
    char *cf = NULL, *frag = NULL, *md = NULL;
    size_t cf_len = 0, frag_len = 0, md_len = 0;

    /* FR-CLIP-003 */
    /* Full CF_HTML byte stream -> fragment -> Markdown: no header or CSS text. */
    YAMD_CHECK_INT(yamd_cf_html_wrap(doc_html, strlen(doc_html), &cf, &cf_len), 1);
    YAMD_CHECK(cf != NULL);
    if (cf) {
        YAMD_CHECK_INT(yamd_cf_html_extract(cf, cf_len, &frag, &frag_len), 1);
        YAMD_CHECK(frag != NULL);
        if (frag) {
            YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(frag, frag_len, &md, &md_len), 1);
            YAMD_CHECK(md != NULL);
            if (md) {
                YAMD_CHECK(strstr(md, "首段") != NULL && strstr(md, "尾段") != NULL);
                /* <header> must not be stripped by a prefix match on <head>. */
                YAMD_CHECK(strstr(md, "页眉保留") != NULL);
                YAMD_CHECK(strstr(md, "border:") == NULL && strstr(md, "StartHTML") == NULL);
                YAMD_CHECK(strstr(md, "<title") == NULL);
                YAMD_CHECK_INT((long long)md_len, (long long)strlen(md));
            }
            free(md);
            md = NULL;
        }
        free(frag);
        frag = NULL;
    }
    free(cf);
    cf = NULL;

    /* Unclosed blocks: non-destructive handoff to import_html, safe return. */
    {
        const char *unclosed_style = "<p>之前</p><style>.unclosed{color:blue";
        YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(unclosed_style, strlen(unclosed_style),
                                                      &md, &md_len), 1);
        YAMD_CHECK(md != NULL);
        free(md);
        md = NULL;

        const char *unclosed_script = "<script>if (a < b) {";
        YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(unclosed_script, strlen(unclosed_script),
                                                      &md, &md_len), 1);
        YAMD_CHECK(md != NULL);
        YAMD_CHECK_STR(md, "");
        free(md);
        md = NULL;
    }

    /* Case-insensitive closing tags with whitespace before '>'. */
    {
        const char *mixed_case = "<ScRiPt type=\"text/javascript\">evil()</sCrIpT ><p>干净</p>";
        YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(mixed_case, strlen(mixed_case), &md, &md_len), 1);
        YAMD_CHECK_STR(md, "干净\n");
        free(md);
    }
}

static void case_md_table_clipboard_roundtrip(void) {
    const char *md_in = "| 名称 | 值 |\n| --- | --- |\n| A | 12 |\n";
    char *html = NULL, *md_out = NULL;
    size_t hlen = 0, mlen = 0;
    yamd_md_options gfm;
    yamd_md_document *doc;
    const yamd_md_node *table;
    int cells = 0, rows;
    char *baseline = NULL;
    size_t baseline_len = 0;
    char err[64];

    /* FR-CLIP-001 */
    /* FR-CLIP-003 */
    /* FR-TBL-007 */
    YAMD_CHECK_INT(yamd_clipboard_markdown_to_html(md_in, strlen(md_in), &html, &hlen, NULL), 1);
    YAMD_CHECK(html != NULL);
    if (!html) return;

    /* Baseline importer also turns the rendered table into pipe syntax. */
    YAMD_CHECK_INT(yamd_import_html_to_markdown(html, hlen, &baseline, &baseline_len,
                                                err, sizeof err), 1);
    YAMD_CHECK(baseline != NULL && strstr(baseline, "| 名称 | 值 |") != NULL);
    free(baseline);

    YAMD_CHECK_INT(yamd_clipboard_html_to_markdown(html, hlen, &md_out, &mlen), 1);
    YAMD_CHECK(md_out != NULL);
    if (md_out) {
        YAMD_CHECK_STR(md_out, "| 名称 | 值 |\n| --- | --- |\n| A | 12 |\n");
        YAMD_CHECK_INT(yamd_cf_html_is_html_table_md(md_out, mlen), 1);
        yamd_md_options_gfm(&gfm);
        doc = yamd_md_parse(md_out, mlen, &gfm);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            table = find_first_table(doc);
            rows = count_rows(table, &cells);
            YAMD_CHECK(rows == 2 && cells == 2);
            yamd_md_free(doc);
        }
    }
    free(md_out);
    free(html);

    /* Negative check for the table-line recogniser. */
    {
        const char *not_table = "普通段落\n---\n另一段含 | 竖线但不是分隔行\n";
        YAMD_CHECK_INT(yamd_cf_html_is_html_table_md(not_table, strlen(not_table)), 0);
        YAMD_CHECK_INT(yamd_cf_html_is_html_table_md(NULL, 0), 0);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-M11C-001", "Markdown 转剪贴板 HTML 与 RTF：粗体/标题/表格标签、RTF 头、脚本与原生标签转义", 2,
      case_md_to_html_rtf },
    { "TC-M11C-002", "HTML 转 Markdown：标题粗斜体链接实体正确，head/style/script 文本不混入", 2,
      case_html_to_md_clean },
    { "TC-M11C-003", "HTML 表格粘贴转 GFM 管道表并经 GFM 解析器验证表头与行数", 2,
      case_html_table_to_md },
    { "TC-M11C-004", "CF_HTML 包装与解析中文往返：字节偏移精确、尾部 NUL 与分配冗余安全处理", 2,
      case_cf_html_roundtrip },
    { "TC-M11C-005", "CF_HTML 畸形偏移回退：超界、非数字、倒置区间与 BOM/标记/body 回退", 2,
      case_cf_html_fallbacks },
    { "TC-M11C-006", "headless yamd_ui 多格式剪贴板：三格式并存、纯文本 set 清空富格式缓存、销毁无泄漏", 5,
      case_ui_headless_multiformat },
    { "TC-M11C-007", "剪贴板转换边界：NULL/空参数 out 置空、空输入规则、无 body 碎片与无效偏移", 2,
      case_argument_and_empty_edges },
    { "TC-M11C-008", "CF_HTML 完整流程转 Markdown 无 CSS 混入、<header> 保留与未闭合标签安全", 2,
      case_cf_html_pipeline_and_unclosed },
    { "TC-M11C-009", "Markdown 表格经剪贴板 HTML 往返仍为合法 GFM 表格，表格识别辅助不误报", 2,
      case_md_table_clipboard_roundtrip }
};

const yamd_test_suite yamd_suite_m11_clip = {
    "m11_clip", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
