#include "service/export_util.h"

#include "core/md.h"
#include "service/file.h"

#include <stdlib.h>
#include <string.h>

void yamd_export_xml_escape(yamd_md_buf *out, const char *s, size_t len, int attr) {
    size_t i;
    if (!s) return;
    for (i = 0; i < len; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': if (attr) rep = "&quot;"; break;
        case '\'': if (attr) rep = "&#39;"; break;
        default: break;
        }
        if (rep) {
            (void)yamd_md_buf_puts(out, rep);
        } else {
            (void)yamd_md_buf_append(out, s + i, 1);
        }
    }
}

static int util_ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        unsigned char a = (unsigned char)*s++;
        unsigned char b = (unsigned char)*prefix++;
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

int yamd_export_url_safe(const char *url) {
    const char *p = url;
    if (!url || !url[0]) return 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (!*p) return 0;
    if (util_ci_prefix(p, "javascript:") || util_ci_prefix(p, "vbscript:") ||
        util_ci_prefix(p, "data:"))
        return 0;
    return 1;
}

void yamd_export_plain_text(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    if (!node) return;
    switch (node->type) {
    case YAMD_MD_TEXT:
    case YAMD_MD_CODE:
    case YAMD_MD_HTML_INLINE:
    case YAMD_MD_MATH_INLINE:
        if (node->literal && node->literal_len)
            (void)yamd_md_buf_append(out, node->literal, node->literal_len);
        return;
    case YAMD_MD_SOFTBREAK:
        (void)yamd_md_buf_append(out, " ", 1);
        return;
    case YAMD_MD_LINEBREAK:
        (void)yamd_md_buf_append(out, "\n", 1);
        return;
    default:
        break;
    }
    for (child = node->first_child; child; child = child->next)
        yamd_export_plain_text(child, out);
}

static int img_url_is_local(const char *s, size_t len) {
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

static int img_hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int img_percent_decode(const char *s, size_t len, char *out, size_t cap) {
    size_t i = 0, o = 0;
    while (i < len) {
        if (s[i] == '%' && i + 2 < len && img_hex((unsigned char)s[i + 1]) >= 0 &&
            img_hex((unsigned char)s[i + 2]) >= 0) {
            if (o + 1 >= cap) return 0;
            out[o++] = (char)((img_hex((unsigned char)s[i + 1]) << 4) |
                              img_hex((unsigned char)s[i + 2]));
            i += 3;
        } else {
            if (o + 1 >= cap) return 0;
            out[o++] = s[i++];
        }
    }
    out[o] = '\0';
    return 1;
}

static unsigned img_be32(const unsigned char *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

static void img_dims(const unsigned char *d, size_t n, const char *ext, unsigned *w,
                     unsigned *h) {
    *w = 0;
    *h = 0;
    if (strcmp(ext, "png") == 0 && n >= 24) {
        *w = img_be32(d + 16);
        *h = img_be32(d + 20);
    } else if (strcmp(ext, "gif") == 0 && n >= 10) {
        *w = (unsigned)d[6] | ((unsigned)d[7] << 8);
        *h = (unsigned)d[8] | ((unsigned)d[9] << 8);
    } else if (strcmp(ext, "bmp") == 0 && n >= 26) {
        *w = (unsigned)d[18] | ((unsigned)d[19] << 8) | ((unsigned)d[20] << 16) |
             ((unsigned)d[21] << 24);
        *h = (unsigned)d[22] | ((unsigned)d[23] << 8) | ((unsigned)d[24] << 16) |
             ((unsigned)d[25] << 24);
    } else if (strcmp(ext, "webp") == 0 && n >= 30 && memcmp(d + 12, "VP8X", 4) == 0) {
        *w = 1u + (unsigned)d[24] + ((unsigned)d[25] << 8) + ((unsigned)d[26] << 16);
        *h = 1u + (unsigned)d[27] + ((unsigned)d[28] << 8) + ((unsigned)d[29] << 16);
    } else if (strcmp(ext, "jpg") == 0 && n >= 4) {
        size_t pos = 2;
        while (pos + 3 < n) {
            unsigned m;
            size_t seg;
            if (d[pos] != 0xFF) {
                pos++;
                continue;
            }
            while (pos < n && d[pos] == 0xFF) pos++;
            if (pos >= n) break;
            m = d[pos++];
            if (m == 0xD8 || m == 0xD9 || m == 0x01) continue;
            if (pos + 2 > n) break;
            seg = ((size_t)d[pos] << 8) | (size_t)d[pos + 1];
            if (seg < 2 || pos + seg > n) break;
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC && seg >= 7) {
                *h = ((unsigned)d[pos + 3] << 8) | d[pos + 4];
                *w = ((unsigned)d[pos + 5] << 8) | d[pos + 6];
                break;
            }
            pos += seg;
        }
    }
}

int yamd_export_load_local_image(const char *base_dir, const char *url,
                                 yamd_export_image_data *img) {
    char decoded[1024], full[2048];
    size_t len, dlen, n = 0;
    const yamd_fs *fs;
    char *data = NULL;
    const char *mime = NULL;
    const char *ext = NULL;
    char *cut;
    unsigned w = 0, h = 0;

    if (!img) return 0;
    memset(img, 0, sizeof *img);
    if (!url) return 0;
    len = strlen(url);
    if (len == 0 || len >= sizeof decoded || !img_url_is_local(url, len)) return 0;
    if (!img_percent_decode(url, len, decoded, sizeof decoded)) return 0;
    cut = strpbrk(decoded, "?#");
    if (cut) *cut = '\0';
    dlen = strlen(decoded);
    if (dlen == 0) return 0;

    if (base_dir && base_dir[0] && decoded[0] != '/' && decoded[0] != '\\' &&
        !(decoded[0] && decoded[1] == ':')) {
        size_t blen = strlen(base_dir);
        if (blen + 1 + dlen + 1 > sizeof full) return 0;
        memcpy(full, base_dir, blen);
        if (blen && full[blen - 1] != '/' && full[blen - 1] != '\\') full[blen++] = '/';
        memcpy(full + blen, decoded, dlen + 1);
    } else {
        if (dlen + 1 > sizeof full) return 0;
        memcpy(full, decoded, dlen + 1);
    }

    fs = yamd_fs_active();
    if (!fs || !fs->read_file || fs->read_file(fs->user, full, &data, &n) != YAMD_FS_OK ||
        !data)
        return 0;
    if (n < 8 || n > (size_t)64 * 1024 * 1024) {
        free(data);
        return 0;
    }
    {
        const unsigned char *d = (const unsigned char *)data;
        if (d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G' && d[4] == 0x0D &&
            d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A) {
            mime = "image/png";
            ext = "png";
        } else if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
            mime = "image/jpeg";
            ext = "jpg";
        } else if (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0) {
            mime = "image/gif";
            ext = "gif";
        } else if (n >= 12 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) {
            mime = "image/webp";
            ext = "webp";
        } else if (n >= 2 && d[0] == 'B' && d[1] == 'M') {
            mime = "image/bmp";
            ext = "bmp";
        }
    }
    if (!ext || !mime) {
        free(data);
        return 0;
    }
    img_dims((const unsigned char *)data, n, ext, &w, &h);
    img->data = (unsigned char *)data;
    img->size = n;
    memcpy(img->ext, ext, strlen(ext) + 1);
    img->mime = mime;
    img->width = w;
    img->height = h;
    return 1;
}

void yamd_export_image_data_free(yamd_export_image_data *img) {
    if (!img) return;
    free(img->data);
    memset(img, 0, sizeof *img);
}
