#include "service/clipboard_html.h"

#include "core/md.h"
#include "service/export_rtf.h"
#include "service/import_html.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CF_MARK_OPEN "<!--StartFragment-->"
#define CF_MARK_CLOSE "<!--EndFragment-->"

static int clip_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

static unsigned char ascii_lower(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + (unsigned char)('a' - 'A'));
    }
    return c;
}

static int ascii_ieq(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        if (ascii_lower((unsigned char)a[i]) != ascii_lower((unsigned char)b[i])) return 0;
    }
    return 1;
}

/* Bounded substring search (memmem equivalent); returns (size_t)-1 if absent. */
static size_t find_bytes(const char *hay, size_t hay_len, size_t from, const char *needle,
                         size_t needle_len) {
    size_t i;
    if (needle_len == 0) return from <= hay_len ? from : (size_t)-1;
    if (from > hay_len || needle_len > hay_len - from) return (size_t)-1;
    for (i = from; i <= hay_len - needle_len; i++) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, needle_len) == 0) return i;
    }
    return (size_t)-1;
}

static size_t find_bytes_ci(const char *hay, size_t hay_len, size_t from, const char *needle,
                            size_t needle_len) {
    size_t i;
    if (needle_len == 0) return from <= hay_len ? from : (size_t)-1;
    if (from > hay_len || needle_len > hay_len - from) return (size_t)-1;
    for (i = from; i <= hay_len - needle_len; i++) {
        if (ascii_lower((unsigned char)hay[i]) == ascii_lower((unsigned char)needle[0]) &&
            ascii_ieq(hay + i, needle, needle_len)) {
            return i;
        }
    }
    return (size_t)-1;
}

static int is_tag_boundary(char c) {
    return c == '>' || c == '/' || clip_is_space(c);
}

/* Finds the `>` closing an opening tag, skipping quoted attribute values.
 * Returns index of `>` or (size_t)-1 if none exists before `len`. */
static size_t find_tag_end(const char *s, size_t len, size_t from) {
    size_t p = from;
    while (p < len) {
        char c = s[p];
        if (c == '\'' || c == '"') {
            char q = c;
            p++;
            while (p < len && s[p] != q) p++;
            if (p < len) p++;
            continue;
        }
        if (c == '>') return p;
        p++;
    }
    return (size_t)-1;
}

static int tag_is_self_closing(const char *s, size_t tag_start, size_t gt) {
    size_t p = gt;
    while (p > tag_start + 1 && clip_is_space(s[p - 1])) p--;
    return p > tag_start + 1 && s[p - 1] == '/';
}

/* Finds the closing `</tag ...>` for `tag` (tlen bytes), returning the index of
 * `<` or (size_t)-1, and storing the offset just past the closing `>` in
 * `*out_end` when found. */
static size_t find_close_tag(const char *s, size_t len, size_t from, const char *tag, size_t tlen,
                             size_t *out_end) {
    size_t q = from;
    while (q < len) {
        size_t hit = find_bytes(s, len, q, "</", 2);
        size_t after;
        size_t gt;
        if (hit == (size_t)-1) return (size_t)-1;
        after = hit + 2;
        if (after < len && tlen < len - after && ascii_ieq(s + after, tag, tlen) &&
            is_tag_boundary(s[after + tlen])) {
            gt = find_tag_end(s, len, after + tlen);
            if (gt == (size_t)-1) return (size_t)-1;
            *out_end = gt + 1;
            return hit;
        }
        q = after;
    }
    return (size_t)-1;
}

static const char *const k_drop_tags[] = { "head", "style", "script" };

/* Removes head/style/script ranges with bounded, linear-time scanning. On any
 * unclosed or malformed block, preserves the remaining input verbatim. */
static char *prestrip_html(const char *html, size_t len, size_t *out_len) {
    char *out;
    size_t i = 0, w = 0;
    if (len == (size_t)-1) return NULL;
    out = (char *)malloc(len + 1);
    if (!out) return NULL;
    while (i < len) {
        if (html[i] == '<') {
            size_t t;
            int handled = 0;
            for (t = 0; t < sizeof(k_drop_tags) / sizeof(k_drop_tags[0]); t++) {
                const char *tag = k_drop_tags[t];
                size_t tlen = strlen(tag);
                if (i + 1 + tlen < len && ascii_ieq(html + i + 1, tag, tlen) &&
                    is_tag_boundary(html[i + 1 + tlen])) {
                    size_t gt = find_tag_end(html, len, i + 1 + tlen);
                    if (gt == (size_t)-1) {
                        memcpy(out + w, html + i, len - i);
                        w += len - i;
                        i = len;
                    } else if (tag_is_self_closing(html, i, gt)) {
                        i = gt + 1;
                    } else {
                        size_t close_end = 0;
                        size_t close_hit =
                            find_close_tag(html, len, gt + 1, tag, tlen, &close_end);
                        if (close_hit == (size_t)-1) {
                            memcpy(out + w, html + i, len - i);
                            w += len - i;
                            i = len;
                        } else {
                            i = close_end;
                        }
                    }
                    handled = 1;
                    break;
                }
            }
            if (handled) continue;
        }
        out[w++] = html[i++];
    }
    out[w] = '\0';
    *out_len = w;
    return out;
}

int yamd_clipboard_markdown_to_html(const char *md, size_t len, char **out_html,
                                   size_t *out_len, char **out_rtf) {
    yamd_md_options mopts;
    yamd_md_html_export_options eopts;
    yamd_md_document *doc = NULL;
    yamd_md_buf hbuf;
    size_t hlen;
    char *html_copy = NULL;
    char *rtf = NULL;
    size_t rtf_len = 0;
    char err[128];

    if (out_html) *out_html = NULL;
    if (out_len) *out_len = 0;
    if (out_rtf) *out_rtf = NULL;
    if (!out_html || !out_len || (!md && len > 0)) return 0;

    yamd_md_options_typora(&mopts);
    doc = yamd_md_parse(md ? md : "", len, &mopts);
    if (!doc) return 0;
    memset(&eopts, 0, sizeof eopts);
    eopts.outline = 0;
    yamd_md_buf_init(&hbuf);
    yamd_md_render_html_export(doc, &hbuf, &eopts);
    yamd_md_free(doc);

    hlen = hbuf.len;
    if (hlen == (size_t)-1) {
        yamd_md_buf_free(&hbuf);
        return 0;
    }
    html_copy = (char *)malloc(hlen + 1);
    if (!html_copy) {
        yamd_md_buf_free(&hbuf);
        return 0;
    }
    if (hlen > 0) memcpy(html_copy, hbuf.data, hlen);
    html_copy[hlen] = '\0';
    yamd_md_buf_free(&hbuf);

    if (out_rtf) {
        if (yamd_export_rtf(md ? md : "", len, 0, &rtf, &rtf_len, err, sizeof err) && rtf) {
            *out_rtf = rtf;
        } else {
            free(rtf);
            *out_rtf = NULL;
        }
    }
    *out_html = html_copy;
    *out_len = hlen;
    return 1;
}

int yamd_clipboard_html_to_markdown(const char *html, size_t len, char **out_md,
                                   size_t *out_len) {
    char *clean = NULL;
    size_t clean_len = 0;
    char *raw_md = NULL;
    size_t raw_len = 0;
    char err[128];
    char *res;
    size_t st, en, body_len, res_len;
    int ok;

    if (out_md) *out_md = NULL;
    if (out_len) *out_len = 0;
    if (!out_md || !out_len || (!html && len > 0)) return 0;

    clean = prestrip_html(html ? html : "", len, &clean_len);
    if (!clean) return 0;
    ok = yamd_import_html_to_markdown(clean, clean_len, &raw_md, &raw_len, err, sizeof err);
    free(clean);
    if (!ok || !raw_md) {
        free(raw_md);
        return 0;
    }

    st = 0;
    en = raw_len;
    while (st < en && clip_is_space(raw_md[st])) st++;
    while (en > st && clip_is_space(raw_md[en - 1])) en--;
    body_len = en - st;
    res_len = body_len > 0 ? body_len + 1 : 0;
    res = (char *)malloc(res_len + 1);
    if (!res) {
        free(raw_md);
        return 0;
    }
    if (body_len > 0) {
        memcpy(res, raw_md + st, body_len);
        res[body_len] = '\n';
    }
    res[res_len] = '\0';
    free(raw_md);
    *out_md = res;
    *out_len = res_len;
    return 1;
}

int yamd_cf_html_wrap(const char *fragment, size_t frag_len, char **out,
                      size_t *out_len) {
    static const char k_header_fmt[] =
        "Version:0.9\r\n"
        "StartHTML:%010llu\r\n"
        "EndHTML:%010llu\r\n"
        "StartFragment:%010llu\r\n"
        "EndFragment:%010llu\r\n";
    static const char k_open[] = "<html>\r\n<body>\r\n" CF_MARK_OPEN;
    static const char k_close[] = CF_MARK_CLOSE "\r\n</body>\r\n</html>\r\n";
    const size_t open_len = strlen(k_open);
    const size_t close_len = strlen(k_close);
    size_t start_html = 0, start_frag = 0, end_frag = 0, end_html = 0;
    size_t header_len = 0;
    char hdr[256];
    char *buf;
    int iter, n = 0, converged = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len || (!fragment && frag_len > 0)) return 0;
    if (frag_len > (size_t)-1 - open_len - close_len - 1024) return 0;

    /* %010llu pads to at least 10 characters; iterate so that even an offset
     * exceeding 10 digits has a settled header length before offsets are fixed. */
    for (iter = 0; iter < 8; iter++) {
        start_frag = start_html + open_len;
        end_frag = start_frag + frag_len;
        end_html = end_frag + close_len;
        n = snprintf(hdr, sizeof hdr, k_header_fmt,
                     (unsigned long long)start_html, (unsigned long long)end_html,
                     (unsigned long long)start_frag, (unsigned long long)end_frag);
        if (n < 0 || (size_t)n >= sizeof hdr) return 0;
        if ((size_t)n == start_html) {
            converged = 1;
            break;
        }
        start_html = (size_t)n;
    }
    if (!converged) return 0;
    header_len = (size_t)n;
    if (start_html != header_len || end_html == (size_t)-1) return 0;

    buf = (char *)malloc(end_html + 1);
    if (!buf) return 0;
    memcpy(buf, hdr, header_len);
    memcpy(buf + start_html, k_open, open_len);
    if (frag_len > 0) memcpy(buf + start_frag, fragment, frag_len);
    memcpy(buf + end_frag, k_close, close_len);
    buf[end_html] = '\0';
    *out = buf;
    *out_len = end_html;
    return 1;
}

/* Parses one `Key: <digits>` header line within [start_pos, limit). Strict:
 * digits only (token ends at whitespace or limit), overflow checked, value <= n. */
static int parse_cf_size(const char *buf, size_t start_pos, size_t limit, size_t n,
                         const char *key, size_t key_len, size_t *out_val) {
    size_t from = start_pos;
    while (from < limit) {
        size_t hit = find_bytes(buf, limit, from, key, key_len);
        size_t p;
        size_t v = 0;
        int overflow = 0;
        if (hit == (size_t)-1) return 0;
        from = hit + key_len;
        if (hit != start_pos && buf[hit - 1] != '\n') continue;
        p = hit + key_len;
        while (p < limit && (buf[p] == ' ' || buf[p] == '\t')) p++;
        if (p >= limit || buf[p] < '0' || buf[p] > '9') continue;
        while (p < limit && buf[p] >= '0' && buf[p] <= '9') {
            size_t d = (size_t)(buf[p] - '0');
            if (v > ((size_t)-1 - d) / 10) overflow = 1;
            if (!overflow) v = v * 10 + d;
            p++;
        }
        if (!overflow && (p == limit || clip_is_space(buf[p])) && v <= n) {
            *out_val = v;
            return 1;
        }
    }
    return 0;
}

static size_t utf8_bom_len(const char *s, size_t n) {
    if (n >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB &&
        (unsigned char)s[2] == 0xBF) {
        return 3;
    }
    return 0;
}

/* Finds `<body` or `</body` (whichever prefix in `prefix`, 5 bytes) with a tag
 * name boundary; returns index of `<` or (size_t)-1. */
static size_t find_body_tag(const char *s, size_t n, size_t from, const char *prefix) {
    size_t plen = strlen(prefix);
    size_t q = from;
    while (q < n) {
        size_t hit = find_bytes_ci(s, n, q, prefix, plen);
        if (hit == (size_t)-1) return (size_t)-1;
        if (hit + plen < n && is_tag_boundary(s[hit + plen])) return hit;
        q = hit + 1;
    }
    return (size_t)-1;
}

int yamd_cf_html_extract(const char *data, size_t len, char **out_frag,
                         size_t *out_frag_len) {
    char *buf;
    size_t n = 0, bom, hdr_limit;
    size_t start = 0, end = 0;
    const char *src = NULL;
    size_t slen = 0;
    int got = 0;

    if (out_frag) *out_frag = NULL;
    if (out_frag_len) *out_frag_len = 0;
    if (!out_frag || !out_frag_len || (!data && len > 0)) return 0;
    if (len == (size_t)-1) return 0;

    /* Work on a NUL-terminated copy, then cap effective length at the first NUL
     * so trailing NULs or allocator slack in GlobalSize are never scanned. */
    buf = (char *)malloc(len + 1);
    if (!buf) return 0;
    if (len > 0) memcpy(buf, data, len);
    buf[len] = '\0';
    while (n < len && buf[n] != '\0') n++;
    bom = utf8_bom_len(buf, n);

    /* 1. CF_HTML numeric offsets, searched only before the body/markers so body
     * text resembling "StartFragment:" is never mistaken for the header. */
    hdr_limit = n;
    {
        size_t h_mark = find_bytes(buf, n, bom, CF_MARK_OPEN, strlen(CF_MARK_OPEN));
        size_t h_html = find_bytes_ci(buf, n, bom, "<html", 5);
        if (h_mark != (size_t)-1 && h_mark < hdr_limit) hdr_limit = h_mark;
        if (h_html != (size_t)-1 && h_html < hdr_limit) hdr_limit = h_html;
    }
    if (parse_cf_size(buf, bom, hdr_limit, n, "StartFragment:", strlen("StartFragment:"), &start) &&
        parse_cf_size(buf, bom, hdr_limit, n, "EndFragment:", strlen("EndFragment:"), &end) &&
        start <= end && end <= n) {
        src = buf + start;
        slen = end - start;
        got = 1;
    }

    /* 2. Explicit fragment comment markers. */
    if (!got) {
        size_t m1 = find_bytes(buf, n, bom, CF_MARK_OPEN, strlen(CF_MARK_OPEN));
        if (m1 != (size_t)-1) {
            size_t content_start = m1 + strlen(CF_MARK_OPEN);
            size_t m2 = find_bytes(buf, n, content_start, CF_MARK_CLOSE, strlen(CF_MARK_CLOSE));
            if (m2 != (size_t)-1 && content_start <= m2) {
                src = buf + content_start;
                slen = m2 - content_start;
                got = 1;
            }
        }
    }

    /* 3. <body ...> ... </body> inner range. */
    if (!got) {
        size_t bpos = find_body_tag(buf, n, bom, "<body");
        if (bpos != (size_t)-1) {
            size_t bgt = find_tag_end(buf, n, bpos + 5);
            if (bgt != (size_t)-1) {
                size_t epos = find_body_tag(buf, n, bgt + 1, "</body");
                if (epos != (size_t)-1 && bgt + 1 <= epos) {
                    src = buf + bgt + 1;
                    slen = epos - (bgt + 1);
                    got = 1;
                }
            }
        }
    }

    /* 4. Whole input as an HTML fragment (minus any leading UTF-8 BOM). */
    if (!got) {
        src = buf + bom;
        slen = n - bom;
    }

    {
        size_t slice_bom = utf8_bom_len(src, slen);
        if (slice_bom > 0) {
            src += slice_bom;
            slen -= slice_bom;
        }
    }
    memmove(buf, src, slen);
    buf[slen] = '\0';
    *out_frag = buf;
    *out_frag_len = slen;
    return 1;
}

static int is_delim_cell(const char *s, size_t len) {
    size_t i = 0, end = len, dashes = 0;
    while (i < end && (s[i] == ' ' || s[i] == '\t')) i++;
    while (end > i && (s[end - 1] == ' ' || s[end - 1] == '\t')) end--;
    if (i >= end) return 0;
    if (s[i] == ':') i++;
    while (i < end && s[i] == '-') {
        dashes++;
        i++;
    }
    if (dashes == 0) return 0;
    if (i < end && s[i] == ':') i++;
    return i == end;
}

static int is_delim_row(const char *line, size_t len) {
    size_t i = 0, end = len, cell_start;
    int has_pipe = 0, cells = 0;
    while (i < end && (line[i] == ' ' || line[i] == '\t')) i++;
    while (end > i && (line[end - 1] == ' ' || line[end - 1] == '\t')) end--;
    if (i >= end) return 0;
    {
        size_t k;
        for (k = i; k < end; k++) {
            if (line[k] == '|') has_pipe = 1;
        }
    }
    if (!has_pipe) return 0;
    if (line[i] == '|') i++;
    if (end > i && line[end - 1] == '|') end--;
    cell_start = i;
    while (cell_start <= end) {
        size_t bar = cell_start;
        while (bar < end && line[bar] != '|') bar++;
        if (!is_delim_cell(line + cell_start, bar - cell_start)) return 0;
        cells++;
        if (bar == end) break;
        cell_start = bar + 1;
    }
    return cells > 0;
}

int yamd_cf_html_is_html_table_md(const char *md, size_t len) {
    size_t n = 0, pos = 0;
    size_t prev_start = 0, prev_end = 0;
    int has_prev = 0;
    if (!md) return 0;
    while (n < len && md[n] != '\0') n++;
    while (pos <= n) {
        size_t line_end = pos, content_end, k;
        int prev_has_pipe = 0, prev_nonblank = 0;
        while (line_end < n && md[line_end] != '\n') line_end++;
        content_end = line_end;
        while (content_end > pos && md[content_end - 1] == '\r') content_end--;
        if (has_prev) {
            for (k = prev_start; k < prev_end; k++) {
                if (md[k] == '|') prev_has_pipe = 1;
                if (md[k] != ' ' && md[k] != '\t') prev_nonblank = 1;
            }
            if (prev_has_pipe && prev_nonblank && is_delim_row(md + pos, content_end - pos)) {
                return 1;
            }
        }
        prev_start = pos;
        prev_end = content_end;
        has_prev = 1;
        if (line_end >= n) break;
        pos = line_end + 1;
    }
    return 0;
}
