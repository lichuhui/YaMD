#include "core/image_md.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int img_ci_eq(const char *a, size_t alen, const char *lower) {
    size_t i, n = strlen(lower);
    if (alen != n) return 0;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)a[i]) != lower[i]) return 0;
    return 1;
}

static int img_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static int img_digits_int(const char *s, size_t len, int *out) {
    size_t i = 0;
    long v = 0;
    while (i < len && img_space(s[i])) i++;
    while (i < len && s[i] >= '0' && s[i] <= '9') {
        if (v < 1000000L) v = v * 10 + (s[i] - '0');
        i++;
    }
    if (i == 0 || v <= 0) return 0;
    /* Accept a trailing `px` suffix (the common HTML spelling). */
    while (i < len && img_space(s[i])) i++;
    if (i + 2 == len && (s[i] == 'p' || s[i] == 'P') && (s[i + 1] == 'x' || s[i + 1] == 'X'))
        i += 2;
    if (i != len) return 0;
    *out = (int)v;
    return 1;
}

/* Reads one attribute starting at `i` (which is not whitespace and not the
 * closing `>`). Fills the attribute name span and value span (value_len == 0
 * when the attribute has no value) and returns the position after it; 0 on a
 * malformed unterminated quote. */
static size_t img_attr(const char *tag, size_t len, size_t i, size_t *name_start,
                       size_t *name_len, size_t *val_start, size_t *val_len) {
    size_t ns = i, nl, vs = i, vl = 0;
    while (i < len && !img_space(tag[i]) && tag[i] != '=' && tag[i] != '>' && tag[i] != '/') i++;
    nl = i - ns;
    while (i < len && img_space(tag[i])) i++;
    if (i < len && tag[i] == '=') {
        i++;
        while (i < len && img_space(tag[i])) i++;
        if (i < len && (tag[i] == '"' || tag[i] == '\'')) {
            char q = tag[i++];
            vs = i;
            while (i < len && tag[i] != q) i++;
            if (i >= len) return 0;
            vl = i - vs;
            i++;
        } else {
            vs = i;
            while (i < len && !img_space(tag[i]) && tag[i] != '>' &&
                   !(tag[i] == '/' && i + 1 < len && tag[i + 1] == '>'))
                i++;
            vl = i - vs;
        }
    }
    *name_start = ns;
    *name_len = nl;
    *val_start = vs;
    *val_len = vl;
    return i;
}

int yamd_img_tag_parse(const char *tag, size_t len, yamd_img_tag *out) {
    size_t i;
    int have_src = 0, have_alt = 0;

    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!tag || len < 4) return 0;
    if (tag[0] != '<' || !img_ci_eq(tag + 1, 3, "img")) return 0;
    if (len > 4 && !img_space(tag[4]) && tag[4] != '>' && tag[4] != '/') return 0;
    i = 4;
    for (;;) {
        while (i < len && img_space(tag[i])) i++;
        if (i >= len) return 0;
        if (tag[i] == '>') break;
        if (tag[i] == '/' && i + 1 < len && tag[i + 1] == '>') break;
        if (tag[i] == '/') {
            i++;
            continue;
        }
        {
            size_t ns, nl, vs, vl;
            size_t next = img_attr(tag, len, i, &ns, &nl, &vs, &vl);
            if (next == 0) return 0;
            i = next;
            if (nl == 0) continue;
            if (img_ci_eq(tag + ns, nl, "src") && !have_src) {
                out->src_start = vs;
                out->src_len = vl;
                have_src = 1;
            } else if (img_ci_eq(tag + ns, nl, "alt") && !have_alt) {
                out->alt_start = vs;
                out->alt_len = vl;
                have_alt = 1;
            } else if (img_ci_eq(tag + ns, nl, "width")) {
                int w = 0;
                if (img_digits_int(tag + vs, vl, &w)) {
                    out->has_width = 1;
                    out->width = w;
                }
            } else if (img_ci_eq(tag + ns, nl, "height")) {
                int h = 0;
                if (img_digits_int(tag + vs, vl, &h)) {
                    out->has_height = 1;
                    out->height = h;
                }
            }
        }
    }
    return have_src && out->src_len > 0;
}

int yamd_img_tag_block_range(const char *src, size_t start, size_t end, size_t *tag_start,
                             size_t *tag_end) {
    size_t a = start, b = end;
    yamd_img_tag parsed;
    if (!src || end <= start) return 0;
    while (a < b && img_space(src[a])) a++;
    while (b > a && img_space(src[b - 1])) b--;
    if (b - a < 4 || src[a] != '<') return 0;
    if (!yamd_img_tag_parse(src + a, b - a, &parsed)) return 0;
    if (src[b - 1] != '>') return 0;
    /* No second tag or trailing content before the closing '>': the parser
     * stops at the first '>' so the last byte being '>' means the range ends
     * at the tag's own end for any well-formed single tag. */
    if (tag_start) *tag_start = a;
    if (tag_end) *tag_end = b;
    return 1;
}

typedef struct img_buf {
    char *data;
    size_t len, cap;
} img_buf;

static int img_put(img_buf *b, const char *p, size_t n) {
    if (n == 0) return 1;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 128;
        char *grown;
        while (cap < b->len + n + 1) cap *= 2;
        grown = (char *)realloc(b->data, cap);
        if (!grown) return 0;
        b->data = grown;
        b->cap = cap;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 1;
}

static int img_put_escaped(img_buf *b, const char *s, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        switch (s[i]) {
        case '"': if (!img_put(b, "&quot;", 6)) return 0; break;
        case '<': if (!img_put(b, "&lt;", 4)) return 0; break;
        case '>': if (!img_put(b, "&gt;", 4)) return 0; break;
        default: if (!img_put(b, s + i, 1)) return 0; break;
        }
    }
    return 1;
}

char *yamd_img_tag_scale(const char *tag, size_t len, int width, int height, size_t *out_len) {
    img_buf b;
    size_t i;
    char num[64];

    if (out_len) *out_len = 0;
    if (!tag || width <= 0 || height <= 0) return NULL;
    {
        yamd_img_tag parsed;
        if (!yamd_img_tag_parse(tag, len, &parsed)) return NULL;
    }
    memset(&b, 0, sizeof b);
    if (!img_put(&b, "<img", 4)) goto fail;
    i = 4;
    for (;;) {
        size_t attr_start, ns, nl, vs, vl, next;
        while (i < len && img_space(tag[i])) i++;
        if (i >= len) break;
        if (tag[i] == '>') break;
        if (tag[i] == '/' && i + 1 < len && tag[i + 1] == '>') break;
        if (tag[i] == '/') {
            i++;
            continue;
        }
        attr_start = i;
        next = img_attr(tag, len, i, &ns, &nl, &vs, &vl);
        if (next == 0) goto fail;
        i = next;
        if (img_ci_eq(tag + ns, nl, "width") || img_ci_eq(tag + ns, nl, "height")) continue;
        if (!img_put(&b, " ", 1)) goto fail;
        if (!img_put(&b, tag + attr_start, i - attr_start)) goto fail;
    }
    snprintf(num, sizeof num, " width=\"%d\" height=\"%d\" />", width, height);
    if (!img_put(&b, num, strlen(num))) goto fail;
    b.data[b.len] = '\0';
    if (out_len) *out_len = b.len;
    return b.data;

fail:
    free(b.data);
    return NULL;
}

char *yamd_img_tag_build(const char *src, size_t src_len, const char *alt, size_t alt_len,
                         int width, int height, size_t *out_len) {
    img_buf b;
    char nums[64];
    if (out_len) *out_len = 0;
    if (!src || width <= 0 || height <= 0) return NULL;
    memset(&b, 0, sizeof b);
    if (!img_put(&b, "<img src=\"", 10)) goto fail;
    if (!img_put_escaped(&b, src, src_len)) goto fail;
    if (!img_put(&b, "\" alt=\"", 7)) goto fail;
    if (alt && alt_len && !img_put_escaped(&b, alt, alt_len)) goto fail;
    if (!img_put(&b, "\"", 1)) goto fail;
    snprintf(nums, sizeof nums, " width=\"%d\" height=\"%d\" />", width, height);
    if (!img_put(&b, nums, strlen(nums))) goto fail;
    b.data[b.len] = '\0';
    if (out_len) *out_len = b.len;
    return b.data;
fail:
    free(b.data);
    return NULL;
}
