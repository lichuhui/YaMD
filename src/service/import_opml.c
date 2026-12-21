#include "service/import_opml.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/export_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void opml_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static int opml_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int opml_ci_starts(const char *s, size_t len, size_t pos, const char *pat) {
    size_t i, n = strlen(pat);
    if (pos + n > len) return 0;
    for (i = 0; i < n; i++) {
        unsigned char a = (unsigned char)s[pos + i], b = (unsigned char)pat[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}

static void opml_put_utf8(yamd_md_buf *b, unsigned cp) {
    char bytes[4];
    if (cp == 0 || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) return;
    if (cp < 0x80u) {
        bytes[0] = (char)cp;
        (void)yamd_md_buf_append(b, bytes, 1);
    } else if (cp < 0x800u) {
        bytes[0] = (char)(0xc0u | (cp >> 6));
        bytes[1] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 2);
    } else if (cp < 0x10000u) {
        bytes[0] = (char)(0xe0u | (cp >> 12));
        bytes[1] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[2] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 3);
    } else {
        bytes[0] = (char)(0xf0u | (cp >> 18));
        bytes[1] = (char)(0x80u | ((cp >> 12) & 0x3fu));
        bytes[2] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[3] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 4);
    }
}

static int opml_entity(const char *name, size_t len, unsigned *cp) {
    static const struct {
        const char *name;
        unsigned cp;
    } k[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
             {"nbsp", ' '}, {"#x0a", '\n'}, {"#10", '\n'}};
    size_t i;
    for (i = 0; i < sizeof k / sizeof k[0]; i++)
        if (strlen(k[i].name) == len && strncmp(k[i].name, name, len) == 0) {
            *cp = k[i].cp;
            return 1;
        }
    return 0;
}

static void opml_decode(yamd_md_buf *out, const char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        if (s[i] == '&') {
            size_t j = i + 1;
            while (j < len && j - i < 16 && s[j] != ';' && !opml_is_space((unsigned char)s[j])) j++;
            if (j < len && s[j] == ';') {
                unsigned cp = 0;
                if (j > i + 1 && s[i + 1] == '#') {
                    int hex = j > i + 2 && (s[i + 2] == 'x' || s[i + 2] == 'X');
                    size_t k = i + 2 + (hex ? 1 : 0);
                    unsigned v = 0;
                    int good = 1, digits = 0;
                    while (k < j) {
                        unsigned char c = (unsigned char)s[k++];
                        int d;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                        else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                        else {
                            good = 0;
                            break;
                        }
                        v = v * (hex ? 16u : 10u) + (unsigned)d;
                        digits++;
                    }
                    if (good && digits) {
                        opml_put_utf8(out, v);
                        i = j + 1;
                        continue;
                    }
                } else if (opml_entity(s + i + 1, j - i - 1, &cp)) {
                    opml_put_utf8(out, cp);
                    i = j + 1;
                    continue;
                }
            }
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

static void opml_escape_md(yamd_md_buf *out, const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        char c = s[i];
        if (c == '<') {
            (void)yamd_md_buf_puts(out, "&lt;");
        } else if (c == '>') {
            (void)yamd_md_buf_puts(out, "&gt;");
        } else if (c == '&') {
            (void)yamd_md_buf_puts(out, "&amp;");
        } else if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' ||
                   c == '|') {
            (void)yamd_md_buf_append(out, "\\", 1);
            (void)yamd_md_buf_append(out, &c, 1);
        } else {
            (void)yamd_md_buf_append(out, &c, 1);
        }
    }
}

static void opml_indent(yamd_md_buf *out, int n) {
    int i;
    for (i = 0; i < n; i++) (void)yamd_md_buf_append(out, " ", 1);
}

static void opml_attr_print(yamd_md_buf *out, const char *text, size_t text_len,
                            const char *note, size_t note_len, const char *hurl, size_t hurl_len,
                            const char *xurl, size_t xurl_len, int depth) {
    const char *url = NULL;
    size_t url_len = 0;
    opml_indent(out, depth * 2);
    (void)yamd_md_buf_append(out, "- ", 2);
    if (hurl_len && hurl && yamd_export_url_safe(hurl)) {
        url = hurl;
        url_len = hurl_len;
    } else if (xurl_len && xurl && yamd_export_url_safe(xurl)) {
        url = xurl;
        url_len = xurl_len;
    }
    if (url) {
        (void)yamd_md_buf_append(out, "[", 1);
        opml_escape_md(out, text ? text : "", text_len);
        (void)yamd_md_buf_append(out, "](", 2);
        (void)yamd_md_buf_append(out, url, url_len);
        (void)yamd_md_buf_append(out, ")", 1);
        if (hurl_len && xurl_len && hurl && xurl && yamd_export_url_safe(hurl) &&
            yamd_export_url_safe(xurl)) {
            (void)yamd_md_buf_puts(out, " ([feed](");
            (void)yamd_md_buf_append(out, xurl, xurl_len);
            (void)yamd_md_buf_append(out, "))", 2);
        }
    } else {
        opml_escape_md(out, text ? text : "", text_len);
        if (text_len == 0) (void)yamd_md_buf_puts(out, "(untitled)");
    }
    (void)yamd_md_buf_append(out, "\n", 1);
    if (note && note_len) {
        size_t pos = 0;
        while (pos <= note_len) {
            size_t end = pos;
            while (end < note_len && note[end] != '\n') end++;
            if (end > pos) {
                opml_indent(out, depth * 2 + 2);
                opml_escape_md(out, note + pos, end - pos);
                (void)yamd_md_buf_append(out, "\n", 1);
            }
            if (end >= note_len) break;
            pos = end + 1;
            if (pos == note_len) {
                opml_indent(out, depth * 2 + 2);
                (void)yamd_md_buf_append(out, "\n", 1);
            }
        }
    }
}

typedef struct opml_attrs {
    yamd_md_buf text, note, hurl, xurl;
    int self_close;
} opml_attrs;

static void opml_parse_tag(const char *s, size_t *pos, size_t len, opml_attrs *a) {
    size_t p = *pos;
    yamd_md_buf_init(&a->text);
    yamd_md_buf_init(&a->note);
    yamd_md_buf_init(&a->hurl);
    yamd_md_buf_init(&a->xurl);
    a->self_close = 0;
    while (p < len) {
        char aname[32];
        size_t alen = 0, astart;
        while (p < len && opml_is_space((unsigned char)s[p])) p++;
        if (p >= len) break;
        if (s[p] == '>') {
            p++;
            break;
        }
        if (s[p] == '/') {
            a->self_close = 1;
            p++;
            if (p < len && s[p] == '>') {
                p++;
                break;
            }
            continue;
        }
        astart = p;
        while (p < len && !opml_is_space((unsigned char)s[p]) && s[p] != '=' && s[p] != '>' &&
               s[p] != '/')
            p++;
        alen = p - astart;
        if (alen >= sizeof aname) alen = sizeof aname - 1;
        {
            size_t i;
            for (i = 0; i < alen; i++) {
                unsigned char c = (unsigned char)s[astart + i];
                if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
                aname[i] = (char)c;
            }
            aname[alen] = '\0';
        }
        while (p < len && opml_is_space((unsigned char)s[p])) p++;
        if (p < len && s[p] == '=') {
            size_t vs, ve;
            p++;
            while (p < len && opml_is_space((unsigned char)s[p])) p++;
            if (p < len && (s[p] == '"' || s[p] == '\'')) {
                char q = s[p++];
                vs = p;
                while (p < len && s[p] != q) p++;
                ve = p;
                if (p < len) p++;
            } else {
                vs = p;
                while (p < len && !opml_is_space((unsigned char)s[p]) && s[p] != '>') p++;
                ve = p;
            }
            if (strcmp(aname, "text") == 0) opml_decode(&a->text, s + vs, ve - vs);
            else if (strcmp(aname, "_note") == 0) opml_decode(&a->note, s + vs, ve - vs);
            else if (strcmp(aname, "htmlurl") == 0) opml_decode(&a->hurl, s + vs, ve - vs);
            else if (strcmp(aname, "xmlurl") == 0) opml_decode(&a->xurl, s + vs, ve - vs);
        } else if (alen == 0) {
            p++;
        }
    }
    *pos = p;
}

static void opml_trim(yamd_md_buf *b) {
    size_t start = 0;
    while (b->len > 0 && (opml_is_space((unsigned char)b->data[b->len - 1]) || b->data[b->len - 1] == '\n'))
        b->len--;
    while (start < b->len && opml_is_space((unsigned char)b->data[start])) start++;
    if (start > 0 && start < b->len) memmove(b->data, b->data + start, b->len - start);
    b->len -= start;
    if (b->data) b->data[b->len] = '\0';
}

int yamd_import_opml_to_markdown(const char *opml, size_t len, char **out, size_t *out_len,
                                 char *err, size_t err_cap) {
    yamd_md_buf body;
    size_t pos = 0, title_lo, title_hi;
    int depth = 0, outline_count = 0, found_opml = 0;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!opml && len > 0)) {
        opml_error(err, err_cap, "invalid input");
        return 0;
    }
    yamd_md_buf_init(&body);
    for (pos = 0; pos + 5 <= len; pos++) {
        if (opml_ci_starts(opml, len, pos, "<opml")) {
            found_opml = 1;
            break;
        }
    }
    if (!found_opml) {
        opml_error(err, err_cap, "invalid opml");
        return 0;
    }
    pos = 0;
    title_lo = title_hi = (size_t)-1;
    while (pos < len) {
        size_t lt = pos;
        while (lt < len && opml[lt] != '<') lt++;
        if (lt >= len) break;
        if (opml_ci_starts(opml, len, lt, "<!--")) {
            size_t e = lt + 4;
            while (e + 2 < len && !(opml[e] == '-' && opml[e + 1] == '-' && opml[e + 2] == '>'))
                e++;
            pos = e + 2 < len ? e + 3 : len;
            continue;
        }
        if (opml_ci_starts(opml, len, lt, "<title>")) {
            size_t s = lt + 7, e = s;
            while (e + 8 <= len && !opml_ci_starts(opml, len, e, "</title>")) e++;
            if (e + 8 <= len) {
                title_lo = s;
                title_hi = e;
                pos = e + 8;
            } else {
                pos = len;
            }
            continue;
        }
        if (opml_ci_starts(opml, len, lt, "<outline")) {
            size_t p = lt + 8;
            opml_attrs a;
            if (p < len && (opml[p] == '>' || opml[p] == '/' || opml_is_space((unsigned char)opml[p]))) {
                opml_parse_tag(opml, &p, len, &a);
                opml_trim(&a.text);
                opml_trim(&a.note);
                opml_attr_print(&body, a.text.data ? a.text.data : "", a.text.len,
                                a.note.data ? a.note.data : "", a.note.len,
                                a.hurl.data ? a.hurl.data : "", a.hurl.len,
                                a.xurl.data ? a.xurl.data : "", a.xurl.len, depth);
                outline_count++;
                if (!a.self_close) depth++;
                yamd_md_buf_free(&a.text);
                yamd_md_buf_free(&a.note);
                yamd_md_buf_free(&a.hurl);
                yamd_md_buf_free(&a.xurl);
                pos = p;
                continue;
            }
        }
        if (opml_ci_starts(opml, len, lt, "</outline>")) {
            if (depth > 0) depth--;
            pos = lt + 10;
            continue;
        }
        pos = lt + 1;
    }
    if (outline_count == 0 && title_lo == (size_t)-1) {
        yamd_md_buf_free(&body);
        opml_error(err, err_cap, "invalid opml");
        return 0;
    }
    if (title_lo != (size_t)-1) {
        yamd_md_buf title, result;
        yamd_md_buf_init(&title);
        yamd_md_buf_init(&result);
        opml_decode(&title, opml + title_lo, title_hi - title_lo);
        opml_trim(&title);
        if (title.len > 0) {
            (void)yamd_md_buf_puts(&result, "# ");
            opml_escape_md(&result, title.data, title.len);
            (void)yamd_md_buf_puts(&result, "\n\n");
        }
        (void)yamd_md_buf_append(&result, body.data ? body.data : "", body.len);
        yamd_md_buf_free(&body);
        body = result;
        yamd_md_buf_free(&title);
    }
    while (body.len > 0 && (body.data[body.len - 1] == '\n' || body.data[body.len - 1] == ' '))
        body.len--;
    if (body.data) body.data[body.len] = '\0';
    (void)yamd_md_buf_append(&body, "\n", 1);
    *out = body.data;
    *out_len = body.len;
    return 1;
}
