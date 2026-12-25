#include "service/image_manage.h"
#include "service/i18n.h"
#include "support/path.h"

#include "core/doc.h"
#include "core/image_md.h"
#include "core/md.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <windows.h>
#include <sys/stat.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#define IMG_READ_MAX ((size_t)64 * 1024 * 1024)

static void im_err(char *err, size_t cap, const char *msg) {
    if (err && cap) snprintf(err, cap, "%s", YAMD_TE(msg));
}

static int im_is_sep(char c) { return c == '/' || c == '\\'; }

static int im_ci_prefix(const char *s, size_t len, const char *prefix) {
    size_t i, n = strlen(prefix);
    if (len < n) return 0;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) return 0;
    return 1;
}

static int im_is_svg_text(const unsigned char *data, size_t len) {
    size_t i = 0;
    while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n' ||
                       data[i] == 0xEF || data[i] == 0xBB || data[i] == 0xBF))
        i++;
    if (i + 1 < len && data[i] == '<' && data[i + 1] == '?') {
        while (i + 1 < len && !(data[i] == '?' && data[i + 1] == '>')) i++;
        if (i + 1 < len) i += 2;
    }
    while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n'))
        i++;
    if (i + 1 < len && data[i] == '<' && data[i + 1] == '!') {
        while (i + 2 < len && !(data[i] == '-' && data[i + 1] == '-')) {
            if (data[i] == '>' && i > 0 && data[i - 1] == '?') break;
            if (data[i] == '[' && data[i + 1] == 'C') break;
            i++;
        }
        if (i + 2 < len && data[i] == '<' && data[i + 1] == '!' && data[i + 2] == '-') {
            while (i + 2 < len && !(data[i] == '-' && data[i + 1] == '-' && data[i + 2] == '>'))
                i++;
            if (i + 2 < len) i += 3;
        }
        while (i < len && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' ||
                           data[i] == '\n'))
            i++;
    }
    return i + 4 <= len && im_ci_prefix((const char *)data + i, 4, "<svg");
}

int yamd_image_format_ext(const unsigned char *data, size_t len, char *out, size_t cap) {
    const char *ext = NULL;
    if (!data || !out || cap < 5) return 0;
    if (len >= 8 && memcmp(data, "\x89PNG\r\n\x1a\n", 8) == 0) ext = ".png";
    else if (len >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) ext = ".jpg";
    else if (len >= 6 && (memcmp(data, "GIF87a", 6) == 0 || memcmp(data, "GIF89a", 6) == 0))
        ext = ".gif";
    else if (len >= 12 && memcmp(data, "RIFF", 4) == 0 && memcmp(data + 8, "WEBP", 4) == 0)
        ext = ".webp";
    else if (len >= 12 && memcmp(data + 4, "ftyp", 4) == 0 &&
             (memcmp(data + 8, "avif", 4) == 0 || memcmp(data + 8, "avis", 4) == 0))
        ext = ".avif";
    else if (len >= 2 && data[0] == 'B' && data[1] == 'M') ext = ".bmp";
    else if (im_is_svg_text(data, len)) ext = ".svg";
    if (!ext) return 0;
    snprintf(out, cap, "%s", ext);
    return 1;
}

int yamd_image_path_is_image(const char *path) {
    const char *dot;
    char ext[16];
    size_t i, n;
    if (!path) return 0;
    dot = strrchr(path, '.');
    if (!dot || dot[1] == '\0') return 0;
    n = strlen(dot);
    if (n >= sizeof ext) return 0;
    for (i = 0; i < n; i++) ext[i] = (char)tolower((unsigned char)dot[i]);
    ext[n] = '\0';
    return strcmp(ext, ".png") == 0 || strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0 ||
           strcmp(ext, ".gif") == 0 || strcmp(ext, ".webp") == 0 ||
           strcmp(ext, ".avif") == 0 || strcmp(ext, ".bmp") == 0 ||
           strcmp(ext, ".tga") == 0 || strcmp(ext, ".svg") == 0;
}

int yamd_image_path_is_absolute(const char *path) {
    if (!path || !path[0]) return 0;
    if (im_is_sep(path[0])) return 1;
    return isalpha((unsigned char)path[0]) && path[1] == ':' &&
           (im_is_sep(path[2]) || path[2] == '\0');
}

int yamd_image_path_dirname(const char *path, char *out, size_t cap) {
    const char *sep = NULL, *p;
    size_t n;
    if (!path || !out || cap == 0) return 0;
    for (p = path; *p; p++)
        if (im_is_sep(*p)) sep = p;
    if (!sep) {
        if (cap < 2) return 0;
        out[0] = '.';
        out[1] = '\0';
        return 1;
    }
    n = (size_t)(sep - path);
    if (n == 0) n = 1;
    if (n >= cap) return 0;
    memcpy(out, path, n);
    out[n] = '\0';
    return 1;
}

/* Normalizes separators and `.`/`..` segments into `out`. A drive prefix
 * (`C:`) is kept at the front, as is a leading `/` for an absolute path. */
static int im_normalize(const char *in, char *out, size_t cap) {
    char buf[2048];
    const char *parts[128];
    size_t lens[128];
    int count = 0, drive = 0, abs = 0;
    size_t len, i, used = 0;

    if (!in || !out || cap == 0) return 0;
    len = strlen(in);
    if (len >= sizeof buf) return 0;
    memcpy(buf, in, len + 1);
    for (i = 0; i < len; i++) {
        if (im_is_sep(buf[i])) buf[i] = '/';
    }
    if (isalpha((unsigned char)buf[0]) && buf[1] == ':' && (buf[2] == '/' || buf[2] == '\0')) {
        drive = 1;
        abs = 1;
        i = 2;
    } else if (buf[0] == '/') {
        abs = 1;
        i = 1;
    } else {
        i = 0;
    }
    while (i < len) {
        size_t start;
        while (i < len && buf[i] == '/') i++;
        if (i >= len) break;
        start = i;
        while (i < len && buf[i] != '/') i++;
        if (i - start == 1 && buf[start] == '.') continue;
        if (i - start == 2 && buf[start] == '.' && buf[start + 1] == '.') {
            if (count > 0 && !(lens[count - 1] == 2 && parts[count - 1][0] == '.' &&
                               parts[count - 1][1] == '.')) {
                count--;
            } else if (!abs) {
                if (count >= 128) return 0;
                parts[count] = buf + start;
                lens[count++] = 2;
            }
            continue;
        }
        if (count >= 128) return 0;
        parts[count] = buf + start;
        lens[count++] = i - start;
    }
    if (drive) {
        if (cap < 3) return 0;
        out[used++] = buf[0];
        out[used++] = ':';
    }
    if (abs) {
        if (used + 1 >= cap) return 0;
        out[used++] = '/';
    }
    for (i = 0; i < (size_t)count; i++) {
        if (i > 0) {
            if (used + 1 >= cap) return 0;
            out[used++] = '/';
        }
        if (used + lens[i] >= cap) return 0;
        memcpy(out + used, parts[i], lens[i]);
        used += lens[i];
    }
    if (used == 0) {
        if (cap < 2) return 0;
        out[used++] = '.';
    }
    out[used] = '\0';
    return 1;
}

int yamd_image_path_equal(const char *a, const char *b) {
    char na[2048], nb[2048];
    if (!im_normalize(a, na, sizeof na) || !im_normalize(b, nb, sizeof nb)) return 0;
#if defined(_WIN32)
    return _stricmp(na, nb) == 0;
#else
    return strcmp(na, nb) == 0;
#endif
}

int yamd_image_path_relative(const char *from_dir, const char *to_path, char *out, size_t cap) {
    char f[2048], t[2048];
    const char *fp[128], *tp[128];
    size_t fl[128], tl[128];
    int fc = 0, tc = 0, fdrive = 0, tdrive = 0, fabs = 0, tabs = 0, common = 0, i;
    size_t fpos, tpos, pos = 0;

    if (!from_dir || !to_path || !out || cap == 0) return 0;
    if (!im_normalize(from_dir, f, sizeof f) || !im_normalize(to_path, t, sizeof t)) return 0;
    fpos = 0;
    tpos = 0;
    if (isalpha((unsigned char)f[0]) && f[1] == ':' && (f[2] == '/' || f[2] == '\0')) {
        fdrive = 1;
        fabs = 1;
        fpos = 2;
    } else if (f[0] == '/') {
        fabs = 1;
        fpos = 1;
    }
    if (isalpha((unsigned char)t[0]) && t[1] == ':' && (t[2] == '/' || t[2] == '\0')) {
        tdrive = 1;
        tabs = 1;
        tpos = 2;
    } else if (t[0] == '/') {
        tabs = 1;
        tpos = 1;
    }
    if (fdrive != tdrive || fabs != tabs) return 0;
    if (fdrive && tolower((unsigned char)f[0]) != tolower((unsigned char)t[0])) return 0;
    /* `.` is the current directory itself, not a directory named "." with one
     * component. Leaving it as a token makes `relative(".", "assets/pic.png")`
     * answer "../assets/pic.png", which points one level above the working
     * directory where an untitled document's images are actually copied. */
    if (!(f[0] == '.' && f[1] == '\0')) {
        while (fpos < strlen(f)) {
            size_t s;
            while (fpos < strlen(f) && f[fpos] == '/') fpos++;
            if (fpos >= strlen(f)) break;
            s = fpos;
            while (fpos < strlen(f) && f[fpos] != '/') fpos++;
            fp[fc] = f + s;
            fl[fc++] = fpos - s;
        }
    }
    if (!(t[0] == '.' && t[1] == '\0')) {
        while (tpos < strlen(t)) {
            size_t s;
            while (tpos < strlen(t) && t[tpos] == '/') tpos++;
            if (tpos >= strlen(t)) break;
            s = tpos;
            while (tpos < strlen(t) && t[tpos] != '/') tpos++;
            tp[tc] = t + s;
            tl[tc++] = tpos - s;
        }
    }
    while (common < fc && common < tc && fl[common] == tl[common]) {
#if defined(_WIN32)
        if (_strnicmp(fp[common], tp[common], fl[common]) != 0) break;
#else
        if (strncmp(fp[common], tp[common], fl[common]) != 0) break;
#endif
        common++;
    }
    for (i = common; i < fc; i++) {
        if (pos + 3 >= cap) return 0;
        memcpy(out + pos, "../", 3);
        pos += 3;
    }
    for (i = common; i < tc; i++) {
        if (i > common) {
            if (pos + 1 >= cap) return 0;
            out[pos++] = '/';
        }
        if (pos + tl[i] >= cap) return 0;
        memcpy(out + pos, tp[i], tl[i]);
        pos += tl[i];
    }
    if (pos == 0) {
        if (cap < 2) return 0;
        out[pos++] = '.';
    }
    out[pos] = '\0';
    return 1;
}

int yamd_image_url_escape(const char *path, char *out, size_t cap) {
    static const char *hex = "0123456789ABCDEF";
    size_t i, n = 0;
    if (!path || !out || cap == 0) return 0;
    for (i = 0; path[i]; i++) {
        unsigned char c = (unsigned char)path[i];
        int enc = c == ' ' || c == '(' || c == ')' || c == '%' || c == '#' || c == '?' ||
                  c == '[' || c == ']' || c == '"' || c == '<' || c == '>';
        if (enc) {
            if (n + 3 >= cap) return 0;
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 15];
        } else {
            if (c < 0x20 || c == 0x7f) {
                if (n + 3 >= cap) return 0;
                out[n++] = '%';
                out[n++] = hex[c >> 4];
                out[n++] = hex[c & 15];
            } else {
                if (n + 1 >= cap) return 0;
                out[n++] = (char)c;
            }
        }
    }
    out[n] = '\0';
    return 1;
}

static int im_hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int yamd_image_url_unescape(const char *url, size_t len, char *out, size_t cap) {
    size_t i, n = 0;
    if (!url || !out || cap == 0) return 0;
    for (i = 0; i < len; i++) {
        if (url[i] == '%' && i + 2 < len && im_hex((unsigned char)url[i + 1]) >= 0 &&
            im_hex((unsigned char)url[i + 2]) >= 0) {
            if (n + 1 >= cap) return 0;
            out[n++] = (char)((im_hex((unsigned char)url[i + 1]) << 4) |
                              im_hex((unsigned char)url[i + 2]));
            i += 2;
        } else {
            if (n + 1 >= cap) return 0;
            out[n++] = url[i];
        }
    }
    out[n] = '\0';
    return 1;
}

static int im_mkdir_one(const char *path) {
#if defined(_WIN32)
    if (yamd_path_mkdir(path) == 0) return 1;
#else
    if (mkdir(path, 0700) == 0) return 1;
#endif
    return errno == EEXIST;
}

static int im_mkdir_p(const char *path) {
    char buf[1200];
    size_t len, i;
    char sep;
    if (!path || !path[0]) return 0;
    len = strlen(path);
    if (len >= sizeof buf) return 0;
    memcpy(buf, path, len + 1);
    while (len > 1 && im_is_sep(buf[len - 1])) buf[--len] = '\0';
    i = 1;
    if (len >= 3 && isalpha((unsigned char)buf[0]) && buf[1] == ':' &&
        (im_is_sep(buf[2]) || buf[2] == '\0'))
        i = 3;
    for (; i < len; i++) {
        if (!im_is_sep(buf[i])) continue;
        sep = buf[i];
        buf[i] = '\0';
        if (buf[0] && !im_mkdir_one(buf)) {
            buf[i] = sep;
            return 0;
        }
        buf[i] = sep;
    }
    return im_mkdir_one(buf);
}

int yamd_image_read_file(const char *path, unsigned char **data, size_t *len, char *err,
                         size_t err_cap) {
    FILE *f;
    long size;
    unsigned char *buf;
    size_t got;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!path || !data || !len) {
        im_err(err, err_cap, "no file path");
        return 0;
    }
    f = yamd_path_fopen(path, "rb");
    if (!f) {
        im_err(err, err_cap, "cannot open the image file");
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        im_err(err, err_cap, "cannot read the image file");
        return 0;
    }
    size = ftell(f);
    if (size < 0 || (size_t)size > IMG_READ_MAX) {
        fclose(f);
        im_err(err, err_cap, "the image file is too large");
        return 0;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        im_err(err, err_cap, "cannot read the image file");
        return 0;
    }
    buf = (unsigned char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        im_err(err, err_cap, "out of memory");
        return 0;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(buf);
        im_err(err, err_cap, "cannot read the image file");
        return 0;
    }
    buf[size] = 0;
    *data = buf;
    *len = (size_t)size;
    return 1;
}

int yamd_image_write_file(const char *path, const unsigned char *data, size_t len, char *err,
                          size_t err_cap) {
    char dir[1024];
    FILE *f;
    size_t wrote;
    if (!path || !path[0]) {
        im_err(err, err_cap, "no destination path");
        return 0;
    }
    if (yamd_image_path_dirname(path, dir, sizeof dir) && dir[0] && strcmp(dir, ".") != 0 &&
        !im_mkdir_p(dir)) {
        im_err(err, err_cap, "cannot create the image folder");
        return 0;
    }
    f = yamd_path_fopen(path, "wb");
    if (!f) {
        im_err(err, err_cap, "cannot write the image file");
        return 0;
    }
    wrote = len ? fwrite(data, 1, len, f) : 0;
    if (fclose(f) != 0 || wrote != len) {
        im_err(err, err_cap, "cannot write the image file");
        return 0;
    }
    return 1;
}

int yamd_image_markdown_path_from(const char *base_dir, const char *target_path,
                                  const yamd_settings *settings, char *out, size_t cap) {
    char rel[2048], norm[2048], esc[2048];
    int relative = settings ? settings->image_path_relative : 1;
    int dot = settings ? settings->image_path_dot_prefix : 0;

    if (!target_path || !out || cap == 0) return 0;
    if (relative && base_dir && base_dir[0]) {
        char target_norm[2048];
        if (im_normalize(target_path, target_norm, sizeof target_norm) &&
            im_normalize(base_dir, norm, sizeof norm) &&
            yamd_image_path_relative(norm, target_norm, rel, sizeof rel)) {
            if (dot && rel[0] != '/' && strncmp(rel, "../", 3) != 0 && strcmp(rel, ".") != 0 &&
                strncmp(rel, "./", 2) != 0) {
                char dotted[2050];
                snprintf(dotted, sizeof dotted, "./%s", rel);
                do { char *dst_p = rel; size_t mn = strlen(dotted); if (mn >= sizeof rel) mn = sizeof rel - 1; memcpy(dst_p, dotted, mn); dst_p[mn] = '\0'; } while (0);
            }
            if (!yamd_image_url_escape(rel, esc, sizeof esc)) return 0;
            if (strlen(esc) >= cap) return 0;
            snprintf(out, cap, "%s", esc);
            return 1;
        }
    }
    if (!im_normalize(target_path, norm, sizeof norm)) {
        if (strlen(target_path) >= sizeof norm) return 0;
        snprintf(norm, sizeof norm, "%s", target_path);
    }
    if (!yamd_image_url_escape(norm, esc, sizeof esc)) return 0;
    if (strlen(esc) >= cap) return 0;
    snprintf(out, cap, "%s", esc);
    return 1;
}

int yamd_image_markdown_path(const char *doc_path, const char *target_path,
                             const yamd_settings *settings, char *out, size_t cap) {
    char base[1024];
    if (doc_path && doc_path[0] && yamd_image_path_dirname(doc_path, base, sizeof base))
        return yamd_image_markdown_path_from(base, target_path, settings, out, cap);
    return yamd_image_markdown_path_from(NULL, target_path, settings, out, cap);
}

int yamd_image_target_folder(const char *doc_path, const yamd_settings *settings, char *out,
                             size_t cap) {
    const char *folder = settings ? settings->image_folder : "";
    char dir[1024];
    int n;
    if (!out || cap == 0) return 0;
    if (folder && folder[0]) {
        if (yamd_image_path_is_absolute(folder) || !doc_path || !doc_path[0]) {
            n = snprintf(out, cap, "%s", folder);
        } else {
            if (!yamd_image_path_dirname(doc_path, dir, sizeof dir)) dir[0] = '.';
            n = snprintf(out, cap, "%s/%s", dir, folder);
        }
    } else if (doc_path && doc_path[0]) {
        if (!yamd_image_path_dirname(doc_path, dir, sizeof dir)) dir[0] = '.';
        n = snprintf(out, cap, "%s/assets", dir);
    } else {
        n = snprintf(out, cap, "assets");
    }
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

/* ---- typora-root-url (FR-IMG-006) --------------------------------------- */

/* Next line starting at `pos`: line bytes are [pos, *line_end), and the return
 * value is the first byte of the following line (the terminator is skipped). */
static size_t im_line_next(const char *s, size_t len, size_t pos, size_t *line_end) {
    size_t p = pos;
    while (p < len && s[p] != '\n' && s[p] != '\r') p++;
    if (line_end) *line_end = p;
    if (p < len) {
        if (s[p] == '\r') {
            p++;
            if (p < len && s[p] == '\n') p++;
        } else {
            p++;
        }
    }
    return p;
}

static void im_line_trim(const char *s, size_t a, size_t b, size_t *out_a, size_t *out_b) {
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    *out_a = a;
    *out_b = b;
}

static int im_line_is_fence(const char *s, size_t ls, size_t le, const char *mark) {
    size_t a, b, n = strlen(mark);
    im_line_trim(s, ls, le, &a, &b);
    return b - a == n && memcmp(s + a, mark, n) == 0;
}

typedef struct im_fm_info {
    int present;
    size_t body_start; /* first byte after the opening `---` line */
    size_t close_start;
    size_t close_end;  /* after the closing line's terminator */
    int has_key;
    size_t key_line_start, key_line_end;
    size_t key_val_start, key_val_len;
} im_fm_info;

/* Scans the YAML front matter at the start of `s[0,len)` for the root key. An
 * opening fence without a closing fence is not front matter (the Markdown
 * parser treats it as a thematic break), so `present` stays 0. */
static void im_fm_scan(const char *s, size_t len, im_fm_info *fm) {
    static const char k_key[] = "typora-root-url";
    const size_t k_key_len = sizeof k_key - 1;
    size_t le = 0, next, pos, ls;
    int closed = 0;

    memset(fm, 0, sizeof *fm);
    if (!s || len < 3) return;
    next = im_line_next(s, len, 0, &le);
    if (!im_line_is_fence(s, 0, le, "---")) return;
    fm->body_start = next;
    pos = next;
    while (pos < len) {
        ls = pos;
        next = im_line_next(s, len, pos, &le);
        if (im_line_is_fence(s, ls, le, "---") || im_line_is_fence(s, ls, le, "...")) {
            fm->close_start = ls;
            fm->close_end = next;
            closed = 1;
            break;
        }
        if (!fm->has_key && le - ls >= k_key_len) {
            size_t a, b, p;
            im_line_trim(s, ls, le, &a, &b);
            if (b - a > k_key_len && memcmp(s + a, k_key, k_key_len) == 0) {
                p = a + k_key_len;
                while (p < b && (s[p] == ' ' || s[p] == '\t')) p++;
                if (p < b && s[p] == ':') {
                    size_t vs, ve;
                    p++;
                    while (p < b && (s[p] == ' ' || s[p] == '\t')) p++;
                    vs = p;
                    ve = b;
                    if (vs < ve && (s[vs] == '"' || s[vs] == '\'')) {
                        char quote = s[vs++];
                        size_t endq = vs;
                        while (endq < ve && s[endq] != quote) endq++;
                        if (endq < ve) ve = endq;
                    }
                    fm->has_key = 1;
                    fm->key_line_start = ls;
                    fm->key_line_end = next;
                    fm->key_val_start = vs;
                    fm->key_val_len = ve - vs;
                }
            }
        }
        if (next <= pos) break;
        pos = next;
    }
    if (!closed) {
        fm->present = 0;
        fm->has_key = 0;
        return;
    }
    fm->present = 1;
}

int yamd_image_root_url(const char *src, size_t len, char *out, size_t cap) {
    im_fm_info fm;
    if (out && cap) out[0] = '\0';
    if (!out || cap == 0) return 0;
    im_fm_scan(src, len, &fm);
    if (!fm.present || !fm.has_key || fm.key_val_len == 0 || fm.key_val_len >= cap) return 0;
    memcpy(out, src + fm.key_val_start, fm.key_val_len);
    out[fm.key_val_len] = '\0';
    return 1;
}

/* True for a root URL naming the local file system root directly (a drive
 * letter or a UNC prefix). A leading single `/` is treated as document-relative
 * like a site-root path. */
static int im_root_is_absolute(const char *root) {
    if (!root || !root[0]) return 0;
    if (isalpha((unsigned char)root[0]) && root[1] == ':' &&
        (root[2] == '/' || root[2] == '\\' || root[2] == '\0'))
        return 1;
    if ((root[0] == '\\' && root[1] == '\\') || (root[0] == '/' && root[1] == '/')) return 1;
    return 0;
}

int yamd_image_base_dir(const char *doc_path, const char *root_url, char *out, size_t cap) {
    char root[1024], dir[1024], joined[2048], norm[2048];
    const char *rel;
    int n;

    if (!out || cap == 0) return 0;
    out[0] = '\0';
    root[0] = '\0';
    if (root_url) {
        size_t rl;
        snprintf(root, sizeof root, "%s", root_url);
        rl = strlen(root);
        while (rl > 0 && (root[rl - 1] == ' ' || root[rl - 1] == '\t' ||
                          root[rl - 1] == '\r' || root[rl - 1] == '\n'))
            root[--rl] = '\0';
    }
    if (root[0] && im_root_is_absolute(root)) {
        if (im_normalize(root, norm, sizeof norm)) {
            n = snprintf(out, cap, "%s", norm);
            if (n < 0 || (size_t)n >= cap) {
                out[0] = '\0';
                return 0;
            }
            return 1;
        }
    }
    if ((!doc_path || !doc_path[0]) && !root[0]) return 0;
    if (doc_path && doc_path[0]) {
        if (!yamd_image_path_dirname(doc_path, dir, sizeof dir)) snprintf(dir, sizeof dir, ".");
    } else {
        snprintf(dir, sizeof dir, ".");
    }
    if (root[0]) {
        rel = root;
        while (*rel == '/' || *rel == '\\') rel++;
        if (!rel[0]) {
            n = snprintf(joined, sizeof joined, "%s", dir);
        } else {
            n = snprintf(joined, sizeof joined, "%s/%s", dir, rel);
        }
    } else {
        n = snprintf(joined, sizeof joined, "%s", dir);
    }
    if (n < 0 || (size_t)n >= sizeof joined) return 0;
    if (!im_normalize(joined, norm, sizeof norm)) {
        n = snprintf(out, cap, "%s", joined);
    } else {
        n = snprintf(out, cap, "%s", norm);
    }
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

int yamd_image_set_root_url(yamd_doc *doc, const char *value) {
    im_fm_info fm;
    const char *src;
    char val[1024], line[1200], head[1400], brk[4];
    size_t vlen = 0, blen, i, n;
    int ln, ok;

    if (!doc) return 0;
    if (value) {
        while (*value == ' ' || *value == '\t') value++;
        n = strlen(value);
        while (n > 0 && (value[n - 1] == ' ' || value[n - 1] == '\t')) n--;
        if (n >= sizeof val) return 0;
        for (i = 0; i < n; i++) {
            if (value[i] == '\r' || value[i] == '\n') return 0;
            val[i] = value[i];
        }
        val[n] = '\0';
        vlen = n;
    } else {
        val[0] = '\0';
    }
    if (doc->eol == YAMD_EOL_CRLF) snprintf(brk, sizeof brk, "\r\n");
    else if (doc->eol == YAMD_EOL_CR) snprintf(brk, sizeof brk, "\r");
    else snprintf(brk, sizeof brk, "\n");
    blen = strlen(brk);
    src = yamd_doc_text(doc);
    if (doc->len && !src) return 0;
    im_fm_scan(src, doc->len, &fm);

    if (fm.present && fm.has_key) {
        if (vlen > 0 && fm.key_val_len == vlen &&
            memcmp(src + fm.key_val_start, val, vlen) == 0)
            return 0;
        if (vlen == 0) {
            int others = 0;
            size_t p = fm.body_start;
            while (p < fm.close_start) {
                size_t le, nx;
                int is_key_line = (p >= fm.key_line_start && p < fm.key_line_end);
                nx = im_line_next(src, fm.close_start, p, &le);
                if (!is_key_line) {
                    size_t q;
                    for (q = p; q < le; q++)
                        if (src[q] != ' ' && src[q] != '\t' && src[q] != '\r') {
                            others = 1;
                            break;
                        }
                }
                if (nx <= p) break;
                p = nx;
                if (others) break;
            }
            if (!others) {
                size_t end = fm.close_end, p2 = fm.close_end, le2 = 0, nx2;
                if (p2 < doc->len) {
                    int blank = 1;
                    size_t q;
                    nx2 = im_line_next(src, doc->len, p2, &le2);
                    for (q = p2; q < le2; q++)
                        if (src[q] != ' ' && src[q] != '\t' && src[q] != '\r') blank = 0;
                    if (blank && nx2 > p2) end = nx2;
                }
                yamd_doc_begin_transaction(doc);
                ok = yamd_doc_replace(doc, 0, end, NULL, 0);
                yamd_doc_end_transaction(doc);
                return ok;
            }
            yamd_doc_begin_transaction(doc);
            ok = yamd_doc_replace(doc, fm.key_line_start, fm.key_line_end, NULL, 0);
            yamd_doc_end_transaction(doc);
            return ok;
        }
        ln = snprintf(line, sizeof line, "typora-root-url: %s%s", val, brk);
        if (ln < 0 || (size_t)ln >= sizeof line) return 0;
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, fm.key_line_start, fm.key_line_end, line, (size_t)ln);
        yamd_doc_end_transaction(doc);
        return ok;
    }
    if (vlen == 0) return 0;
    ln = snprintf(line, sizeof line, "typora-root-url: %s%s", val, brk);
    if (ln < 0 || (size_t)ln >= sizeof line) return 0;
    if (fm.present) {
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, fm.close_start, fm.close_start, line, (size_t)ln);
        yamd_doc_end_transaction(doc);
        return ok;
    }
    ln = snprintf(head, sizeof head, "---%s%s---%s%s", brk, line, brk, doc->len ? brk : "");
    if (ln < 0 || (size_t)ln >= sizeof head) return 0;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, 0, 0, head, (size_t)ln);
    yamd_doc_end_transaction(doc);
    (void)blen;
    return ok;
}

/* ---- per-document image overrides (FR-IMG-002) -------------------------- */

typedef struct im_fm_block_info {
    int present;
    size_t body_start;
    size_t close_start;
    size_t close_end;
} im_fm_block_info;

/* Finds a closed front matter block at the start of `s` (opening `---` line,
 * closed by `---` or `...`). Unlike im_fm_scan this records only the range. */
static int im_fm_block_scan(const char *s, size_t len, im_fm_block_info *out) {
    size_t le = 0, next, pos, ls;
    int closed = 0;
    memset(out, 0, sizeof *out);
    if (!s || len < 3) return 0;
    next = im_line_next(s, len, 0, &le);
    if (!im_line_is_fence(s, 0, le, "---")) return 0;
    out->body_start = next;
    pos = next;
    while (pos < len) {
        ls = pos;
        next = im_line_next(s, len, pos, &le);
        if (im_line_is_fence(s, ls, le, "---") || im_line_is_fence(s, ls, le, "...")) {
            out->close_start = ls;
            out->close_end = next;
            closed = 1;
            break;
        }
        if (next <= pos) break;
        pos = next;
    }
    if (!closed) {
        memset(out, 0, sizeof *out);
        return 0;
    }
    out->present = 1;
    return 1;
}

/* If [ls,le) is `key : value`, returns the trimmed (and quote-stripped) value
 * range. The whole line is compared after trimming outer whitespace. */
static void im_fm_line_kv(const char *s, size_t ls, size_t le, const char *key, int *is_key,
                          size_t *vs, size_t *vl) {
    size_t a, b, keylen = strlen(key), p, v, e;
    *is_key = 0;
    *vs = *vl = 0;
    im_line_trim(s, ls, le, &a, &b);
    if (b - a <= keylen || memcmp(s + a, key, keylen) != 0) return;
    p = a + keylen;
    while (p < b && (s[p] == ' ' || s[p] == '\t')) p++;
    if (p >= b || s[p] != ':') return;
    p++;
    while (p < b && (s[p] == ' ' || s[p] == '\t')) p++;
    v = p;
    e = b;
    while (e > v && (s[e - 1] == ' ' || s[e - 1] == '\t')) e--;
    if (e - v >= 2 && ((s[v] == '"' && s[e - 1] == '"') ||
                       (s[v] == '\'' && s[e - 1] == '\''))) {
        v++;
        e--;
    }
    *is_key = 1;
    *vs = v;
    *vl = e - v;
}

/* Finds the last occurrence of `key` in the front matter block. Sets *found
 * only when the value fits; returns 1 when the block exists. */
static int im_fm_get_value(const im_fm_block_info *fm, const char *s, const char *key, char *out,
                           size_t cap, int *found) {
    size_t p, le, next;
    *found = 0;
    if (out && cap) out[0] = '\0';
    if (!fm || !fm->present) return 0;
    p = fm->body_start;
    while (p < fm->close_start) {
        int is_key;
        size_t vs, vl;
        next = im_line_next(s, fm->close_start, p, &le);
        im_fm_line_kv(s, p, le, key, &is_key, &vs, &vl);
        if (is_key) {
            if (out && cap && vl >= cap) {
                *found = 0; /* too long: treat as absent rather than truncating */
            } else {
                *found = 1;
                if (out && cap) {
                    memcpy(out, s + vs, vl);
                    out[vl] = '\0';
                }
            }
        }
        if (next <= p) break;
        p = next;
    }
    return 1;
}

int yamd_doc_front_matter_get(const char *src, size_t len, const char *key, char *out,
                              size_t cap) {
    im_fm_block_info fm;
    int found = 0;
    if (out && cap) out[0] = '\0';
    if (!src || !key || !out || cap == 0) return 0;
    if (!im_fm_block_scan(src, len, &fm)) return 0;
    (void)im_fm_get_value(&fm, src, key, out, cap, &found);
    return found;
}

static int im_ci_eq(const char *s, size_t len, const char *lit) {
    size_t n = strlen(lit), i;
    if (len != n) return 0;
    for (i = 0; i < n; i++) {
        unsigned char a = (unsigned char)s[i], b = (unsigned char)lit[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

static int im_parse_bool_word(const char *v, int *out) {
    size_t n = strlen(v);
    if (im_ci_eq(v, n, "true") || im_ci_eq(v, n, "yes") || im_ci_eq(v, n, "on") ||
        im_ci_eq(v, n, "1")) {
        *out = 1;
        return 1;
    }
    if (im_ci_eq(v, n, "false") || im_ci_eq(v, n, "no") || im_ci_eq(v, n, "off") ||
        im_ci_eq(v, n, "0")) {
        *out = 0;
        return 1;
    }
    return 0;
}

int yamd_image_doc_settings_read(const char *src, size_t len, yamd_image_doc_settings *out) {
    im_fm_block_info fm;
    char val[1024];
    int found;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!src || !len || !im_fm_block_scan(src, len, &fm)) return 0;
    im_fm_get_value(&fm, src, "yamd-image-rule", val, sizeof val, &found);
    if (found) {
        if (im_ci_eq(val, strlen(val), "keep")) {
            out->rule_set = 1;
            out->rule = YAMD_IMAGE_KEEP;
        } else if (im_ci_eq(val, strlen(val), "copy")) {
            out->rule_set = 1;
            out->rule = YAMD_IMAGE_COPY;
        } else if (im_ci_eq(val, strlen(val), "upload")) {
            out->rule_set = 1;
            out->rule = YAMD_IMAGE_UPLOAD;
        }
    }
    im_fm_get_value(&fm, src, "typora-copy-images-to", val, sizeof val, &found);
    if (found) {
        out->folder_set = 1;
        snprintf(out->folder, sizeof out->folder, "%s", val);
    }
    im_fm_get_value(&fm, src, "yamd-image-relative-path", val, sizeof val, &found);
    if (found && im_parse_bool_word(val, &out->relative)) out->relative_set = 1;
    im_fm_get_value(&fm, src, "yamd-image-dot-prefix", val, sizeof val, &found);
    if (found && im_parse_bool_word(val, &out->dot_prefix)) out->dot_prefix_set = 1;
    return 1;
}

void yamd_image_effective_settings(const yamd_settings *base, const char *src, size_t len,
                                   yamd_settings *out) {
    yamd_image_doc_settings ov;
    if (!out) return;
    if (!base) {
        yamd_settings_defaults(out);
        return;
    }
    *out = *base;
    if (!src || !len) return;
    yamd_image_doc_settings_read(src, len, &ov);
    if (ov.rule_set) out->image_insert_rule = ov.rule;
    if (ov.folder_set)
        snprintf(out->image_folder, sizeof out->image_folder, "%s", ov.folder);
    if (ov.relative_set) out->image_path_relative = ov.relative ? 1 : 0;
    if (ov.dot_prefix_set) out->image_path_dot_prefix = ov.dot_prefix ? 1 : 0;
}

static int im_line_is_doc_managed(const char *s, size_t ls, size_t le) {
    static const char *const keys[] = {
        "yamd-image-rule", "typora-copy-images-to", "yamd-image-relative-path",
        "yamd-image-dot-prefix"
    };
    size_t i;
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        int is_key;
        size_t vs, vl;
        im_fm_line_kv(s, ls, le, keys[i], &is_key, &vs, &vl);
        if (is_key) return 1;
    }
    return 0;
}

static int im_buf_put(char *buf, size_t cap, size_t *n, const char *s, size_t len) {
    if (*n + len >= cap) return 0;
    memcpy(buf + *n, s, len);
    *n += len;
    buf[*n] = '\0';
    return 1;
}

int yamd_image_set_doc_settings(yamd_doc *doc, const yamd_image_doc_settings *ov) {
    im_fm_block_info fm;
    const char *src;
    char brk[4], clean_folder[1024];
    size_t blen, cap, n = 0, end = 0, flen = 0, p;
    char *buf;
    int close_nl = 0, preserved = 0, new_keys = 0, ok;

    if (!doc || !ov) return -1;
    if (ov->rule_set && (ov->rule < YAMD_IMAGE_KEEP || ov->rule > YAMD_IMAGE_UPLOAD))
        return -1;
    if (ov->folder_set) {
        const char *f = ov->folder;
        size_t a = 0, e;
        while (f[a] == ' ' || f[a] == '\t') a++;
        e = strlen(f);
        while (e > a && (f[e - 1] == ' ' || f[e - 1] == '\t')) e--;
        if (e - a >= sizeof clean_folder) return -1;
        for (; a < e; a++) {
            unsigned char c = (unsigned char)f[a];
            if (c < 0x20 || c == 0x7F) return -1;
            clean_folder[flen++] = (char)c;
        }
        clean_folder[flen] = '\0';
    }
    src = yamd_doc_text(doc);
    if (!src) {
        if (doc->len) return -1;
        src = "";
    }
    if (doc->eol == YAMD_EOL_CRLF) snprintf(brk, sizeof brk, "\r\n");
    else if (doc->eol == YAMD_EOL_CR) snprintf(brk, sizeof brk, "\r");
    else snprintf(brk, sizeof brk, "\n");
    blen = strlen(brk);
    im_fm_block_scan(src ? src : "", doc->len, &fm);
    if (!fm.present && !ov->rule_set && !ov->folder_set && !ov->relative_set &&
        !ov->dot_prefix_set)
        return 0;
    cap = doc->len + 8192;
    buf = (char *)malloc(cap);
    if (!buf) return -1;

    if (!im_buf_put(buf, cap, &n, "---", 3) || !im_buf_put(buf, cap, &n, brk, blen)) goto fail;
    if (fm.present) {
        close_nl = fm.close_end > fm.close_start + 3;
        p = fm.body_start;
        while (p < fm.close_start) {
            size_t le = 0, next = im_line_next(src, fm.close_start, p, &le);
            if (!im_line_is_doc_managed(src, p, le)) {
                if (!im_buf_put(buf, cap, &n, src + p, next - p)) goto fail;
                preserved = 1;
            }
            if (next <= p) break;
            p = next;
        }
        end = fm.close_end;
    }
    if (ov->rule_set) {
        const char *w = ov->rule == YAMD_IMAGE_KEEP ? "yamd-image-rule: keep"
                        : ov->rule == YAMD_IMAGE_UPLOAD ? "yamd-image-rule: upload"
                                                       : "yamd-image-rule: copy";
        if (!im_buf_put(buf, cap, &n, w, strlen(w)) || !im_buf_put(buf, cap, &n, brk, blen))
            goto fail;
        new_keys++;
    }
    if (ov->folder_set) {
        if (flen == 0) {
            if (!im_buf_put(buf, cap, &n, "typora-copy-images-to: \"\"",
                            strlen("typora-copy-images-to: \"\"")) ||
                !im_buf_put(buf, cap, &n, brk, blen))
                goto fail;
        } else {
            if (!im_buf_put(buf, cap, &n, "typora-copy-images-to: ", 23) ||
                !im_buf_put(buf, cap, &n, clean_folder, flen) ||
                !im_buf_put(buf, cap, &n, brk, blen))
                goto fail;
        }
        new_keys++;
    }
    if (ov->relative_set) {
        const char *line = ov->relative ? "yamd-image-relative-path: true"
                                        : "yamd-image-relative-path: false";
        if (!im_buf_put(buf, cap, &n, line, strlen(line)) || !im_buf_put(buf, cap, &n, brk, blen))
            goto fail;
        new_keys++;
    }
    if (ov->dot_prefix_set) {
        const char *line = ov->dot_prefix ? "yamd-image-dot-prefix: true"
                                          : "yamd-image-dot-prefix: false";
        if (!im_buf_put(buf, cap, &n, line, strlen(line)) || !im_buf_put(buf, cap, &n, brk, blen))
            goto fail;
        new_keys++;
    }
    if (fm.present && !preserved && new_keys == 0) {
        size_t rm_end = fm.close_end;
        if (rm_end < doc->len) {
            size_t le = 0, next = im_line_next(src, doc->len, rm_end, &le);
            int blank = 1;
            size_t q;
            for (q = rm_end; q < le; q++)
                if (src[q] != ' ' && src[q] != '\t' && src[q] != '\r') blank = 0;
            if (blank && next > rm_end) rm_end = next;
        }
        free(buf);
        if (rm_end == 0) return 0;
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, 0, rm_end, NULL, 0);
        yamd_doc_end_transaction(doc);
        return ok ? 1 : -1;
    }
    if (!im_buf_put(buf, cap, &n, "---", 3)) goto fail;
    if (!fm.present) {
        if (!im_buf_put(buf, cap, &n, brk, blen)) goto fail;
        if (doc->len && !im_buf_put(buf, cap, &n, brk, blen)) goto fail;
        end = 0;
    } else if (close_nl) {
        if (!im_buf_put(buf, cap, &n, brk, blen)) goto fail;
    }
    if (fm.present && n == end && memcmp(buf, src, n) == 0) {
        free(buf);
        return 0;
    }
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, 0, end, buf, n);
    yamd_doc_end_transaction(doc);
    free(buf);
    return ok ? 1 : -1;
fail:
    free(buf);
    return -1;
}

static int im_path_exists(const char *path) { return yamd_path_exists(path); }

static int im_base_and_ext(const char *path, const char *name_hint, char *base, size_t base_cap,
                           char *ext, size_t ext_cap) {
    const char *name = name_hint && name_hint[0] ? name_hint : "image";
    const char *base_start, *dot;
    size_t blen;
    if (path && path[0]) {
        const char *p;
        for (p = path; *p; p++)
            if (im_is_sep(*p)) name = p + 1;
    }
    /* Only a name that came from a path or hint is used; separators in a hint
     * are stripped so a pasted name cannot escape the destination folder. */
    base_start = name;
    dot = strrchr(base_start, '.');
    if (dot && dot > base_start) {
        size_t n = strlen(dot);
        if (n < ext_cap) {
            size_t i;
            for (i = 0; i < n; i++) ext[i] = (char)tolower((unsigned char)dot[i]);
            ext[n] = '\0';
        } else ext[0] = '\0';
        blen = (size_t)(dot - base_start);
    } else {
        ext[0] = '\0';
        blen = strlen(base_start);
    }
    if (blen == 0) {
        base_start = "image";
        blen = 5;
    }
    if (blen >= base_cap) blen = base_cap - 1;
    memcpy(base, base_start, blen);
    base[blen] = '\0';
    return 1;
}

int yamd_image_prepare_with_base(const char *doc_path, const char *base_dir,
                                 const char *source_path, const unsigned char *data, size_t len,
                                 const char *name_hint, const yamd_settings *settings,
                                 yamd_image_prepared *out, char *err, size_t err_cap) {
    unsigned char *owned = NULL;
    const unsigned char *bytes = data;
    size_t bytes_len = len;
    char ext[16], base[256], name_ext[16], folder[1024];
    int rule = settings ? settings->image_insert_rule : YAMD_IMAGE_COPY;
    int i;

    if (!out || !settings) {
        im_err(err, err_cap, "missing image settings");
        return 0;
    }
    memset(out, 0, sizeof *out);
    if (!source_path && !data) {
        im_err(err, err_cap, "no picture to insert");
        return 0;
    }
    if (source_path) {
        if (!yamd_image_read_file(source_path, &owned, &bytes_len, err, err_cap)) return 0;
        bytes = owned;
    }
    if (!yamd_image_format_ext(bytes, bytes_len, ext, sizeof ext)) {
        /* Keep a known extension from the source/base name for formats whose
         * signature is weak (TGA) or whose file is damaged; otherwise refuse. */
        char hint_ext[16];
        const char *check = source_path ? source_path : name_hint;
        if (check && yamd_image_path_is_image(check)) {
            const char *dot = strrchr(check, '.');
            snprintf(hint_ext, sizeof hint_ext, "%s", dot ? dot : ".png");
            for (i = 0; hint_ext[i]; i++)
                if (hint_ext[i] >= 'A' && hint_ext[i] <= 'Z') hint_ext[i] = (char)(hint_ext[i] - 'A' + 'a');
            snprintf(ext, sizeof ext, "%s", hint_ext);
        } else {
            free(owned);
            im_err(err, err_cap, "unsupported image format");
            return 0;
        }
    }
    im_base_and_ext(source_path, name_hint, base, sizeof base, name_ext, sizeof name_ext);
    if (name_ext[0] && yamd_image_path_is_image(name_ext)) {
        /* Preserve a recognized extension from the file name (.jpeg stays
         * .jpeg, an uppercase .PNG is normalized to lower case). */
        snprintf(ext, sizeof ext, "%s", name_ext);
    }
    if (!ext[0]) snprintf(ext, sizeof ext, ".png");

    if (source_path && (rule == YAMD_IMAGE_KEEP || rule == YAMD_IMAGE_UPLOAD)) {
        /* Keep links in place; upload passes the original file to the command
         * instead of making a copy that would then be orphaned. */
        snprintf(out->path, sizeof out->path, "%s", source_path);
    } else {
        char candidate[1400];
        int n;
        if (!yamd_image_target_folder(doc_path, settings, folder, sizeof folder)) {
            free(owned);
            im_err(err, err_cap, "the image folder path is too long");
            return 0;
        }
        if (!im_mkdir_p(folder)) {
            free(owned);
            im_err(err, err_cap, "cannot create the image folder");
            return 0;
        }
        snprintf(candidate, sizeof candidate, "%s/%s%s", folder, base, ext);
        n = 1;
        while (im_path_exists(candidate) &&
               !(source_path && yamd_image_path_equal(candidate, source_path))) {
            snprintf(candidate, sizeof candidate, "%s/%s-%d%s", folder, base, n, ext);
            n++;
        }
        do { char *dst_p = out->path; size_t mn = strlen(candidate); if (mn >= sizeof out->path) mn = sizeof out->path - 1; memcpy(dst_p, candidate, mn); dst_p[mn] = '\0'; } while (0);
        if (source_path && yamd_image_path_equal(out->path, source_path)) {
            /* Inserting a file already in the destination folder: link it. */
        } else {
            if (!yamd_image_write_file(out->path, bytes, bytes_len, err, err_cap)) {
                free(owned);
                return 0;
            }
        }
    }
    free(owned);
    /* Alt text is the base name stem of the stored/source file. */
    {
        char alt_base[256], alt_ext[16];
        im_base_and_ext(out->path, NULL, alt_base, sizeof alt_base, alt_ext, sizeof alt_ext);
        snprintf(out->alt, sizeof out->alt, "%s", alt_base);
    }
    if (base_dir && base_dir[0]) {
        if (!yamd_image_markdown_path_from(base_dir, out->path, settings, out->md_path,
                                           sizeof out->md_path))
            snprintf(out->md_path, sizeof out->md_path, "%s", out->path);
    } else if (yamd_image_path_is_absolute(out->path) || doc_path) {
        if (!yamd_image_markdown_path(doc_path, out->path, settings, out->md_path,
                                      sizeof out->md_path)) {
            snprintf(out->md_path, sizeof out->md_path, "%s", out->path);
        }
    } else {
        snprintf(out->md_path, sizeof out->md_path, "%s", out->path);
    }
    return 1;
}

int yamd_image_prepare(const char *doc_path, const char *source_path, const unsigned char *data,
                       size_t len, const char *name_hint, const yamd_settings *settings,
                       yamd_image_prepared *out, char *err, size_t err_cap) {
    return yamd_image_prepare_with_base(doc_path, NULL, source_path, data, len, name_hint,
                                        settings, out, err, err_cap);
}

/* ---- document reference collection and rewrite --------------------------- */

static void im_refs_push(yamd_image_refs *refs, const yamd_image_ref *item) {
    yamd_image_ref *grown = (yamd_image_ref *)realloc(
        refs->items, (size_t)(refs->count + 1) * sizeof *grown);
    if (!grown) return;
    refs->items = grown;
    refs->items[refs->count++] = *item;
}

static int im_html_tag_slice(const yamd_md_node *node, const char *src, size_t len,
                             const char **tag, size_t *tag_len) {
    if (node->literal && node->literal_len) {
        *tag = node->literal;
        *tag_len = node->literal_len;
        return 1;
    }
    if (src && node->start < len && node->end <= len && node->end > node->start) {
        *tag = src + node->start;
        *tag_len = node->end - node->start;
        return 1;
    }
    return 0;
}

/* Finds the inline destination range of a Markdown image node
 * (`![alt](dest "title")`). Returns 1 with offsets, 0 for a reference image. */
static int im_md_dest_range(const char *src, const yamd_md_node *node, size_t *ds, size_t *de) {
    size_t i = node->start, end = node->end;
    int depth = 0;
    if (!src || i >= end) return 0;
    /* Skip the opening `![` and its balanced label brackets. */
    if (i + 1 < end && src[i] == '!' && src[i + 1] == '[') i += 2;
    else return 0;
    for (; i < end; i++) {
        if (src[i] == '\\' && i + 1 < end) {
            i++;
            continue;
        }
        if (src[i] == '[') depth++;
        else if (src[i] == ']') {
            if (depth == 0) break;
            depth--;
        }
    }
    if (i + 1 >= end || src[i] != ']' || src[i + 1] != '(') return 0;
    i += 2;
    while (i < end && (src[i] == ' ' || src[i] == '\t' || src[i] == '\r' || src[i] == '\n')) i++;
    if (i < end && src[i] == '<') {
        i++;
        *ds = i;
        while (i < end && src[i] != '>') i++;
        if (i >= end) return 0;
        *de = i;
        return 1;
    }
    *ds = i;
    {
        int parens = 0;
        while (i < end) {
            if (src[i] == '\\' && i + 1 < end) {
                i += 2;
                continue;
            }
            if (src[i] == '(') parens++;
            else if (src[i] == ')') {
                if (parens == 0) break;
                parens--;
            } else if ((src[i] == ' ' || src[i] == '\t' || src[i] == '\r' || src[i] == '\n') &&
                       parens == 0) {
                break;
            }
            i++;
        }
    }
    *de = i;
    return *de > *ds;
}

static void im_collect_walk(const char *doc_dir, const char *src, size_t len,
                            const yamd_md_node *node, yamd_image_refs *refs) {
    const yamd_md_node *child;
    for (child = node ? node->first_child : NULL; child; child = child->next)
        im_collect_walk(doc_dir, src, len, child, refs);
    if (!node) return;
    if (node->type == YAMD_MD_IMAGE) {
        size_t ds = 0, de = 0;
        if (!im_md_dest_range(src, node, &ds, &de)) return;
        {
            yamd_image_ref item;
            char decoded[1024];
            memset(&item, 0, sizeof item);
            item.start = ds;
            item.end = de;
            if (de - ds >= sizeof item.url) return;
            memcpy(item.url, src + ds, de - ds);
            item.url[de - ds] = '\0';
            if (im_ci_prefix(item.url, strlen(item.url), "http://") ||
                im_ci_prefix(item.url, strlen(item.url), "https://")) {
                item.is_remote = 1;
                im_refs_push(refs, &item);
                return;
            }
            item.absolute = yamd_image_path_is_absolute(item.url);
            item.dot_prefix = item.url[0] == '.' && (item.url[1] == '/' || item.url[1] == '\\');
            if (!yamd_image_url_unescape(item.url, strlen(item.url), decoded, sizeof decoded))
                return;
            {
                char unesc[1024];
                size_t k = 0;
                for (size_t j = 0; decoded[j] && k + 1 < sizeof unesc; j++) {
                    if (decoded[j] == '\\' && decoded[j + 1]) j++;
                    unesc[k++] = decoded[j];
                }
                unesc[k] = '\0';
                if (yamd_image_path_is_absolute(unesc)) {
                    if (!im_normalize(unesc, item.path, sizeof item.path)) return;
                } else if (doc_dir && doc_dir[0]) {
                    char joined[2048];
                    snprintf(joined, sizeof joined, "%s/%s", doc_dir, unesc);
                    if (!im_normalize(joined, item.path, sizeof item.path)) return;
                } else {
                    if (!im_normalize(unesc, item.path, sizeof item.path)) return;
                }
            }
            im_refs_push(refs, &item);
        }
    } else if (node->type == YAMD_MD_HTML_INLINE || node->type == YAMD_MD_HTML_BLOCK) {
        const char *tag = NULL;
        size_t tag_len = 0, tag_base = node->start;
        yamd_img_tag parsed;
        if (node->type == YAMD_MD_HTML_BLOCK) {
            size_t ts = 0, te = 0;
            if (!yamd_img_tag_block_range(src, node->start, node->end, &ts, &te)) return;
            tag = src + ts;
            tag_len = te - ts;
            tag_base = ts;
        } else if (!im_html_tag_slice(node, src, len, &tag, &tag_len)) {
            return;
        }
        if (!yamd_img_tag_parse(tag, tag_len, &parsed)) return;
        {
            yamd_image_ref item;
            char decoded[1024];
            memset(&item, 0, sizeof item);
            item.start = tag_base + parsed.src_start;
            item.end = item.start + parsed.src_len;
            if (parsed.src_len >= sizeof item.url || item.end > len) return;
            memcpy(item.url, tag + parsed.src_start, parsed.src_len);
            item.url[parsed.src_len] = '\0';
            if (im_ci_prefix(tag + parsed.src_start, parsed.src_len, "http://") ||
                im_ci_prefix(tag + parsed.src_start, parsed.src_len, "https://")) {
                item.is_remote = 1;
                im_refs_push(refs, &item);
                return;
            }
            item.absolute = yamd_image_path_is_absolute(item.url);
            item.dot_prefix = item.url[0] == '.' && (item.url[1] == '/' || item.url[1] == '\\');
            if (!yamd_image_url_unescape(tag + parsed.src_start, parsed.src_len, decoded,
                                         sizeof decoded))
                return;
            if (yamd_image_path_is_absolute(decoded)) {
                if (!im_normalize(decoded, item.path, sizeof item.path)) return;
            } else if (doc_dir && doc_dir[0]) {
                char joined[2048];
                snprintf(joined, sizeof joined, "%s/%s", doc_dir, decoded);
                if (!im_normalize(joined, item.path, sizeof item.path)) return;
            } else {
                if (!im_normalize(decoded, item.path, sizeof item.path)) return;
            }
            im_refs_push(refs, &item);
        }
    }
}

int yamd_image_collect_refs(const char *doc_dir, const char *src, size_t len,
                            yamd_image_refs *out) {
    yamd_md_options options;
    yamd_md_document *md;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!src) return 0;
    yamd_md_options_typora(&options);
    md = yamd_md_parse(src, len, &options);
    if (!md) return 0;
    im_collect_walk(doc_dir ? doc_dir : "", src, len, yamd_md_root(md), out);
    yamd_md_free(md);
    return 1;
}

void yamd_image_refs_free(yamd_image_refs *refs) {
    if (!refs) return;
    free(refs->items);
    refs->items = NULL;
    refs->count = 0;
}

int yamd_image_resize_in_doc(struct yamd_doc *doc, size_t src_start, size_t src_end, int width,
                             int height) {
    yamd_md_options options;
    yamd_md_document *md;
    const char *src;
    size_t len = 0;
    yamd_md_node *found = NULL;
    char *replacement = NULL;
    size_t rlen = 0;
    int ok = 0;

    if (!doc || width <= 0 || height <= 0 || src_end <= src_start) return 0;
    src = yamd_doc_text(doc);
    yamd_md_options_typora(&options);
    md = yamd_md_parse(src, doc->len, &options);
    if (!md) return 0;
    src = yamd_md_source(md, &len);
    {
        /* Find the inline image node whose source range is exactly this span. */
        yamd_md_node *stack[256];
        int sp = 0;
        yamd_md_node *root = yamd_md_root(md);
        if (root) stack[sp++] = root;
        while (sp > 0 && !found) {
            yamd_md_node *n = stack[--sp];
            yamd_md_node *c;
            if (n->type == YAMD_MD_IMAGE && n->start == src_start && n->end == src_end) {
                found = n;
                break;
            }
            if (n->type == YAMD_MD_HTML_INLINE && n->start == src_start && n->end == src_end) {
                const char *tag = n->literal && n->literal_len ? n->literal : src + n->start;
                size_t tag_len = n->literal && n->literal_len ? n->literal_len
                                                               : n->end - n->start;
                yamd_img_tag parsed;
                if (yamd_img_tag_parse(tag, tag_len, &parsed)) {
                    found = n;
                    break;
                }
            }
            if (n->type == YAMD_MD_HTML_BLOCK) {
                size_t ts = 0, te = 0;
                if (yamd_img_tag_block_range(src, n->start, n->end, &ts, &te) && ts == src_start &&
                    te == src_end) {
                    found = n;
                    break;
                }
            }
            for (c = n->last_child; c && sp < 250; c = c->prev) stack[sp++] = c;
        }
    }
    if (found) {
        if (found->type == YAMD_MD_HTML_INLINE || found->type == YAMD_MD_HTML_BLOCK) {
            const char *tag;
            size_t tag_len;
            if (found->type == YAMD_MD_HTML_BLOCK) {
                size_t ts = 0, te = 0;
                if (!yamd_img_tag_block_range(src, found->start, found->end, &ts, &te)) {
                    yamd_md_free(md);
                    return 0;
                }
                tag = src + ts;
                tag_len = te - ts;
            } else {
                tag = found->literal && found->literal_len ? found->literal : src + found->start;
                tag_len = found->literal && found->literal_len ? found->literal_len
                                                               : found->end - found->start;
            }
            replacement = yamd_img_tag_scale(tag, tag_len, width, height, &rlen);
        } else {
            const char *url = found->url ? found->url : "";
            const char *altp = "";
            size_t alt_len = 0;
            if (src_start + 2 <= src_end) {
                size_t i = src_start + 2;
                while (i < src_end && src[i] != ']') i++;
                altp = src + src_start + 2;
                alt_len = i - (src_start + 2);
            }
            replacement = yamd_img_tag_build(url, strlen(url), altp, alt_len, width, height,
                                             &rlen);
        }
    }
    if (replacement) {
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, src_start, src_end, replacement, rlen);
        yamd_doc_end_transaction(doc);
        free(replacement);
    }
    yamd_md_free(md);
    return ok;
}


/* ---- move or copy all images (FR-IMG-007) -------------------------------- */

typedef struct im_reloc_src {
    char old_path[1024]; /* local path, or the remote URL */
    char new_path[1024];
    int state; /* 0 unresolved, 1 copied, 2 moved, 3 missing, 4 already in folder, 5 downloaded */
    int remote;
} im_reloc_src;

static int im_dir_equal(const char *a, const char *b) {
    char na[2048], nb[2048];
    if (!im_normalize(a, na, sizeof na) || !im_normalize(b, nb, sizeof nb)) return 0;
#if defined(_WIN32)
    return _stricmp(na, nb) == 0;
#else
    return strcmp(na, nb) == 0;
#endif
}

/* File-name stem for a downloaded remote image, taken from the last path
 * segment of the URL (query/fragment stripped, percent-decoded, characters
 * outside letters/digits/'-'/'_' collapsed to '_'). Empty or unusable names
 * become "image". The extension is chosen separately from the bytes. */
static void im_remote_basename(const char *url, char *out, size_t cap) {
    const char *p, *path, *end, *last = NULL, *seg;
    size_t i, n = 0, seg_len = 0;
    char raw[256];

    if (!out || cap == 0) return;
    out[0] = '\0';
    p = strstr(url ? url : "", "://");
    p = p ? p + 3 : (url ? url : "");
    path = strchr(p, '/');
    if (!path) {
        snprintf(out, cap, "image");
        return;
    }
    end = strpbrk(path, "?#");
    if (!end) end = path + strlen(path);
    for (i = 0; path + i < end; i++)
        if (path[i] == '/') last = path + i;
    seg = last ? last + 1 : path;
    seg_len = (size_t)(end - seg);
    if (seg_len == 0 || seg_len >= sizeof raw) {
        snprintf(out, cap, "image");
        return;
    }
    if (!yamd_image_url_unescape(seg, seg_len, raw, sizeof raw)) {
        memcpy(raw, seg, seg_len);
        raw[seg_len] = '\0';
    }
    {
        char *dot = strrchr(raw, '.');
        if (dot && dot > raw) *dot = '\0';
    }
    for (i = 0; raw[i] && n + 1 < cap; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (isalnum(c) || c == '-' || c == '_') {
            out[n++] = (char)c;
        } else if (n == 0 || out[n - 1] != '_') {
            out[n++] = '_';
        }
    }
    while (n > 0 && out[n - 1] == '_') n--;
    if (n == 0)
        snprintf(out, cap, "image");
    else
        out[n] = '\0';
}

int yamd_image_relocate_all_ex(yamd_doc *doc, const char *doc_path, const char *base_dir,
                               const char *target_dir, int move, const yamd_settings *settings,
                               yamd_image_fetch_fn fetch, void *fetch_user,
                               yamd_image_reloc_report *report, char *err, size_t err_cap) {
    yamd_settings defaults;
    yamd_image_refs refs;
    im_reloc_src *srcs = NULL;
    char doc_dir[1024], use_base[1200];
    char (*dests)[2048] = NULL;
    size_t *rstart = NULL, *rend = NULL;
    int *order = NULL;
    int src_count = 0, i, j, repl_count = 0, ok = 1;

    if (err && err_cap) err[0] = '\0';
    if (report) memset(report, 0, sizeof *report);
    if (!doc) {
        im_err(err, err_cap, "no document");
        return 0;
    }
    if (!settings) {
        yamd_settings_defaults(&defaults);
        settings = &defaults;
    }
    if (!target_dir || !target_dir[0]) {
        im_err(err, err_cap, "no target folder");
        return 0;
    }
    if (doc_path && doc_path[0]) {
        if (!yamd_image_path_dirname(doc_path, doc_dir, sizeof doc_dir))
            snprintf(doc_dir, sizeof doc_dir, ".");
    } else {
        snprintf(doc_dir, sizeof doc_dir, ".");
    }
    if (base_dir && base_dir[0])
        snprintf(use_base, sizeof use_base, "%s", base_dir);
    else
        snprintf(use_base, sizeof use_base, "%s", doc_dir);

    if (!yamd_image_collect_refs(use_base, yamd_doc_text(doc), doc->len, &refs)) {
        im_err(err, err_cap, "cannot read the document images");
        return 0;
    }
    if (refs.count > 0) {
        srcs = (im_reloc_src *)calloc((size_t)refs.count, sizeof *srcs);
        dests = calloc((size_t)refs.count, 2048);
        rstart = (size_t *)calloc((size_t)refs.count, sizeof *rstart);
        rend = (size_t *)calloc((size_t)refs.count, sizeof *rend);
        order = (int *)calloc((size_t)refs.count, sizeof *order);
        if (!srcs || !dests || !rstart || !rend || !order) {
            im_err(err, err_cap, "out of memory");
            ok = 0;
            goto done;
        }
    }

    /* Unique local files first. */
    for (i = 0; i < refs.count; i++) {
        const yamd_image_ref *ref = &refs.items[i];
        int found = -1;
        if (ref->is_remote || !ref->path[0]) continue;
        for (j = 0; j < src_count; j++)
            if (!srcs[j].remote && yamd_image_path_equal(srcs[j].old_path, ref->path)) {
                found = j;
                break;
            }
        if (found >= 0) continue;
        if (src_count >= refs.count) break;
        snprintf(srcs[src_count].old_path, sizeof srcs[src_count].old_path, "%s", ref->path);
        srcs[src_count].state = 0;
        srcs[src_count].remote = 0;
        src_count++;
    }
    /* Unique remote URLs are collected only when remote downloads are on. */
    if (settings->remote_images) {
        for (i = 0; i < refs.count; i++) {
            const yamd_image_ref *ref = &refs.items[i];
            int found = -1;
            if (!ref->is_remote) continue;
            for (j = 0; j < src_count; j++)
                if (srcs[j].remote && strcmp(srcs[j].old_path, ref->url) == 0) {
                    found = j;
                    break;
                }
            if (found >= 0) continue;
            if (src_count >= refs.count) break;
            snprintf(srcs[src_count].old_path, sizeof srcs[src_count].old_path, "%s", ref->url);
            srcs[src_count].state = 0;
            srcs[src_count].remote = 1;
            src_count++;
        }
    }

    if (src_count > 0 && !im_mkdir_p(target_dir)) {
        im_err(err, err_cap, "cannot create the image folder");
        ok = 0;
        goto done;
    }

    for (i = 0; i < src_count; i++) {
        im_reloc_src *src = &srcs[i];
        char sdir[1024], base[256], ext[16], candidate[1400];
        int n;
        if (src->remote) continue;
        if (!im_path_exists(src->old_path)) {
            src->state = 3;
            if (report) report->skipped++;
            continue;
        }
        if (!yamd_image_path_dirname(src->old_path, sdir, sizeof sdir))
            snprintf(sdir, sizeof sdir, ".");
        if (im_dir_equal(sdir, target_dir)) {
            src->state = 4;
            snprintf(src->new_path, sizeof src->new_path, "%s", src->old_path);
            continue;
        }
        im_base_and_ext(src->old_path, NULL, base, sizeof base, ext, sizeof ext);
        n = snprintf(candidate, sizeof candidate, "%s/%s%s", target_dir, base, ext);
        if (n < 0 || (size_t)n >= sizeof candidate) {
            im_err(err, err_cap, "the image destination path is too long");
            ok = 0;
            goto done;
        }
        {
            int suffix = 1;
            while (im_path_exists(candidate) &&
                   !yamd_image_path_equal(candidate, src->old_path)) {
                n = snprintf(candidate, sizeof candidate, "%s/%s-%d%s", target_dir, base,
                             suffix, ext);
                if (n < 0 || (size_t)n >= sizeof candidate) {
                    im_err(err, err_cap, "the image destination path is too long");
                    ok = 0;
                    goto done;
                }
                suffix++;
            }
        }
        {
            unsigned char *bytes = NULL;
            size_t blen = 0;
            if (!yamd_image_read_file(src->old_path, &bytes, &blen, err, err_cap)) {
                ok = 0;
                goto done;
            }
            if (!yamd_image_write_file(candidate, bytes, blen, err, err_cap)) {
                free(bytes);
                ok = 0;
                goto done;
            }
            free(bytes);
        }
        if (move) {
            if (yamd_path_remove(src->old_path) != 0) {
                im_err(err, err_cap, "cannot remove the original image");
                ok = 0;
                goto done;
            }
            src->state = 2;
            if (report) report->moved++;
        } else {
            src->state = 1;
            if (report) report->copied++;
        }
        do { char *dst_p = src->new_path; size_t mn = strlen(candidate); if (mn >= sizeof src->new_path) mn = sizeof src->new_path - 1; memcpy(dst_p, candidate, mn); dst_p[mn] = '\0'; } while (0);
    }

    /* Remote images: fetch once per unique URL and save the raw bytes under a
     * local name whose extension comes from the sniffed format. */
    for (i = 0; i < src_count; i++) {
        im_reloc_src *src = &srcs[i];
        unsigned char *bytes = NULL;
        size_t blen = 0;
        char base[256], ext[16], candidate[1400];
        int n;
        if (!src->remote) continue;
        if (yamd_image_fetch_bytes(src->old_path, fetch, fetch_user, &bytes, &blen) != 0 ||
            !bytes) {
            free(bytes);
            if (report) report->failed++;
            continue;
        }
        if (!yamd_image_format_ext(bytes, blen, ext, sizeof ext)) {
            free(bytes);
            if (report) report->failed++;
            continue;
        }
        im_remote_basename(src->old_path, base, sizeof base);
        n = snprintf(candidate, sizeof candidate, "%s/%s%s", target_dir, base, ext);
        if (n < 0 || (size_t)n >= sizeof candidate) {
            free(bytes);
            im_err(err, err_cap, "the image destination path is too long");
            ok = 0;
            goto done;
        }
        {
            int suffix = 1;
            while (im_path_exists(candidate)) {
                n = snprintf(candidate, sizeof candidate, "%s/%s-%d%s", target_dir, base,
                             suffix, ext);
                if (n < 0 || (size_t)n >= sizeof candidate) {
                    free(bytes);
                    im_err(err, err_cap, "the image destination path is too long");
                    ok = 0;
                    goto done;
                }
                suffix++;
            }
        }
        if (!yamd_image_write_file(candidate, bytes, blen, err, err_cap)) {
            free(bytes);
            ok = 0;
            goto done;
        }
        free(bytes);
        do { char *dst_p = src->new_path; size_t mn = strlen(candidate); if (mn >= sizeof src->new_path) mn = sizeof src->new_path - 1; memcpy(dst_p, candidate, mn); dst_p[mn] = '\0'; } while (0);
        src->state = 5;
        if (report) report->downloaded++;
    }

    for (i = 0; i < refs.count; i++) {
        const yamd_image_ref *ref = &refs.items[i];
        int found = -1;
        if (ref->is_remote) {
            if (!settings->remote_images) continue;
            for (j = 0; j < src_count; j++)
                if (srcs[j].remote && strcmp(srcs[j].old_path, ref->url) == 0) {
                    found = j;
                    break;
                }
            if (found < 0 || srcs[found].state != 5) continue;
        } else {
            if (!ref->path[0]) continue;
            for (j = 0; j < src_count; j++)
                if (!srcs[j].remote && yamd_image_path_equal(srcs[j].old_path, ref->path)) {
                    found = j;
                    break;
                }
            if (found < 0 || srcs[found].state == 3) continue;
        }
        if (!yamd_image_markdown_path_from(use_base, srcs[found].new_path, settings,
                                           dests[repl_count], sizeof dests[repl_count]))
            continue;
        if (strcmp(dests[repl_count], ref->url) == 0) continue;
        rstart[repl_count] = ref->start;
        rend[repl_count] = ref->end;
        repl_count++;
    }
    if (repl_count > 0) {
        for (i = 0; i < repl_count; i++) order[i] = i;
        for (i = 1; i < repl_count; i++) {
            int key = order[i];
            j = i - 1;
            while (j >= 0 && rstart[order[j]] < rstart[key]) {
                order[j + 1] = order[j];
                j--;
            }
            order[j + 1] = key;
        }
        yamd_doc_begin_transaction(doc);
        for (i = 0; i < repl_count; i++) {
            int k = order[i];
            if (!yamd_doc_replace(doc, rstart[k], rend[k], dests[k], strlen(dests[k]))) {
                ok = 0;
                break;
            }
        }
        yamd_doc_end_transaction(doc);
        if (ok && report) report->rewritten = repl_count;
    }
done:
    free(srcs);
    free(dests);
    free(rstart);
    free(rend);
    free(order);
    yamd_image_refs_free(&refs);
    return ok;
}

int yamd_image_relocate_all(yamd_doc *doc, const char *doc_path, const char *base_dir,
                            const char *target_dir, int move, const yamd_settings *settings,
                            yamd_image_reloc_report *report, char *err, size_t err_cap) {
    return yamd_image_relocate_all_ex(doc, doc_path, base_dir, target_dir, move, settings, NULL,
                                      NULL, report, err, err_cap);
}
