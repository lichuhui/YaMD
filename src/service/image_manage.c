#include "service/image_manage.h"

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
    if (err && cap) snprintf(err, cap, "%s", msg);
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
    for (i = 0; i <= len; i++) buf[i] = im_is_sep(in[i]) ? '/' : in[i];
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
    while (fpos < strlen(f)) {
        size_t s;
        while (fpos < strlen(f) && f[fpos] == '/') fpos++;
        if (fpos >= strlen(f)) break;
        s = fpos;
        while (fpos < strlen(f) && f[fpos] != '/') fpos++;
        fp[fc] = f + s;
        fl[fc++] = fpos - s;
    }
    while (tpos < strlen(t)) {
        size_t s;
        while (tpos < strlen(t) && t[tpos] == '/') tpos++;
        if (tpos >= strlen(t)) break;
        s = tpos;
        while (tpos < strlen(t) && t[tpos] != '/') tpos++;
        tp[tc] = t + s;
        tl[tc++] = tpos - s;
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
    if (_mkdir(path) == 0) return 1;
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
    f = fopen(path, "rb");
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
    f = fopen(path, "wb");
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

int yamd_image_markdown_path(const char *doc_path, const char *target_path,
                             const yamd_settings *settings, char *out, size_t cap) {
    char doc_dir[1024], rel[2048], norm[2048], esc[2048];
    int relative = settings ? settings->image_path_relative : 1;
    int dot = settings ? settings->image_path_dot_prefix : 0;

    if (!target_path || !out || cap == 0) return 0;
    if (relative && doc_path && doc_path[0]) {
        char target_norm[2048];
        if (yamd_image_path_dirname(doc_path, doc_dir, sizeof doc_dir) &&
            im_normalize(target_path, target_norm, sizeof target_norm) &&
            im_normalize(doc_dir, norm, sizeof norm) &&
            yamd_image_path_relative(norm, target_norm, rel, sizeof rel)) {
            if (dot && rel[0] != '/' && strncmp(rel, "../", 3) != 0 && strcmp(rel, ".") != 0 &&
                strncmp(rel, "./", 2) != 0) {
                char dotted[2050];
                snprintf(dotted, sizeof dotted, "./%s", rel);
                snprintf(rel, sizeof rel, "%s", dotted);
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

static int im_path_exists(const char *path) {
#if defined(_WIN32)
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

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

int yamd_image_prepare(const char *doc_path, const char *source_path, const unsigned char *data,
                       size_t len, const char *name_hint, const yamd_settings *settings,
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
        if (settings->image_folder[0]) {
            if (yamd_image_path_is_absolute(settings->image_folder) ||
                !doc_path || !doc_path[0]) {
                snprintf(folder, sizeof folder, "%s", settings->image_folder);
            } else {
                char dd[1024];
                if (!yamd_image_path_dirname(doc_path, dd, sizeof dd)) dd[0] = '.';
                snprintf(folder, sizeof folder, "%s/%s", dd, settings->image_folder);
            }
        } else if (doc_path && doc_path[0]) {
            char dd[1024];
            if (!yamd_image_path_dirname(doc_path, dd, sizeof dd)) dd[0] = '.';
            snprintf(folder, sizeof folder, "%s/assets", dd);
        } else {
            snprintf(folder, sizeof folder, "assets");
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
        snprintf(out->path, sizeof out->path, "%s", candidate);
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
    if (yamd_image_path_is_absolute(out->path) || doc_path) {
        if (!yamd_image_markdown_path(doc_path, out->path, settings, out->md_path,
                                      sizeof out->md_path)) {
            snprintf(out->md_path, sizeof out->md_path, "%s", out->path);
        }
    } else {
        snprintf(out->md_path, sizeof out->md_path, "%s", out->path);
    }
    return 1;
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
