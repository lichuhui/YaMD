#include "service/image.h"
#include "support/path.h"

#include "core/png.h"
#include "service/image_avif.h"
#include "service/image_jpeg.h"
#include "service/image_stb.h"
#include "service/image_svg.h"
#include "service/image_webp.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <windows.h>
#  include <winhttp.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

/* A remote picture larger than this is refused before it reaches memory or the
 * cache: a badge is a few kilobytes, a photograph is not what this path is for
 * yet, and an endless response must not exhaust the process. */
#define IMAGE_MAX_FETCH ((size_t)4 * 1024 * 1024)
/* An image can be damaged or simply not the format we can decode; the cap on
 * the local file keeps an accidentally huge path from being read entirely. */
#define IMAGE_MAX_LOCAL ((size_t)32 * 1024 * 1024)

typedef struct image_entry {
    char *src;
    size_t src_len;
    int resolved;
    int ok;
    unsigned char *bytes;
    size_t bytes_len;
    yamd_image *pixels;
    double width, height;
    struct image_entry *next;
} image_entry;

struct yamd_image_cache {
    char *base_dir;
    char *cache_dir;
    int allow_remote;
    yamd_image_fetch_fn fetch;
    void *fetch_user;
    image_entry *entries;
    int fetches;
    int cache_hits;
    int failures;
    char *last_url;
};

static char *image_dup(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static int image_ci_prefix(const char *s, size_t len, const char *prefix) {
    size_t i, n = strlen(prefix);
    if (len < n) return 0;
    for (i = 0; i < n; i++)
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) return 0;
    return 1;
}

static int image_is_remote(const char *s, size_t len) {
    return image_ci_prefix(s, len, "http://") || image_ci_prefix(s, len, "https://");
}

/* ---- the cache directory ---- */

static void image_default_dir(char *out, size_t cap) {
#if defined(_WIN32)
    const char *base = getenv("LOCALAPPDATA");
    if (!base || !base[0]) base = getenv("TEMP");
    if (!base || !base[0]) base = ".";
    snprintf(out, cap, "%s/YaMD/cache/images", base);
#else
    const char *base = getenv("XDG_CACHE_HOME");
    if (base && base[0]) {
        snprintf(out, cap, "%s/yamd/images", base);
    } else {
        const char *home = getenv("HOME");
        if (!home || !home[0]) home = ".";
        snprintf(out, cap, "%s/.cache/yamd/images", home);
    }
#endif
}

static int image_mkdir_one(const char *path) {
#if defined(_WIN32)
    if (yamd_path_mkdir(path) == 0) return 1;
#else
    if (mkdir(path, 0700) == 0) return 1;
#endif
    return errno == EEXIST;
}

/* Creates every missing component. Forward slashes and backslashes are both
 * treated as separators; a drive prefix is left intact. */
static int image_mkdir_p(const char *path) {
    char buf[1024];
    size_t len, i;
    char sep;

    if (!path || !path[0]) return 0;
    len = strlen(path);
    if (len >= sizeof buf) return 0;
    memcpy(buf, path, len + 1);
    while (len > 1 && (buf[len - 1] == '/' || buf[len - 1] == '\\')) buf[--len] = '\0';
    i = 1;
    if (len >= 3 && isalpha((unsigned char)buf[0]) && buf[1] == ':' &&
        (buf[2] == '/' || buf[2] == '\\'))
        i = 3;
    for (; i < len; i++) {
        if (buf[i] != '/' && buf[i] != '\\') continue;
        sep = buf[i];
        buf[i] = '\0';
        if (buf[0] && !image_mkdir_one(buf)) {
            buf[i] = sep;
            return 0;
        }
        buf[i] = sep;
    }
    return image_mkdir_one(buf);
}

static int image_cache_dir(const yamd_image_cache *cache, char *out, size_t cap) {
    if (cache->cache_dir && cache->cache_dir[0]) {
        if (strlen(cache->cache_dir) >= cap) return 0;
        snprintf(out, cap, "%s", cache->cache_dir);
    } else {
        image_default_dir(out, cap);
    }
    return image_mkdir_p(out);
}

/* ---- reading and writing files ---- */

static unsigned char *image_read_file(const char *path, size_t *out_len, size_t max_bytes) {
    FILE *f;
    long size;
    unsigned char *data;
    size_t got;

    *out_len = 0;
    f = yamd_path_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || (size_t)size > max_bytes) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)size + 1u);
    if (!data) {
        fclose(f);
        return NULL;
    }
    got = fread(data, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(data);
        return NULL;
    }
    data[size] = 0;
    *out_len = (size_t)size;
    return data;
}

static int image_write_file(const char *path, const unsigned char *data, size_t len) {
    char temp[1200];
    FILE *f;
    size_t written;

    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) return 0;
    f = yamd_path_fopen(temp, "wb");
    if (!f) return 0;
    written = len ? fwrite(data, 1, len, f) : 0;
    if (written != len) {
        fclose(f);
        yamd_path_remove(temp);
        return 0;
    }
    if (fclose(f) != 0) {
        yamd_path_remove(temp);
        return 0;
    }
    yamd_path_remove(path);
    if (yamd_path_replace(temp, path) != 0) {
        yamd_path_remove(temp);
        return 0;
    }
    return 1;
}

/* ---- remote address rewriting ---- */

static int image_out_copy(char *out, size_t cap, size_t *at, const char *s, size_t n) {
    if (*at + n + 1 > cap) return 0;
    memcpy(out + *at, s, n);
    *at += n;
    out[*at] = '\0';
    return 1;
}

static int image_out_str(char *out, size_t cap, size_t *at, const char *s) {
    return image_out_copy(out, cap, at, s, strlen(s));
}

/* `https://github.com/<owner>/<repo>/actions/workflows/<wf>/badge.svg` becomes
 * the shields.io workflow-status badge, which has a PNG form. */
static int image_github_badge(const char *host_end, char *out, size_t cap) {
    const char *path, *p, *seg[6], *end, *query;
    size_t n[6];
    int i;
    size_t at = 0;

    path = host_end;
    if (*path != '/') return 0;
    p = path + 1;
    for (i = 0; i < 6; i++) {
        const char *slash;
        if (i < 5) {
            slash = strchr(p, '/');
            if (!slash) return 0;
        } else {
            slash = strpbrk(p, "?#");
            if (!slash) slash = p + strlen(p);
        }
        seg[i] = p;
        n[i] = (size_t)(slash - p);
        if (n[i] == 0) return 0;
        p = (*slash == '/') ? slash + 1 : slash;
    }
    if (n[2] != 7 || strncmp(seg[2], "actions", 7) != 0) return 0;
    if (n[3] != 9 || strncmp(seg[3], "workflows", 9) != 0) return 0;
    if (n[5] <= 4) return 0;
    end = seg[5] + n[5];
    if (!image_ci_prefix(end - 4, 4, ".svg") && !image_ci_prefix(end - 4, 4, ".png")) return 0;
    query = *end ? end : NULL;
    if (!image_out_str(out, cap, &at, "https://img.shields.io/github/actions/workflow/status/"))
        return 0;
    if (!image_out_copy(out, cap, &at, seg[0], n[0])) return 0;
    if (!image_out_str(out, cap, &at, "/")) return 0;
    if (!image_out_copy(out, cap, &at, seg[1], n[1])) return 0;
    if (!image_out_str(out, cap, &at, "/")) return 0;
    if (!image_out_copy(out, cap, &at, seg[4], n[4])) return 0;
    if (!image_out_str(out, cap, &at, ".png")) return 0;
    if (query && *query) {
        /* The query on a GitHub badge is `?branch=...`; shields understands the
         * same branch name, so it is carried over unchanged. */
        if (!image_out_str(out, cap, &at, query)) return 0;
    }
    return 1;
}

int yamd_image_cache_png_url(const char *url, char *out, size_t cap) {
    const char *scheme, *host, *host_end, *query;
    size_t host_len, base_len, at = 0;

    if (!url || !out || cap == 0) return 0;
    out[0] = '\0';
    if (!image_is_remote(url, strlen(url))) return image_out_str(out, cap, &at, url);
    scheme = strstr(url, "://");
    if (!scheme) return image_out_str(out, cap, &at, url);
    host = scheme + 3;
    host_end = host;
    while (*host_end && *host_end != '/' && *host_end != '?' && *host_end != '#') host_end++;
    host_len = (size_t)(host_end - host);

    if (host_len == 14 && image_ci_prefix(host, host_len, "img.shields.io")) {
        query = strpbrk(url, "?#");
        base_len = query ? (size_t)(query - url) : strlen(url);
        if (base_len >= 4 && image_ci_prefix(url + base_len - 4, 4, ".svg"))
            base_len -= 4;
        else if (base_len >= 4 && image_ci_prefix(url + base_len - 4, 4, ".png")) {
            if (!image_out_copy(out, cap, &at, url, base_len)) return 0;
            return !query || image_out_str(out, cap, &at, query);
        }
        if (!image_out_copy(out, cap, &at, url, base_len)) return 0;
        if (!image_out_str(out, cap, &at, ".png")) return 0;
        return !query || image_out_str(out, cap, &at, query);
    }
    if (host_len == 10 && image_ci_prefix(host, host_len, "github.com")) {
        if (image_github_badge(host_end, out, cap)) return 1;
    }
    return image_out_str(out, cap, &at, url);
}

/* ---- WinHTTP download ---- */

#if defined(_WIN32)
static wchar_t *image_wide_dup(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) {
        free(w);
        return NULL;
    }
    return w;
}

/* Proxy discovery: an explicit proxy in the environment (HTTP_PROXY /
 * HTTPS_PROXY, upper or lower case, with an optional http:// prefix) is used
 * when present; otherwise WinHTTP's default proxy configuration applies. This
 * mirrors what command-line tools in the same shell do, without reading the
 * registry ourselves. */
static wchar_t *image_proxy_wide(const char *url) {
    const char *p = NULL;
    char buf[512];
    int https = image_ci_prefix(url, strlen(url), "https://");
    if (https) {
        p = getenv("HTTPS_PROXY");
        if (!p || !p[0]) p = getenv("https_proxy");
    }
    if (!p || !p[0]) {
        p = getenv("HTTP_PROXY");
        if (!p || !p[0]) p = getenv("http_proxy");
    }
    if (!p || !p[0]) return NULL;
    if (strstr(p, "://"))
        snprintf(buf, sizeof buf, "%s", p);
    else
        snprintf(buf, sizeof buf, "http://%s", p);
    return image_wide_dup(buf);
}

static int image_winhttp_fetch(void *user, const char *url, unsigned char **out, size_t *out_len) {
    wchar_t *wurl = NULL, *wproxy = NULL, *whost = NULL, *wpath = NULL;
    URL_COMPONENTS uc;
    HINTERNET session = NULL, connect = NULL, request = NULL;
    unsigned char *data = NULL;
    size_t len = 0, cap = 0;
    int ok = 0;

    (void)user;
    *out = NULL;
    *out_len = 0;
    wurl = image_wide_dup(url);
    if (!wurl) return -1;
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) goto done;
    /* With `-1` lengths WinHTTP points into the input string, so the host is
     * followed by the path rather than by a terminator; copy the components
     * into strings of their own before handing them to WinHttpConnect. */
    whost = (wchar_t *)malloc(((size_t)uc.dwHostNameLength + 1) * sizeof *whost);
    if (!whost) goto done;
    memcpy(whost, uc.lpszHostName, (size_t)uc.dwHostNameLength * sizeof *whost);
    whost[uc.dwHostNameLength] = 0;
    {
        size_t plen = (size_t)uc.dwUrlPathLength + (size_t)uc.dwExtraInfoLength;
        wpath = (wchar_t *)malloc((plen + 2) * sizeof *wpath);
        if (!wpath) goto done;
        if (uc.dwUrlPathLength)
            memcpy(wpath, uc.lpszUrlPath, (size_t)uc.dwUrlPathLength * sizeof *wpath);
        if (uc.dwExtraInfoLength)
            memcpy(wpath + uc.dwUrlPathLength, uc.lpszExtraInfo,
                   (size_t)uc.dwExtraInfoLength * sizeof *wpath);
        if (plen == 0) wpath[plen++] = L'/';
        wpath[plen] = 0;
    }

    wproxy = image_proxy_wide(url);
    session = WinHttpOpen(L"YaMD/0.1",
                          wproxy ? WINHTTP_ACCESS_TYPE_NAMED_PROXY : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          wproxy ? wproxy : WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) goto done;
    if (wproxy) {
        WINHTTP_PROXY_INFO info;
        info.dwAccessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
        info.lpszProxy = wproxy;
        info.lpszProxyBypass = WINHTTP_NO_PROXY_BYPASS;
        WinHttpSetOption(session, WINHTTP_OPTION_PROXY, &info, sizeof info);
    }
    WinHttpSetTimeouts(session, 3000, 3000, 3000, 5000);
    connect = WinHttpConnect(session, whost, uc.nPort, 0);
    if (!connect) goto done;
    request = WinHttpOpenRequest(connect, L"GET", wpath, NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request) goto done;
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                            0, 0))
        goto done;
    if (!WinHttpReceiveResponse(request, NULL)) goto done;
    {
        DWORD status = 0, sz = sizeof status;
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                                 WINHTTP_NO_HEADER_INDEX) ||
            status != 200)
            goto done;
    }
    for (;;) {
        unsigned char chunk[8192];
        DWORD got = 0;
        if (!WinHttpReadData(request, chunk, (DWORD)sizeof chunk, &got)) goto done;
        if (got == 0) break;
        if (len + (size_t)got > IMAGE_MAX_FETCH) goto done;
        if (len + (size_t)got > cap) {
            size_t next = cap ? cap * 2 : 8192;
            unsigned char *grown;
            while (next < len + (size_t)got) next *= 2;
            grown = (unsigned char *)realloc(data, next);
            if (!grown) goto done;
            data = grown;
            cap = next;
        }
        memcpy(data + len, chunk, got);
        len += (size_t)got;
    }
    if (len == 0) goto done;
    *out = data;
    *out_len = len;
    data = NULL;
    ok = 1;
done:
    free(data);
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    free(wpath);
    free(whost);
    free(wproxy);
    free(wurl);
    return ok ? 0 : -1;
}
#else
static int image_winhttp_fetch(void *user, const char *url, unsigned char **out, size_t *out_len) {
    (void)user;
    (void)url;
    *out = NULL;
    *out_len = 0;
    return -1;
}
#endif

/* ---- entries ---- */

static image_entry *image_find(yamd_image_cache *cache, const char *src, size_t len) {
    image_entry *e;
    for (e = cache->entries; e; e = e->next)
        if (e->src_len == len && memcmp(e->src, src, len) == 0) return e;
    return NULL;
}

static image_entry *image_entry_new(yamd_image_cache *cache, const char *src, size_t len) {
    image_entry *e = (image_entry *)calloc(1, sizeof *e);
    if (!e) return NULL;
    e->src = image_dup(src, len);
    if (!e->src) {
        free(e);
        return NULL;
    }
    e->src_len = len;
    e->next = cache->entries;
    cache->entries = e;
    return e;
}

static void image_entries_clear(yamd_image_cache *cache) {
    image_entry *e = cache->entries;
    while (e) {
        image_entry *next = e->next;
        free(e->src);
        free(e->bytes);
        yamd_image_free(e->pixels);
        free(e);
        e = next;
    }
    cache->entries = NULL;
}

static int image_local_absolute(const char *s, size_t len) {
    if (len == 0) return 0;
    if (s[0] == '/' || s[0] == '\\') return 1;
    if (len >= 3 && isalpha((unsigned char)s[0]) && s[1] == ':' && (s[2] == '/' || s[2] == '\\'))
        return 1;
    return 0;
}

static unsigned long long image_hash(const char *s, size_t len) {
    unsigned long long h = 1469598103934665603ULL;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= (unsigned long long)(unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    return h;
}

static int image_is_png(const unsigned char *bytes, size_t len) {
    static const unsigned char k_sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    return bytes && len >= sizeof k_sig && memcmp(bytes, k_sig, sizeof k_sig) == 0;
}

static int image_is_webp(const unsigned char *bytes, size_t len) {
    return bytes && len >= 12 && memcmp(bytes, "RIFF", 4) == 0 && memcmp(bytes + 8, "WEBP", 4) == 0;
}

static int image_ci_eq(const unsigned char *p, const char *text, size_t n) {
    size_t i;
    for (i = 0; i < n; i++)
        if (tolower(p[i]) != tolower((unsigned char)text[i])) return 0;
    return 1;
}

/* ISO BMFF `ftyp` box whose major or compatible brand is `avif` / `avis`. */
static int image_is_avif(const unsigned char *bytes, size_t len) {
    size_t box, at;
    if (!bytes || len < 16 || memcmp(bytes + 4, "ftyp", 4) != 0) return 0;
    box = ((size_t)bytes[0] << 24) | ((size_t)bytes[1] << 16) | ((size_t)bytes[2] << 8) | bytes[3];
    if (box < 16 || box > len) box = len;
    if (box > 4096) box = 4096;
    for (at = 8; at + 4 <= box; at += 4) {
        const unsigned char *brand = bytes + at;
        if (memcmp(brand, "avif", 4) == 0 || memcmp(brand, "avis", 4) == 0) return 1;
    }
    return 0;
}

/* Basic SVG detection: optional UTF-8 BOM, XML declaration, comments/doctype
 * and whitespace before an `<svg` root element. */
static int image_is_jpeg(const unsigned char *bytes, size_t len) {
    return bytes && len >= 3 && bytes[0] == 0xff && bytes[1] == 0xd8 && bytes[2] == 0xff;
}

static int image_is_svg(const unsigned char *bytes, size_t len) {
    size_t i = 0, scan, limit;
    if (!bytes || len < 4) return 0;
    if (len >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) i = 3;
    limit = len < 1024 ? len : 1024;
    for (;;) {
        while (i < limit && (bytes[i] == ' ' || bytes[i] == '\t' || bytes[i] == '\r' ||
                             bytes[i] == '\n'))
            i++;
        if (i + 2 < limit && bytes[i] == '<' && bytes[i + 1] == '?') {
            i += 2;
            while (i + 1 < limit && !(bytes[i] == '?' && bytes[i + 1] == '>')) i++;
            if (i + 1 < limit) i += 2;
            continue;
        }
        if (i + 3 < limit && bytes[i] == '<' && bytes[i + 1] == '!' && bytes[i + 2] == '-' &&
            bytes[i + 3] == '-') {
            i += 4;
            while (i + 2 < limit && !(bytes[i] == '-' && bytes[i + 1] == '-' && bytes[i + 2] == '>'))
                i++;
            if (i + 2 < limit) i += 3;
            continue;
        }
        if (i + 1 < limit && bytes[i] == '<' && bytes[i + 1] == '!') {
            /* DOCTYPE and the other declarations: skip to the closing '>'. */
            i += 2;
            while (i < limit && bytes[i] != '>') i++;
            if (i < limit) i++;
            continue;
        }
        break;
    }
    if (i + 4 > limit || bytes[i] != '<') return 0;
    if (!image_ci_eq(bytes + i + 1, "svg", 3)) return 0;
    scan = i + 4;
    if (scan >= limit) return 1;
    return bytes[scan] == '>' || bytes[scan] == '/' || bytes[scan] == ' ' || bytes[scan] == '\t' ||
           bytes[scan] == '\r' || bytes[scan] == '\n';
}

static int image_probe_ok(const unsigned char *bytes, size_t len, double *w, double *h) {
    yamd_png_info info;
    if (!bytes || len == 0) return 0;
    if (image_is_png(bytes, len)) {
        if (yamd_png_probe(bytes, len, &info) != YAMD_PNG_OK) return 0;
        if (info.width == 0 || info.height == 0) return 0;
        *w = (double)info.width;
        *h = (double)info.height;
        return 1;
    }
    if (image_is_webp(bytes, len)) return yamd_webp_probe(bytes, len, w, h);
    if (image_is_avif(bytes, len)) return yamd_avif_probe(bytes, len, w, h);
    if (image_is_svg(bytes, len)) return yamd_svg_probe(bytes, len, w, h);
    if (image_is_jpeg(bytes, len)) return yamd_jpeg_probe(bytes, len, w, h);
    return yamd_stb_probe(bytes, len, w, h);
}

static yamd_image *image_decode_pixels(const unsigned char *bytes, size_t len) {
    if (!bytes || len == 0) return NULL;
    if (image_is_png(bytes, len)) return yamd_png_decode(bytes, len, NULL);
    if (image_is_webp(bytes, len)) return yamd_webp_decode(bytes, len);
    if (image_is_avif(bytes, len)) return yamd_avif_decode(bytes, len);
    if (image_is_svg(bytes, len)) return yamd_svg_decode(bytes, len);
    if (image_is_jpeg(bytes, len)) return yamd_jpeg_decode(bytes, len);
    return yamd_stb_decode(bytes, len);
}

static int image_resolve(yamd_image_cache *cache, image_entry *e) {
    double w = 0.0, h = 0.0;

    if (e->resolved) return e->ok;
    e->resolved = 1;
    if (image_is_remote(e->src, e->src_len)) {
        char dir[1024], path[1200], url[1024];
        unsigned long long key;
        if (!cache->allow_remote) goto fail;
        if (!image_cache_dir(cache, dir, sizeof dir)) goto fail;
        key = image_hash(e->src, e->src_len);
        if (snprintf(path, sizeof path, "%s/%016llx.img", dir, key) >= (int)sizeof path) goto fail;
        e->bytes = image_read_file(path, &e->bytes_len, IMAGE_MAX_FETCH);
        if (e->bytes) {
            cache->cache_hits++;
        } else {
            unsigned char *data = NULL;
            size_t dlen = 0;
            yamd_image_fetch_fn fetch = cache->fetch ? cache->fetch : image_winhttp_fetch;
            void *fuser = cache->fetch ? cache->fetch_user : NULL;
            if (!yamd_image_cache_png_url(e->src, url, sizeof url)) goto fail;
            cache->fetches++;
            free(cache->last_url);
            cache->last_url = image_dup(url, strlen(url));
            if (fetch(fuser, url, &data, &dlen) != 0 || !data) {
                free(data);
                goto fail;
            }
            if (!image_probe_ok(data, dlen, &w, &h)) {
                free(data);
                goto fail;
            }
            /* Store the original response, not the decoded pixels: the cache is
             * a local copy of the remote image and is read back through the
             * same probe/decode path as a local file. */
            image_write_file(path, data, dlen);
            e->bytes = data;
            e->bytes_len = dlen;
            e->width = w;
            e->height = h;
            e->ok = 1;
            return 1;
        }
    } else {
        char path[1024];
        char decoded[1024];
        size_t dlen = 0, i;
        /* Markdown destinations percent-encode spaces and parentheses
         * (FR-IMG-002); the file on disk has the plain bytes. */
        for (i = 0; i < e->src_len && dlen + 1 < sizeof decoded; i++) {
            if (e->src[i] == '%' && i + 2 < e->src_len &&
                isxdigit((unsigned char)e->src[i + 1]) &&
                isxdigit((unsigned char)e->src[i + 2])) {
                int hi = isdigit((unsigned char)e->src[i + 1])
                             ? e->src[i + 1] - '0'
                             : tolower((unsigned char)e->src[i + 1]) - 'a' + 10;
                int lo = isdigit((unsigned char)e->src[i + 2])
                             ? e->src[i + 2] - '0'
                             : tolower((unsigned char)e->src[i + 2]) - 'a' + 10;
                decoded[dlen++] = (char)((hi << 4) | lo);
                i += 2;
            } else {
                decoded[dlen++] = e->src[i];
            }
        }
        decoded[dlen] = '\0';
        if (image_local_absolute(decoded, dlen)) {
            if (dlen >= sizeof path) goto fail;
            memcpy(path, decoded, dlen + 1);
        } else if (cache->base_dir && cache->base_dir[0]) {
            size_t blen = strlen(cache->base_dir);
            if (blen + 1 + dlen + 1 > sizeof path) goto fail;
            memcpy(path, cache->base_dir, blen);
            path[blen] = '/';
            memcpy(path + blen + 1, decoded, dlen + 1);
        } else {
            if (dlen >= sizeof path) goto fail;
            memcpy(path, decoded, dlen + 1);
        }
        e->bytes = image_read_file(path, &e->bytes_len, IMAGE_MAX_LOCAL);
        if (!e->bytes) goto fail;
    }
    if (!image_probe_ok(e->bytes, e->bytes_len, &w, &h)) goto fail;
    e->width = w;
    e->height = h;
    e->ok = 1;
    return 1;
fail:
    free(e->bytes);
    e->bytes = NULL;
    e->bytes_len = 0;
    e->ok = 0;
    cache->failures++;
    return 0;
}

/* ---- public API ---- */

yamd_image_cache *yamd_image_cache_new(void) {
    yamd_image_cache *cache = (yamd_image_cache *)calloc(1, sizeof *cache);
    return cache;
}

void yamd_image_cache_free(yamd_image_cache *cache) {
    if (!cache) return;
    image_entries_clear(cache);
    free(cache->base_dir);
    free(cache->cache_dir);
    free(cache->last_url);
    free(cache);
}

int yamd_image_cache_set_base_dir(yamd_image_cache *cache, const char *dir) {
    char *copy;
    if (!cache) return 0;
    if (!dir) dir = "";
    if ((cache->base_dir && strcmp(cache->base_dir, dir) == 0) ||
        (!cache->base_dir && !dir[0]))
        return 0;
    if (!dir[0]) {
        free(cache->base_dir);
        cache->base_dir = NULL;
        image_entries_clear(cache);
        return 1;
    }
    copy = image_dup(dir, strlen(dir));
    if (!copy) return 0;
    free(cache->base_dir);
    cache->base_dir = copy;
    image_entries_clear(cache);
    return 1;
}

void yamd_image_cache_set_cache_dir(yamd_image_cache *cache, const char *dir) {
    char *copy;
    if (!cache) return;
    if (cache->cache_dir && dir && strcmp(cache->cache_dir, dir) == 0) return;
    if (!cache->cache_dir && !dir) return;
    copy = dir ? image_dup(dir, strlen(dir)) : NULL;
    free(cache->cache_dir);
    cache->cache_dir = copy;
    image_entries_clear(cache);
}

void yamd_image_cache_set_remote(yamd_image_cache *cache, int allowed) {
    if (!cache) return;
    if (cache->allow_remote == (allowed ? 1 : 0)) return;
    cache->allow_remote = allowed ? 1 : 0;
    image_entries_clear(cache);
}

void yamd_image_cache_set_fetch(yamd_image_cache *cache, yamd_image_fetch_fn fetch, void *user) {
    if (!cache) return;
    if (cache->fetch == fetch && cache->fetch_user == user) return;
    cache->fetch = fetch;
    cache->fetch_user = user;
    image_entries_clear(cache);
}

int yamd_image_cache_size(void *ctx, const char *src, size_t len, double *width, double *height) {
    yamd_image_cache *cache = (yamd_image_cache *)ctx;
    image_entry *e;
    if (!cache || !src || len == 0) return 0;
    e = image_find(cache, src, len);
    if (!e) e = image_entry_new(cache, src, len);
    if (!e) return 0;
    if (!image_resolve(cache, e)) return 0;
    if (width) *width = e->width;
    if (height) *height = e->height;
    return 1;
}

int yamd_image_cache_pixels(void *ctx, const char *src, size_t len, const unsigned char **rgba,
                            int *width, int *height) {
    yamd_image_cache *cache = (yamd_image_cache *)ctx;
    image_entry *e;
    if (!cache || !src || len == 0) return -1;
    e = image_find(cache, src, len);
    if (!e) e = image_entry_new(cache, src, len);
    if (!e) return -1;
    if (!image_resolve(cache, e)) return -1;
    if (!e->pixels) e->pixels = image_decode_pixels(e->bytes, e->bytes_len);
    if (!e->pixels) return -1;
    if (rgba) *rgba = e->pixels->pixels;
    if (width) *width = (int)e->pixels->width;
    if (height) *height = (int)e->pixels->height;
    return 0;
}

int yamd_image_cache_fetches(const yamd_image_cache *cache) { return cache ? cache->fetches : 0; }
int yamd_image_cache_cache_hits(const yamd_image_cache *cache) {
    return cache ? cache->cache_hits : 0;
}
int yamd_image_cache_failures(const yamd_image_cache *cache) {
    return cache ? cache->failures : 0;
}
int yamd_image_cache_remote_allowed(const yamd_image_cache *cache) {
    return cache ? cache->allow_remote : 0;
}
int yamd_image_cache_effective_dir(const yamd_image_cache *cache, char *out, size_t cap) {
    if (!cache || !out || cap == 0) return 0;
    if (cache->cache_dir && cache->cache_dir[0]) {
        if (strlen(cache->cache_dir) >= cap) return 0;
        snprintf(out, cap, "%s", cache->cache_dir);
        return 1;
    }
    image_default_dir(out, cap);
    return out[0] != '\0';
}

const char *yamd_image_cache_last_url(const yamd_image_cache *cache) {
    return cache && cache->last_url ? cache->last_url : "";
}

int yamd_image_fetch_bytes(const char *url, yamd_image_fetch_fn fetch, void *user,
                           unsigned char **data, size_t *len) {
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!url || !data || !len) return -1;
    if (!image_is_remote(url, strlen(url))) return -1;
    if (fetch) return fetch(user, url, data, len);
    return image_winhttp_fetch(NULL, url, data, len);
}
