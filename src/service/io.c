#include "service/io.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/file.h"
#include "service/image_export.h"
#include "service/image_manage.h"
#include "service/pdf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct io_format_info {
    const char *name;
    const char *label;
    const char *extension;
    int available;
} io_format_info;

static const io_format_info k_io_formats[YAMD_EXPORT_FORMAT_COUNT] = {
    {"html", "HTML", "html", 1},
    {"pdf", "PDF", "pdf", 1},
    {"image", "Image", "png", 1},
    {"docx", "Word (DOCX)", "docx", 1},
    {"odt", "OpenDocument (ODT)", "odt", 1},
    {"rtf", "RTF", "rtf", 1},
    {"epub", "ePub", "epub", 1},
    {"latex", "LaTeX", "tex", 1},
    {"mediawiki", "MediaWiki", "mediawiki", 1},
};

static int io_format_valid(int format) {
    return format >= 0 && format < YAMD_EXPORT_FORMAT_COUNT;
}

void yamd_export_options_defaults(yamd_export_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->format = YAMD_EXPORT_HTML;
    options->include_theme = 1;
    options->outline = 0;
    options->embed_images = 0;
    options->strict = 0;
    options->pdf_bookmarks = 1;
    options->image_width = YAMD_IMAGE_EXPORT_WIDTH_DEFAULT;
    options->image_font_size = YAMD_IMAGE_EXPORT_FONT_DEFAULT;
    options->image_quality = YAMD_IMAGE_EXPORT_QUALITY_DEFAULT;
    options->image_format = YAMD_IMAGE_FORMAT_PNG;
    snprintf(options->pdf_paper, sizeof options->pdf_paper, "%s", "a4");
    snprintf(options->pdf_margins, sizeof options->pdf_margins, "%s", "57");
}

const char *yamd_export_format_name(int format) {
    return io_format_valid(format) ? k_io_formats[format].name : NULL;
}

const char *yamd_export_format_label(int format) {
    return io_format_valid(format) ? k_io_formats[format].label : NULL;
}

const char *yamd_export_format_extension(int format) {
    return io_format_valid(format) ? k_io_formats[format].extension : NULL;
}

int yamd_export_format_from_name(const char *name) {
    int i;
    if (!name) return -1;
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)
        if (strcmp(name, k_io_formats[i].name) == 0) return i;
    return -1;
}

int yamd_export_format_available(int format) {
    return io_format_valid(format) ? k_io_formats[format].available : 0;
}

void yamd_export_menu_init(yamd_export_menu *menu) {
    int i;
    if (!menu) return;
    memset(menu, 0, sizeof *menu);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        menu->order[i] = i;
        menu->shown[i] = 1;
    }
}

void yamd_export_menu_normalize(yamd_export_menu *menu) {
    unsigned char seen[YAMD_EXPORT_FORMAT_COUNT];
    int i, ok = 1;
    if (!menu) return;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        int f = menu->order[i];
        if (f < 0 || f >= YAMD_EXPORT_FORMAT_COUNT || seen[f]) {
            ok = 0;
            break;
        }
        seen[f] = 1;
    }
    if (ok) {
        for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)
            if (!seen[i]) ok = 0;
    }
    if (!ok) {
        for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) menu->order[i] = i;
    }
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        menu->shown[i] = menu->shown[i] ? 1 : 0;
        menu->label[i][YAMD_EXPORT_MENU_LABEL_MAX] = '\0';
    }
}

int yamd_export_menu_is_shown(const yamd_export_menu *menu, int format) {
    if (!menu || !io_format_valid(format)) return 0;
    return menu->shown[format] != 0;
}

const char *yamd_export_menu_label(const yamd_export_menu *menu, int format) {
    const char *base = yamd_export_format_label(format);
    if (!base) return NULL;
    if (menu && io_format_valid(format) && menu->label[format][0])
        return menu->label[format];
    return base;
}

int yamd_export_menu_clean_label(const char *raw, char *out, size_t cap) {
    size_t start = 0, end, i, n = 0;
    if (!out || cap == 0) return 0;
    if (!raw) raw = "";
    end = strlen(raw);
    while (raw[start] == ' ' || raw[start] == '\t') start++;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t')) end--;
    if (end - start + 1 > cap) return 0;
    for (i = start; i < end; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 0x20 || c == 0x7F) return 0;
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return 1;
}

int yamd_export_menu_set_label(yamd_export_menu *menu, int format, const char *raw) {
    char clean[YAMD_EXPORT_MENU_LABEL_MAX + 1];
    if (!menu || !io_format_valid(format)) return 0;
    if (!yamd_export_menu_clean_label(raw, clean, sizeof clean)) return 0;
    snprintf(menu->label[format], sizeof menu->label[format], "%s", clean);
    return 1;
}

int yamd_export_menu_move(yamd_export_menu *menu, int format, int delta) {
    int i, at = -1, to;
    if (!menu || !io_format_valid(format) || delta == 0) return 0;
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)
        if (menu->order[i] == format) {
            at = i;
            break;
        }
    if (at < 0) return 0;
    to = at + delta;
    if (to < 0 || to >= YAMD_EXPORT_FORMAT_COUNT) return 0;
    menu->order[at] = menu->order[to];
    menu->order[to] = format;
    return 1;
}

void yamd_export_menu_set_order(yamd_export_menu *menu, const char *order_text) {
    unsigned char listed[YAMD_EXPORT_FORMAT_COUNT];
    int next[YAMD_EXPORT_FORMAT_COUNT];
    const char *p;
    int n = 0, i;
    if (!menu) return;
    memset(listed, 0, sizeof listed);
    p = order_text ? order_text : "";
    while (*p) {
        const char *start = p, *end;
        char token[32];
        size_t len;
        int f;
        while (*p && *p != ',') p++;
        end = p;
        if (*p == ',') p++;
        while (start < end && (*start == ' ' || *start == '\t')) start++;
        while (end > start && (end[-1] == ' ' || end[-1] == '\t')) end--;
        len = (size_t)(end - start);
        if (len == 0 || len >= sizeof token) continue;
        memcpy(token, start, len);
        token[len] = '\0';
        f = yamd_export_format_from_name(token);
        if (f < 0 || listed[f]) continue;
        listed[f] = 1;
        next[n++] = f;
    }
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)
        if (!listed[i]) next[n++] = i;
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        menu->order[i] = next[i];
        menu->shown[i] = listed[i];
    }
}

int yamd_export_menu_order_string(const yamd_export_menu *menu, char *out, size_t cap) {
    unsigned char seen[YAMD_EXPORT_FORMAT_COUNT];
    size_t used = 0;
    int i, any = 0;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    if (!menu) return 1;
    memset(seen, 0, sizeof seen);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        int f = menu->order[i];
        const char *name;
        size_t len;
        if (!io_format_valid(f) || seen[f] || !menu->shown[f]) continue;
        seen[f] = 1;
        name = yamd_export_format_name(f);
        if (!name) continue;
        len = strlen(name);
        if (used + (any ? 1u : 0u) + len + 1 > cap) return 0;
        if (any) out[used++] = ',';
        memcpy(out + used, name, len);
        used += len;
        out[used] = '\0';
        any = 1;
    }
    /* Defensive: a shown format missing from a malformed order still comes
     * out exactly once rather than silently disappearing from the menu. */
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        const char *name;
        size_t len;
        if (!menu->shown[i] || seen[i]) continue;
        name = yamd_export_format_name(i);
        if (!name) continue;
        len = strlen(name);
        if (used + (any ? 1u : 0u) + len + 1 > cap) return 0;
        if (any) out[used++] = ',';
        memcpy(out + used, name, len);
        used += len;
        out[used] = '\0';
        any = 1;
    }
    return 1;
}

static void io_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static int io_put_escaped(yamd_md_buf *out, const char *s) {
    size_t i;
    for (i = 0; s[i]; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': rep = "&quot;"; break;
        case '\'': rep = "&#39;"; break;
        default: break;
        }
        if (rep) {
            if (!yamd_md_buf_puts(out, rep)) return 0;
        } else if (!yamd_md_buf_append(out, s + i, 1)) {
            return 0;
        }
    }
    return 1;
}

static const char io_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int io_base64(const unsigned char *data, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i + 3 <= len) {
        unsigned int v = ((unsigned int)data[i] << 16) | ((unsigned int)data[i + 1] << 8) |
                         (unsigned int)data[i + 2];
        char quad[4];
        quad[0] = io_b64[(v >> 18) & 63u];
        quad[1] = io_b64[(v >> 12) & 63u];
        quad[2] = io_b64[(v >> 6) & 63u];
        quad[3] = io_b64[v & 63u];
        if (!yamd_md_buf_append(out, quad, 4)) return 0;
        i += 3;
    }
    if (i < len) {
        unsigned int v = (unsigned int)data[i] << 16;
        char quad[4];
        quad[0] = io_b64[(v >> 18) & 63u];
        if (i + 1 < len) {
            v |= (unsigned int)data[i + 1] << 8;
            quad[1] = io_b64[(v >> 12) & 63u];
            quad[2] = io_b64[(v >> 6) & 63u];
            quad[3] = '=';
        } else {
            quad[1] = io_b64[(v >> 12) & 63u];
            quad[2] = '=';
            quad[3] = '=';
        }
        if (!yamd_md_buf_append(out, quad, 4)) return 0;
    }
    return 1;
}

static const char *io_sniff_mime(const unsigned char *d, size_t n) {
    if (n >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G' && d[4] == 0x0D &&
        d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A)
        return "image/png";
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return "image/jpeg";
    if (n >= 6 && (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0)) return "image/gif";
    if (n >= 12 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) return "image/webp";
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return "image/bmp";
    if (n >= 12 && memcmp(d + 4, "ftyp", 4) == 0 &&
        (memcmp(d + 8, "avif", 4) == 0 || memcmp(d + 8, "avis", 4) == 0))
        return "image/avif";
    return NULL;
}

static int io_hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int io_percent_decode(const char *s, size_t len, char *out, size_t cap) {
    size_t i = 0, o = 0;
    while (i < len) {
        if (s[i] == '%' && i + 2 < len && io_hex((unsigned char)s[i + 1]) >= 0 &&
            io_hex((unsigned char)s[i + 2]) >= 0) {
            if (o + 1 >= cap) return 0;
            out[o++] = (char)((io_hex((unsigned char)s[i + 1]) << 4) |
                              io_hex((unsigned char)s[i + 2]));
            i += 3;
        } else {
            if (o + 1 >= cap) return 0;
            out[o++] = s[i++];
        }
    }
    out[o] = '\0';
    return 1;
}

/* A local path has no URL scheme; a one-letter prefix followed by ':' is a
 * Windows drive and still counts as local. */
static int io_url_is_local(const char *s, size_t len) {
    size_t i = 0;
    while (i < len && (unsigned char)s[i] <= 0x20) i++;
    if (i >= len || s[i] == '#') return 0;
    if (len - i >= 2 && s[i] == '/' && s[i + 1] == '/') return 0;
    for (; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == ':') {
            if (i == 1 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')))
                return 1;
            return 0;
        }
        if (c == '/' || c == '\\' || c == '?' || c == '#') return 1;
    }
    return 1;
}

typedef struct io_image_ctx {
    const char *base_dir;
} io_image_ctx;

static int io_image_data_uri(void *user, const char *url, size_t len, yamd_md_buf *out) {
    io_image_ctx *ctx = (io_image_ctx *)user;
    char decoded[1024], full[2048];
    const yamd_fs *fs;
    char *data = NULL;
    size_t n = 0, dlen;
    const char *mime;

    if (!ctx || !url || len == 0 || !io_url_is_local(url, len)) return 0;
    if (!io_percent_decode(url, len, decoded, sizeof decoded)) return 0;
    dlen = strlen(decoded);
    if (ctx->base_dir && ctx->base_dir[0] && decoded[0] != '/' && decoded[0] != '\\' &&
        !(decoded[0] && decoded[1] == ':')) {
        size_t blen = strlen(ctx->base_dir);
        if (blen + 1 + dlen + 1 > sizeof full) return 0;
        memcpy(full, ctx->base_dir, blen);
        if (blen && full[blen - 1] != '/' && full[blen - 1] != '\\') full[blen++] = '/';
        memcpy(full + blen, decoded, dlen + 1);
    } else {
        if (dlen + 1 > sizeof full) return 0;
        memcpy(full, decoded, dlen + 1);
    }
    fs = yamd_fs_active();
    if (!fs || !fs->read_file || fs->read_file(fs->user, full, &data, &n) != YAMD_FS_OK) return 0;
    mime = io_sniff_mime((const unsigned char *)data, n);
    if (!mime) {
        free(data);
        return 0;
    }
    if (!yamd_md_buf_puts(out, "data:") || !yamd_md_buf_puts(out, mime) ||
        !yamd_md_buf_puts(out, ";base64,") ||
        !io_base64((const unsigned char *)data, n, out)) {
        free(data);
        return 0;
    }
    free(data);
    return 1;
}

static int io_put_block(yamd_md_buf *out, const char *text) {
    size_t len;
    if (!text || !text[0]) return 1;
    len = strlen(text);
    if (!yamd_md_buf_puts(out, text)) return 0;
    if (text[len - 1] != '\n' && !yamd_md_buf_puts(out, "\n")) return 0;
    return 1;
}

void yamd_html_export_options_init(yamd_html_export_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
}

/* True when a line (without its newline; a trailing CR ignored) is `lit`. */
static int io_line_is(const char *s, size_t len, const char *lit) {
    size_t n = strlen(lit);
    if (len > 0 && s[len - 1] == '\r') len--;
    return len == n && memcmp(s, lit, n) == 0;
}

size_t yamd_export_skip_front_matter(const char *s, size_t len) {
    size_t pos = 0, end = 0;
    if (!s || len < 3) return 0;
    while (end < len && s[end] != '\n') end++;
    if (!io_line_is(s, end, "---")) return 0;
    pos = end < len ? end + 1 : len;
    while (pos < len) {
        size_t start = pos;
        end = pos;
        while (end < len && s[end] != '\n') end++;
        if (io_line_is(s + start, end - start, "---") ||
            io_line_is(s + start, end - start, "..."))
            return end < len ? end + 1 : len;
        pos = end < len ? end + 1 : len;
    }
    return 0;
}

int yamd_export_html(const char *markdown, size_t len, const yamd_html_export_options *options,
                     char **out, size_t *out_len, char *err, size_t err_cap) {
    yamd_md_options mopts;
    yamd_md_document *md;
    yamd_md_buf buf, body;
    yamd_md_html_export_options ropts;
    io_image_ctx ictx;
    const char *title, *css;
    const char *src;
    size_t src_len;
    int ok = 1;

    if (err && err_cap) err[0] = '\0';
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len) {
        io_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        io_error(err, err_cap, "invalid markdown");
        return 0;
    }
    yamd_md_options_typora(&mopts);
    src = markdown ? markdown : "";
    src_len = len;
    if (options && options->strict) {
        size_t skip;
        mopts.strict = 1;
        skip = yamd_export_skip_front_matter(src, src_len);
        if (skip > 0) {
            src += skip;
            src_len -= skip;
        }
    }
    if (options) {
        if (options->inline_math_off) mopts.inline_math = 0;
        mopts.math_paren = options->math_paren ? 1 : 0;
    }
    md = yamd_md_parse(src, src_len, &mopts);
    if (!md) {
        io_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    memset(&ropts, 0, sizeof ropts);
    if (options) {
        ropts.outline = options->outline ? 1 : 0;
        ropts.preserve_softbreak = options->preserve_softbreak ? 1 : 0;
        ropts.preserve_spaces = options->preserve_spaces ? 1 : 0;
        ropts.theme = options->theme;
        if (options->embed_images) {
            ictx.base_dir = options->base_dir;
            ropts.image_url = io_image_data_uri;
            ropts.image_user = &ictx;
        }
    }
    yamd_md_buf_init(&body);
    yamd_md_render_html_export(md, &body, &ropts);
    yamd_md_free(md);

    title = options && options->title && options->title[0] ? options->title : "Document";
    css = options ? options->css : NULL;
    yamd_md_buf_init(&buf);
    ok = yamd_md_buf_puts(&buf,
                          "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n"
                          "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                          "<title>") &&
         io_put_escaped(&buf, title) && yamd_md_buf_puts(&buf, "</title>\n");
    if (ok && css && css[0]) {
        ok = yamd_md_buf_puts(&buf, "<style>\n") && io_put_block(&buf, css) &&
             yamd_md_buf_puts(&buf, "</style>\n");
    }
    if (ok && options) ok = io_put_block(&buf, options->head_extra);
    if (ok) ok = yamd_md_buf_puts(&buf, "</head>\n<body>\n");
    if (ok && body.len) ok = yamd_md_buf_append(&buf, body.data ? body.data : "", body.len);
    if (ok && options) ok = io_put_block(&buf, options->body_extra);
    if (ok) ok = yamd_md_buf_puts(&buf, "</body>\n</html>\n");
    yamd_md_buf_free(&body);
    if (!ok || !buf.data) {
        yamd_md_buf_free(&buf);
        io_error(err, err_cap, "out of memory");
        return 0;
    }
    *out = buf.data;
    *out_len = buf.len;
    return 1;
}

int yamd_export_write_file(const char *html, size_t len, const char *path,
                           int (*cancelled)(void *user), void *cancel_user, char *err,
                           size_t err_cap) {
    const yamd_fs *fs;
    char tmp[1200];
    yamd_fs_result r;

    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        io_error(err, err_cap, "invalid path");
        return 0;
    }
    if (cancelled && cancelled(cancel_user)) {
        io_error(err, err_cap, "cancelled");
        return 0;
    }
    fs = yamd_fs_active();
    if (!fs || !fs->write_temp || !fs->replace) {
        io_error(err, err_cap, "file system unavailable");
        return 0;
    }
    r = fs->write_temp(fs->user, path, html ? html : "", len, tmp, sizeof tmp);
    if (r != YAMD_FS_OK) {
        io_error(err, err_cap, "cannot write %s", path);
        return 0;
    }
    if (cancelled && cancelled(cancel_user)) {
        if (fs->discard) fs->discard(fs->user, tmp);
        io_error(err, err_cap, "cancelled");
        return 0;
    }
    r = fs->replace(fs->user, tmp, path);
    if (r != YAMD_FS_OK) {
        if (fs->discard) fs->discard(fs->user, tmp);
        io_error(err, err_cap, "cannot replace %s", path);
        return 0;
    }
    return 1;
}

int yamd_export_html_file(const char *markdown, size_t len,
                          const yamd_html_export_options *options, const char *path,
                          char *err, size_t err_cap) {
    char *html = NULL;
    size_t hlen = 0;
    int ok;

    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        io_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_html(markdown, len, options, &html, &hlen, err, err_cap)) return 0;
    ok = yamd_export_write_file(html, hlen, path, NULL, NULL, err, err_cap);
    free(html);
    return ok;
}

static int io_ci_equal(const char *s, const char *lit) {
    size_t i;
    if (!s || !lit) return 0;
    for (i = 0; s[i] && lit[i]; i++) {
        unsigned char a = (unsigned char)s[i], b = (unsigned char)lit[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return s[i] == '\0' && lit[i] == '\0';
}

static int io_bool_word(const char *v, int *out) {
    if (io_ci_equal(v, "true") || io_ci_equal(v, "yes") || io_ci_equal(v, "on") ||
        io_ci_equal(v, "1")) {
        *out = 1;
        return 1;
    }
    if (io_ci_equal(v, "false") || io_ci_equal(v, "no") || io_ci_equal(v, "off") ||
        io_ci_equal(v, "0")) {
        *out = 0;
        return 1;
    }
    return 0;
}

/* A plain file base name for the themes folder: 1..63 bytes, no separators,
 * ':' or "..". */
static int io_theme_name_valid(const char *s) {
    size_t n, i;
    if (!s || !s[0]) return 0;
    n = strlen(s);
    if (n >= 64) return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':') return 0;
    }
    if (strstr(s, "..")) return 0;
    return 1;
}

static int io_parse_int_range(const char *s, int lo, int hi, int *out) {
    char *end = NULL;
    long v;
    if (!s || !out) return 0;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return 0;
    v = strtol(s, &end, 10);
    if (end == s) return 0;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0' || v < lo || v > hi) return 0;
    *out = (int)v;
    return 1;
}

int yamd_export_apply_front_matter(const char *markdown, size_t len,
                                   yamd_export_options *options) {
    char val[YAMD_EXPORT_EXTRA_MAX + 2];
    int applied = 0, b, ival;

    if (!markdown || !len || !options) return 0;
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-format", val, sizeof val)) {
        int f = yamd_export_format_from_name(val);
        if (f >= 0) {
            options->format = f;
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-theme", val, sizeof val)) {
        char trimmed[64];
        size_t a = 0, end = strlen(val), n;
        while (a < end && (val[a] == ' ' || val[a] == '\t')) a++;
        while (end > a && (val[end - 1] == ' ' || val[end - 1] == '\t')) end--;
        n = end - a;
        if (n > 0 && n < sizeof trimmed) {
            memcpy(trimmed, val + a, n);
            trimmed[n] = '\0';
            if (io_theme_name_valid(trimmed)) {
                snprintf(options->theme, sizeof options->theme, "%s", trimmed);
                applied++;
            }
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-include-theme", val,
                                  sizeof val) &&
        io_bool_word(val, &b)) {
        options->include_theme = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-outline", val, sizeof val) &&
        io_bool_word(val, &b)) {
        options->outline = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-embed-images", val,
                                  sizeof val) &&
        io_bool_word(val, &b)) {
        options->embed_images = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-strict", val, sizeof val) &&
        io_bool_word(val, &b)) {
        options->strict = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-head-extra", val, sizeof val)) {
        if (strlen(val) <= YAMD_EXPORT_EXTRA_MAX) {
            do { char *dst_p = options->head_extra; size_t mn = strlen(val); if (mn >= sizeof options->head_extra) mn = sizeof options->head_extra - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-body-extra", val, sizeof val)) {
        if (strlen(val) <= YAMD_EXPORT_EXTRA_MAX) {
            do { char *dst_p = options->body_extra; size_t mn = strlen(val); if (mn >= sizeof options->body_extra) mn = sizeof options->body_extra - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-paper", val, sizeof val)) {
        double w = 0.0, h = 0.0;
        if (yamd_pdf_paper_size(val, &w, &h) && strlen(val) < sizeof options->pdf_paper) {
            do { char *dst_p = options->pdf_paper; size_t mn = strlen(val); if (mn >= sizeof options->pdf_paper) mn = sizeof options->pdf_paper - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-margins", val, sizeof val)) {
        double m[4];
        if (yamd_pdf_parse_margins(val, m) && strlen(val) < sizeof options->pdf_margins) {
            do { char *dst_p = options->pdf_margins; size_t mn = strlen(val); if (mn >= sizeof options->pdf_margins) mn = sizeof options->pdf_margins - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-page-break-h1", val,
                                  sizeof val) &&
        io_bool_word(val, &b)) {
        options->pdf_page_break_h1 = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-bookmarks", val, sizeof val) &&
        io_bool_word(val, &b)) {
        options->pdf_bookmarks = b;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-header", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_header) {
            do { char *dst_p = options->pdf_header; size_t mn = strlen(val); if (mn >= sizeof options->pdf_header) mn = sizeof options->pdf_header - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-footer", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_footer) {
            do { char *dst_p = options->pdf_footer; size_t mn = strlen(val); if (mn >= sizeof options->pdf_footer) mn = sizeof options->pdf_footer - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-title", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_title) {
            do { char *dst_p = options->pdf_title; size_t mn = strlen(val); if (mn >= sizeof options->pdf_title) mn = sizeof options->pdf_title - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-author", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_author) {
            do { char *dst_p = options->pdf_author; size_t mn = strlen(val); if (mn >= sizeof options->pdf_author) mn = sizeof options->pdf_author - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-subject", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_subject) {
            do { char *dst_p = options->pdf_subject; size_t mn = strlen(val); if (mn >= sizeof options->pdf_subject) mn = sizeof options->pdf_subject - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-keywords", val, sizeof val)) {
        if (strlen(val) < sizeof options->pdf_keywords) {
            do { char *dst_p = options->pdf_keywords; size_t mn = strlen(val); if (mn >= sizeof options->pdf_keywords) mn = sizeof options->pdf_keywords - 1; memcpy(dst_p, val, mn); dst_p[mn] = '\0'; } while (0);
            applied++;
        }
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-image-width", val,
                                  sizeof val) &&
        io_parse_int_range(val, YAMD_IMAGE_EXPORT_WIDTH_MIN, YAMD_IMAGE_EXPORT_WIDTH_MAX,
                           &ival)) {
        options->image_width = ival;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-image-font-size", val,
                                  sizeof val) &&
        io_parse_int_range(val, YAMD_IMAGE_EXPORT_FONT_MIN, YAMD_IMAGE_EXPORT_FONT_MAX, &ival)) {
        options->image_font_size = ival;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-image-quality", val,
                                  sizeof val) &&
        io_parse_int_range(val, YAMD_IMAGE_EXPORT_QUALITY_MIN, YAMD_IMAGE_EXPORT_QUALITY_MAX,
                           &ival)) {
        options->image_quality = ival;
        applied++;
    }
    if (yamd_doc_front_matter_get(markdown, len, "yamd-export-image-format", val,
                                  sizeof val)) {
        int f = yamd_image_format_from_name(val);
        if (f >= 0) {
            options->image_format = f;
            applied++;
        }
    }
    return applied;
}
