#include "service/import_epub.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/zip.h"
#include "service/import_html.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct epub_item {
    char *id;
    char *href;
    char *media_type;
    int in_spine;
} epub_item;

typedef struct epub_ctx {
    epub_item *items;
    int count, cap;
} epub_ctx;

static void epub_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static char *epub_strndup(const char *s, size_t len) {
    char *p = (char *)malloc(len + 1);
    if (!p) return NULL;
    if (len) memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static int epub_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static unsigned char epub_lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}

static int epub_ci_starts(const char *s, size_t len, size_t pos, const char *pat) {
    size_t i, n = strlen(pat);
    if (pos + n > len) return 0;
    for (i = 0; i < n; i++)
        if (epub_lower((unsigned char)s[pos + i]) != epub_lower((unsigned char)pat[i]))
            return 0;
    return 1;
}

static void epub_decode_entities(const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        if (s[i] == '&') {
            size_t j = i + 1;
            while (j < len && j - i < 16 && s[j] != ';' && !epub_is_space((unsigned char)s[j])) j++;
            if (j < len && s[j] == ';') {
                const char *name = s + i + 1;
                size_t n = j - i - 1;
                unsigned cp = 0;
                int ok = 1;
                if (n == 3 && memcmp(name, "amp", 3) == 0) cp = '&';
                else if (n == 2 && memcmp(name, "lt", 2) == 0) cp = '<';
                else if (n == 2 && memcmp(name, "gt", 2) == 0) cp = '>';
                else if (n == 4 && memcmp(name, "quot", 4) == 0) cp = '"';
                else if (n == 4 && memcmp(name, "apos", 4) == 0) cp = '\'';
                else if (n >= 2 && name[0] == '#') {
                    size_t k = 1;
                    int base = 10;
                    if (name[1] == 'x' || name[1] == 'X') {
                        base = 16;
                        k = 2;
                    }
                    if (k >= n) ok = 0;
                    for (; k < n && ok; k++) {
                        unsigned char c = (unsigned char)name[k];
                        int d;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                        else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                        else d = -1;
                        if (d < 0) ok = 0;
                        else cp = cp * (unsigned)base + (unsigned)d;
                    }
                } else {
                    ok = 0;
                }
                if (ok && cp >= 0x20u && cp < 0x80u) {
                    char ch = (char)cp;
                    (void)yamd_md_buf_append(out, &ch, 1);
                    i = j + 1;
                    continue;
                }
            }
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

/* Reads attribute `name` from an XML start tag `tag[0..len)` (including angle
 * brackets). Returns 1 and NUL-terminated decoded value when found. */
static int epub_tag_attr(const char *tag, size_t len, const char *name, char *out, size_t cap) {
    size_t i = 1, nlen = strlen(name);
    while (i < len) {
        size_t ast, alen;
        while (i < len && (epub_is_space((unsigned char)tag[i]) || tag[i] == '<' || tag[i] == '/'))
            i++;
        ast = i;
        while (i < len && !epub_is_space((unsigned char)tag[i]) && tag[i] != '=' && tag[i] != '>' &&
               tag[i] != '/')
            i++;
        alen = i - ast;
        if (alen == 0) break;
        while (i < len && epub_is_space((unsigned char)tag[i])) i++;
        if (i >= len || tag[i] != '=') continue;
        i++;
        while (i < len && epub_is_space((unsigned char)tag[i])) i++;
        if (i >= len) break;
        {
            size_t vs, ve;
            if (tag[i] == '"' || tag[i] == '\'') {
                char q = tag[i++];
                vs = i;
                while (i < len && tag[i] != q) i++;
                ve = i;
                if (i < len) i++;
            } else {
                vs = i;
                while (i < len && !epub_is_space((unsigned char)tag[i]) && tag[i] != '>') i++;
                ve = i;
            }
            if (alen == nlen) {
                size_t k;
                int eq = 1;
                for (k = 0; k < nlen; k++)
                    if (epub_lower((unsigned char)tag[ast + k]) != epub_lower((unsigned char)name[k])) {
                        eq = 0;
                        break;
                    }
                if (eq) {
                    yamd_md_buf dec;
                    size_t take;
                    yamd_md_buf_init(&dec);
                    epub_decode_entities(tag + vs, ve - vs, &dec);
                    take = dec.len < cap - 1 ? dec.len : cap - 1;
                    if (take) memcpy(out, dec.data ? dec.data : "", take);
                    out[take] = '\0';
                    yamd_md_buf_free(&dec);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void epub_item_add(epub_ctx *ctx, const char *id, const char *href, const char *mt) {
    if (ctx->count == ctx->cap) {
        int next = ctx->cap ? ctx->cap * 2 : 16;
        epub_item *grown = (epub_item *)realloc(ctx->items, (size_t)next * sizeof *grown);
        if (!grown) return;
        ctx->items = grown;
        ctx->cap = next;
    }
    ctx->items[ctx->count].id = epub_strndup(id, strlen(id));
    ctx->items[ctx->count].href = epub_strndup(href, strlen(href));
    ctx->items[ctx->count].media_type = epub_strndup(mt ? mt : "", strlen(mt ? mt : ""));
    ctx->items[ctx->count].in_spine = 0;
    ctx->count++;
}

static void epub_parse_manifest_opf(epub_ctx *ctx, const char *xml, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        size_t lt = pos;
        while (lt < len && xml[lt] != '<') lt++;
        if (lt >= len) break;
        if (epub_ci_starts(xml, len, lt, "<item") &&
            (lt + 5 >= len || epub_is_space((unsigned char)xml[lt + 5]) ||
             xml[lt + 5] == '/' || xml[lt + 5] == '>')) {
            size_t end = lt + 5;
            while (end < len && xml[end] != '>') end++;
            if (end < len) end++;
            {
                char id[128], href[512], mt[128];
                if (epub_tag_attr(xml + lt, end - lt, "id", id, sizeof id) &&
                    epub_tag_attr(xml + lt, end - lt, "href", href, sizeof href)) {
                    if (!epub_tag_attr(xml + lt, end - lt, "media-type", mt, sizeof mt)) mt[0] = '\0';
                    epub_item_add(ctx, id, href, mt);
                }
            }
            pos = end;
            continue;
        }
        if (epub_ci_starts(xml, len, lt, "<itemref") &&
            (lt + 8 >= len || epub_is_space((unsigned char)xml[lt + 8]) ||
             xml[lt + 8] == '/' || xml[lt + 8] == '>')) {
            size_t end = lt + 8;
            while (end < len && xml[end] != '>') end++;
            if (end < len) end++;
            {
                char idref[128];
                if (epub_tag_attr(xml + lt, end - lt, "idref", idref, sizeof idref)) {
                    int i;
                    for (i = 0; i < ctx->count; i++)
                        if (ctx->items[i].id && strcmp(ctx->items[i].id, idref) == 0)
                            ctx->items[i].in_spine = 1;
                }
            }
            pos = end;
            continue;
        }
        pos = lt + 1;
    }
}

static int epub_find_in_opf(const char *xml, size_t len, const char *elem, char *out, size_t cap) {
    size_t pos = 0, n = strlen(elem);
    while (pos < len) {
        size_t lt = pos;
        while (lt < len && xml[lt] != '<') lt++;
        if (lt >= len) break;
        if (lt + 1 + n <= len && epub_ci_starts(xml, len, lt + 1, elem) &&
            (lt + 1 + n >= len || epub_is_space((unsigned char)xml[lt + 1 + n]) ||
             xml[lt + 1 + n] == '/' || xml[lt + 1 + n] == '>')) {
            size_t end = lt + 1 + n;
            while (end < len && xml[end] != '>') end++;
            if (end < len) end++;
            if (epub_tag_attr(xml + lt, end - lt, "full-path", out, cap)) return 1;
        }
        pos = lt + 1;
    }
    return 0;
}

static void epub_percent_decode(const char *s, char *out, size_t cap) {
    size_t i = 0, o = 0;
    while (s[i] && o + 1 < cap) {
        if (s[i] == '%' && s[i + 1] && s[i + 2]) {
            int h1 = -1, h2 = -1;
            unsigned char a = (unsigned char)s[i + 1], b = (unsigned char)s[i + 2];
            if (a >= '0' && a <= '9') h1 = a - '0';
            else if (a >= 'a' && a <= 'f') h1 = a - 'a' + 10;
            else if (a >= 'A' && a <= 'F') h1 = a - 'A' + 10;
            if (b >= '0' && b <= '9') h2 = b - '0';
            else if (b >= 'a' && b <= 'f') h2 = b - 'a' + 10;
            else if (b >= 'A' && b <= 'F') h2 = b - 'A' + 10;
            if (h1 >= 0 && h2 >= 0) {
                out[o++] = (char)((h1 << 4) | h2);
                i += 3;
                continue;
            }
        }
        out[o++] = s[i++];
    }
    out[o] = '\0';
}

static void epub_resolve_path(const char *opf_path, const char *href, char *out, size_t cap) {
    char raw[1024], combined[1024];
    const char *slash = strrchr(opf_path, '/');
    size_t base_len = slash ? (size_t)(slash - opf_path + 1) : 0;
    if (href[0] == '/') {
        epub_percent_decode(href + 1, raw, sizeof raw);
    } else {
        epub_percent_decode(href, raw, sizeof raw);
        if (base_len + strlen(raw) + 1 >= sizeof combined) return;
        memcpy(combined, opf_path, base_len);
        memcpy(combined + base_len, raw, strlen(raw) + 1);
        snprintf(raw, sizeof raw, "%s", combined);
    }
    {
        /* normalize . and .. segments */
        char *segs[128];
        int nseg = 0, i;
        char *p = raw;
        size_t o = 0;
        while (*p) {
            char *q = p;
            int sep;
            while (*q && *q != '/') q++;
            sep = *q != '\0';
            {
                size_t sl = (size_t)(q - p);
                if (sl == 0 || (sl == 1 && p[0] == '.')) {
                } else if (sl == 2 && p[0] == '.' && p[1] == '.') {
                    if (nseg > 0) nseg--;
                } else if (nseg < 128) {
                    segs[nseg++] = p;
                    if (sep) *q = '\0';
                }
            }
            p = sep ? q + 1 : q;
        }
        for (i = 0; i < nseg; i++) {
            size_t sl = strlen(segs[i]);
            if (o + sl + 2 >= cap) break;
            if (o) out[o++] = '/';
            memcpy(out + o, segs[i], sl);
            o += sl;
        }
        out[o] = '\0';
    }
}

static void epub_ctx_free(epub_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->count; i++) {
        free(ctx->items[i].id);
        free(ctx->items[i].href);
        free(ctx->items[i].media_type);
    }
    free(ctx->items);
}

int yamd_import_epub_to_markdown(const unsigned char *data, size_t len, char **out,
                                 size_t *out_len, char *err, size_t err_cap) {
    yamd_zip_reader *zip;
    unsigned char *container = NULL, *opf = NULL;
    size_t container_len = 0, opf_len = 0;
    char opf_path[512], title[256];
    epub_ctx ctx;
    yamd_md_buf md;
    int ok = 0, i, chapters = 0;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!data && len > 0)) {
        epub_error(err, err_cap, "invalid input");
        return 0;
    }
    zip = yamd_zip_reader_open(data, len);
    if (!zip) {
        epub_error(err, err_cap, "invalid epub");
        return 0;
    }
    if (!yamd_zip_reader_read(zip, "META-INF/container.xml", &container, &container_len)) {
        yamd_zip_reader_close(zip);
        epub_error(err, err_cap, "invalid epub");
        return 0;
    }
    if (!epub_find_in_opf((const char *)container, container_len, "rootfile", opf_path,
                          sizeof opf_path) ||
        !opf_path[0] ||
        !yamd_zip_reader_read(zip, opf_path, &opf, &opf_len)) {
        free(container);
        yamd_zip_reader_close(zip);
        epub_error(err, err_cap, "invalid epub");
        return 0;
    }
    free(container);
    container = NULL;
    memset(&ctx, 0, sizeof ctx);
    epub_parse_manifest_opf(&ctx, (const char *)opf, opf_len);
    title[0] = '\0';
    {
        /* Look for the first <dc:title> element if present. */
        size_t p = 0;
        while (p + 9 <= opf_len) {
            if (opf[p] == '<' && epub_ci_starts((const char *)opf, opf_len, p + 1, "dc:title")) {
                size_t st = p + 1 + 8;
                while (st < opf_len && opf[st] != '>') st++;
                if (st < opf_len) {
                    size_t e = st + 1;
                    while (e + 10 <= opf_len &&
                           !(opf[e] == '<' && opf[e + 1] == '/'))
                        e++;
                    if (e <= opf_len) {
                        yamd_md_buf tb;
                        yamd_md_buf_init(&tb);
                        epub_decode_entities((const char *)opf + st + 1, e - st - 1, &tb);
                        if (tb.data) {
                            size_t k;
                            size_t n = tb.len < sizeof title - 1 ? tb.len : sizeof title - 1;
                            memcpy(title, tb.data, n);
                            title[n] = '\0';
                            for (k = 0; title[k]; k++)
                                if (title[k] == '\n' || title[k] == '\r') title[k] = ' ';
                        }
                        yamd_md_buf_free(&tb);
                    }
                }
                break;
            }
            p++;
        }
    }
    free(opf);
    opf = NULL;
    yamd_md_buf_init(&md);
    {
        int any_spine = 0;
        for (i = 0; i < ctx.count; i++)
            if (ctx.items[i].in_spine) any_spine = 1;
        if (!any_spine) {
            for (i = 0; i < ctx.count; i++) {
                if (ctx.items[i].media_type &&
                    (strstr(ctx.items[i].media_type, "html") != NULL ||
                     strstr(ctx.items[i].media_type, "xml") != NULL))
                    ctx.items[i].in_spine = 1;
            }
        }
    }
    for (i = 0; i < ctx.count; i++) {
        if (!ctx.items[i].in_spine) continue;
        if (ctx.items[i].media_type && ctx.items[i].media_type[0] &&
            strstr(ctx.items[i].media_type, "html") == NULL &&
            strstr(ctx.items[i].media_type, "xml") == NULL)
            continue;
        {
            char path[1024] = {0};
            unsigned char *chapter = NULL;
            size_t clen = 0;
            char *ch_md = NULL;
            size_t ch_len = 0;
            epub_resolve_path(opf_path, ctx.items[i].href ? ctx.items[i].href : "", path,
                              sizeof path);
            if (!path[0] || !yamd_zip_reader_read(zip, path, &chapter, &clen)) continue;
            if (!yamd_import_html_to_markdown((const char *)chapter, clen, &ch_md, &ch_len, err,
                                              err_cap)) {
                free(chapter);
                yamd_md_buf_free(&md);
                epub_ctx_free(&ctx);
                yamd_zip_reader_close(zip);
                return 0;
            }
            free(chapter);
            if (ch_md && ch_len) {
                if (md.len > 0) {
                    while (md.len > 0 && md.data[md.len - 1] == '\n') md.len--;
                    if (md.data) md.data[md.len] = '\0';
                    (void)yamd_md_buf_puts(&md, "\n\n");
                }
                (void)yamd_md_buf_append(&md, ch_md, ch_len);
                chapters++;
            }
            free(ch_md);
        }
    }
    yamd_zip_reader_close(zip);
    if (chapters == 0) {
        if (title[0]) {
            (void)yamd_md_buf_puts(&md, "# ");
            (void)yamd_md_buf_puts(&md, title);
            (void)yamd_md_buf_puts(&md, "\n");
        }
    }
    while (md.len > 0 && (md.data[md.len - 1] == '\n' || md.data[md.len - 1] == ' ')) md.len--;
    if (md.data) md.data[md.len] = '\0';
    (void)yamd_md_buf_append(&md, "\n", 1);
    *out = md.data;
    *out_len = md.len;
    md.data = NULL;
    yamd_md_buf_free(&md);
    epub_ctx_free(&ctx);
    ok = 1;
    return ok;
}

