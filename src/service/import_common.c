#include "service/import_common.h"
#include "service/i18n.h"

#include "service/export_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void yamd_import_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

size_t yamd_import_line(const char *s, size_t len, size_t pos, size_t *line_start,
                        size_t *line_len) {
    size_t start = pos, end;
    if (pos > len) pos = len;
    end = pos;
    while (end < len && s[end] != '\n' && s[end] != '\r') end++;
    if (line_start) *line_start = start;
    if (line_len) *line_len = end - start;
    if (end < len && s[end] == '\r' && end + 1 < len && s[end + 1] == '\n') return end + 2;
    if (end < len) return end + 1;
    return len;
}

static void import_utf8(yamd_md_buf *out, unsigned long cp) {
    char b[4];
    size_t n = 0;
    if (cp == 0 || cp > 0x10FFFFul) return;
    if (cp < 0x80ul) {
        b[n++] = (char)cp;
    } else if (cp < 0x800ul) {
        b[n++] = (char)(0xC0ul | (cp >> 6));
        b[n++] = (char)(0x80ul | (cp & 0x3Ful));
    } else if (cp < 0x10000ul) {
        b[n++] = (char)(0xE0ul | (cp >> 12));
        b[n++] = (char)(0x80ul | ((cp >> 6) & 0x3Ful));
        b[n++] = (char)(0x80ul | (cp & 0x3Ful));
    } else {
        b[n++] = (char)(0xF0ul | (cp >> 18));
        b[n++] = (char)(0x80ul | ((cp >> 12) & 0x3Ful));
        b[n++] = (char)(0x80ul | ((cp >> 6) & 0x3Ful));
        b[n++] = (char)(0x80ul | (cp & 0x3Ful));
    }
    (void)yamd_md_buf_append(out, b, n);
}

/* Decodes one entity starting at `s[*pos] == '&'`; returns 1 and advances
 * past the semicolon when decoded, otherwise leaves *pos and returns 0. */
static int import_entity(const char *s, size_t len, size_t *pos, yamd_md_buf *out) {
    size_t p = *pos + 1;
    while (p < len && p - (*pos + 1) < 16 && s[p] != ';') {
        if (s[p] == '&' || s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r') return 0;
        p++;
    }
    if (p >= len || s[p] != ';') return 0;
    {
        size_t nlen = p - (*pos + 1);
        const char *name = s + *pos + 1;
        unsigned long cp = 0;
        int numeric = 0;
        if (nlen >= 2 && name[0] == '#') {
            size_t k = 1;
            if (name[1] == 'x' || name[1] == 'X') {
                k = 2;
                for (; k < nlen; k++) {
                    char c = name[k];
                    if (c >= '0' && c <= '9') cp = cp * 16ul + (unsigned long)(c - '0');
                    else if (c >= 'a' && c <= 'f') cp = cp * 16ul + (unsigned long)(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') cp = cp * 16ul + (unsigned long)(c - 'A' + 10);
                    else return 0;
                }
                if (k > 2) numeric = 1;
            } else {
                for (; k < nlen; k++) {
                    if (name[k] < '0' || name[k] > '9') return 0;
                    cp = cp * 10ul + (unsigned long)(name[k] - '0');
                    if (cp > 0x10FFFFul) return 0;
                }
                if (k > 1) numeric = 1;
            }
        }
        if (numeric) {
            import_utf8(out, cp);
            *pos = p + 1;
            return 1;
        }
        {
            static const struct {
                const char *name;
                size_t len;
                const char *bytes;
            } k_named[] = {
                { "amp", 3, "&" },       { "lt", 2, "<" },        { "gt", 2, ">" },
                { "quot", 4, "\"" },     { "apos", 4, "'" },      { "nbsp", 4, " " },
                { "copy", 4, "\xC2\xA9" }, { "reg", 3, "\xC2\xAE" }, { "trade", 5, "\xE2\x84\xA2" },
                { "hellip", 6, "\xE2\x80\xA6" }, { "mdash", 5, "\xE2\x80\x94" },
                { "ndash", 5, "\xE2\x80\x93" }, { "laquo", 5, "\xC2\xAB" },
                { "raquo", 5, "\xC2\xBB" },  { "ldquo", 5, "\xE2\x80\x9C" },
                { "rdquo", 5, "\xE2\x80\x9D" }, { "lsquo", 5, "\xE2\x80\x98" },
                { "rsquo", 5, "\xE2\x80\x99" }, { "times", 5, "\xC3\x97" },
                { "divide", 6, "\xC3\xB7" }
            };
            size_t i;
            for (i = 0; i < sizeof k_named / sizeof k_named[0]; i++) {
                if (k_named[i].len == nlen && memcmp(name, k_named[i].name, nlen) == 0) {
                    (void)yamd_md_buf_puts(out, k_named[i].bytes);
                    *pos = p + 1;
                    return 1;
                }
            }
        }
    }
    return 0;
}

void yamd_import_plain(yamd_md_buf *out, const char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        if (s[i] == '&') {
            size_t p = i;
            yamd_md_buf tmp;
            yamd_md_buf_init(&tmp);
            if (import_entity(s, len, &p, &tmp)) {
                (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);
                yamd_md_buf_free(&tmp);
                i = p;
                continue;
            }
            yamd_md_buf_free(&tmp);
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

void yamd_import_text(yamd_md_buf *out, const char *s, size_t len) {
    yamd_md_buf plain;
    size_t i;
    yamd_md_buf_init(&plain);
    yamd_import_plain(&plain, s, len);
    for (i = 0; i < plain.len; i++) {
        char c = plain.data[i];
        if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' || c == '<' ||
            c == '>' || c == '$' || c == '~' || c == '^' || c == '|') {
            (void)yamd_md_buf_append(out, "\\", 1);
        }
        (void)yamd_md_buf_append(out, &c, 1);
    }
    yamd_md_buf_free(&plain);
}

void yamd_import_code_span(yamd_md_buf *out, const char *s, size_t len) {
    yamd_md_buf plain;
    size_t i, max_run = 0, run = 0;
    int pad;
    yamd_md_buf_init(&plain);
    yamd_import_plain(&plain, s, len);
    for (i = 0; i < plain.len; i++) {
        if (plain.data[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    for (i = 0; i < max_run + 1; i++) (void)yamd_md_buf_append(out, "`", 1);
    pad = plain.len > 0 &&
          (plain.data[0] == '`' || plain.data[plain.len - 1] == '`' ||
           plain.data[0] == ' ' || plain.data[plain.len - 1] == ' ');
    if (pad) (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, plain.data ? plain.data : "", plain.len);
    if (pad) (void)yamd_md_buf_append(out, " ", 1);
    for (i = 0; i < max_run + 1; i++) (void)yamd_md_buf_append(out, "`", 1);
    yamd_md_buf_free(&plain);
}

static void import_url(yamd_md_buf *out, const char *url, size_t len) {
    yamd_md_buf plain;
    size_t i;
    int wrap = 0;
    yamd_md_buf_init(&plain);
    yamd_import_plain(&plain, url, len);
    for (i = 0; i < plain.len; i++) {
        char c = plain.data[i];
        if (c == ' ' || c == '\t' || c == '(' || c == ')') wrap = 1;
    }
    if (wrap) (void)yamd_md_buf_append(out, "<", 1);
    (void)yamd_md_buf_append(out, plain.data ? plain.data : "", plain.len);
    if (wrap) (void)yamd_md_buf_append(out, ">", 1);
    yamd_md_buf_free(&plain);
}

static int import_url_safe(const char *url, size_t len) {
    char buf[1024];
    if (len >= sizeof buf) return 0;
    memcpy(buf, url, len);
    buf[len] = '\0';
    return yamd_export_url_safe(buf);
}

void yamd_import_link(yamd_md_buf *out, const char *label, size_t label_len, const char *url,
                      size_t url_len) {
    char url_buf[1024];
    if (url_len >= sizeof url_buf) url_len = sizeof url_buf - 1;
    memcpy(url_buf, url, url_len);
    url_buf[url_len] = '\0';
    if (!import_url_safe(url, url_len)) {
        yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
        return;
    }
    (void)yamd_md_buf_append(out, "[", 1);
    yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
    (void)yamd_md_buf_append(out, "](", 2);
    import_url(out, url, url_len);
    (void)yamd_md_buf_append(out, ")", 1);
}

void yamd_import_image(yamd_md_buf *out, const char *alt, size_t alt_len, const char *url,
                       size_t url_len) {
    if (!import_url_safe(url, url_len)) {
        yamd_import_text(out, alt ? alt : "", alt_len);
        return;
    }
    (void)yamd_md_buf_append(out, "![", 2);
    yamd_import_text(out, alt ? alt : "", alt_len);
    (void)yamd_md_buf_append(out, "](", 2);
    import_url(out, url, url_len);
    (void)yamd_md_buf_append(out, ")", 1);
}

void yamd_import_trim_right(yamd_md_buf *out) {
    while (out->len > 0 &&
           (out->data[out->len - 1] == ' ' || out->data[out->len - 1] == '\t'))
        out->len--;
    if (out->data) out->data[out->len] = '\0';
}

void yamd_import_finish_block(yamd_md_buf *out) {
    while (out->len > 0 && (out->data[out->len - 1] == ' ' || out->data[out->len - 1] == '\t' ||
                            out->data[out->len - 1] == '\n' || out->data[out->len - 1] == '\r'))
        out->len--;
    if (out->data) out->data[out->len] = '\0';
    if (out->len > 0) (void)yamd_md_buf_append(out, "\n\n", 2);
}

void yamd_import_code_block(yamd_md_buf *out, const char *lang, size_t lang_len, const char *body,
                            size_t body_len) {
    size_t i, ticks = 3, run = 0;
    for (i = 0; i < body_len; i++) {
        if (body[i] == '`') {
            run++;
            if (run >= ticks) ticks = run + 1;
        } else {
            run = 0;
        }
    }
    yamd_import_finish_block(out);
    for (i = 0; i < ticks; i++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang_len) {
        yamd_md_buf clean;
        yamd_md_buf_init(&clean);
        yamd_import_plain(&clean, lang, lang_len);
        for (i = 0; i < clean.len; i++) {
            char c = clean.data[i];
            if (c == '\r' || c == '\n' || c == '`') c = ' ';
            (void)yamd_md_buf_append(out, &c, 1);
        }
        yamd_md_buf_free(&clean);
    }
    (void)yamd_md_buf_append(out, "\n", 1);
    if (body_len) {
        (void)yamd_md_buf_append(out, body, body_len);
        if (body[body_len - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);
    }
    for (i = 0; i < ticks; i++) (void)yamd_md_buf_append(out, "`", 1);
    (void)yamd_md_buf_append(out, "\n\n", 2);
}
