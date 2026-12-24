#include "service/update.h"

#include "core/version.h"
#include "service/i18n.h"
#include "service/sha256.h"
#include "support/path.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#  include <winhttp.h>
#  include <wchar.h>
#endif

#define UPD_WLIT_(s) L##s
#define UPD_WLIT(s) UPD_WLIT_(s)
#define UPD_UA "YaMD/" YAMD_VERSION_STRING

static void upd_err(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static int upd_is_digit(char c) { return c >= '0' && c <= '9'; }

static int upd_ci_ends_with(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    size_t i;
    if (m > n) return 0;
    for (i = 0; i < m; i++)
        if (tolower((unsigned char)s[n - m + i]) != tolower((unsigned char)suffix[i])) return 0;
    return 1;
}

/* ---- version comparison -------------------------------------------------- */

static void ver_split(const char *s, const char **core, size_t *core_len, const char **pre,
                      size_t *pre_len) {
    const char *start, *end;
    if (!s) s = "";
    while (*s == ' ' || *s == '\t') s++;
    if (*s == 'v' || *s == 'V') s++;
    start = s;
    while (*s && *s != '-' && *s != '+') s++;
    end = s;
    *core = start;
    *core_len = (size_t)(end - start);
    *pre = "";
    *pre_len = 0;
    if (*s == '-') {
        s++;
        start = s;
        while (*s && *s != '+') s++;
        *pre = start;
        *pre_len = (size_t)(s - start);
    }
}

static void ver_next_seg(const char **at, const char *end, const char **seg, size_t *len) {
    const char *s = *at, *e;
    if (s >= end) {
        *seg = end;
        *len = 0;
        return;
    }
    e = s;
    while (e < end && *e != '.') e++;
    *seg = s;
    *len = (size_t)(e - s);
    *at = e < end ? e + 1 : e;
}

static int ver_num_cmp(const char *a, size_t alen, const char *b, size_t blen) {
    while (alen && *a == '0') {
        a++;
        alen--;
    }
    while (blen && *b == '0') {
        b++;
        blen--;
    }
    if (alen != blen) return alen < blen ? -1 : 1;
    if (alen) {
        int c = memcmp(a, b, alen);
        if (c != 0) return c < 0 ? -1 : 1;
    }
    return 0;
}

static int ver_core_cmp(const char *ac, size_t alen, const char *bc, size_t blen) {
    const char *ap = ac, *bp = bc;
    const char *ae = ac + alen, *be = bc + blen;
    for (;;) {
        const char *as, *bs;
        size_t al, bl;
        int c;
        int adone = ap >= ae, bdone = bp >= be;
        if (adone && bdone) return 0;
        ver_next_seg(&ap, ae, &as, &al);
        ver_next_seg(&bp, be, &bs, &bl);
        c = ver_num_cmp(as, al, bs, bl);
        if (c != 0) return c;
    }
}

static int ver_pre_cmp(const char *ap, size_t alen, const char *bp, size_t blen) {
    const char *ae = ap + alen, *be = bp + blen;
    if (alen == 0 && blen == 0) return 0;
    if (alen == 0) return 1; /* a release outranks a pre-release */
    if (blen == 0) return -1;
    while (ap < ae && bp < be) {
        const char *as = ap, *bs = bp;
        size_t al, bl;
        int anum = 1, bnum = 1;
        while (as < ae && *as != '.') as++;
        while (bs < be && *bs != '.') bs++;
        al = (size_t)(as - ap);
        bl = (size_t)(bs - bp);
        {
            size_t i;
            for (i = 0; i < al; i++)
                if (!upd_is_digit(ap[i])) anum = 0;
            for (i = 0; i < bl; i++)
                if (!upd_is_digit(bp[i])) bnum = 0;
        }
        if (anum && bnum) {
            int c = ver_num_cmp(ap, al, bp, bl);
            if (c != 0) return c;
        } else if (anum != bnum) {
            return anum ? -1 : 1; /* numeric identifiers sort before alphanumeric */
        } else {
            size_t m = al < bl ? al : bl;
            int c = m ? memcmp(ap, bp, m) : 0;
            if (c != 0) return c < 0 ? -1 : 1;
            if (al != bl) return al < bl ? -1 : 1;
        }
        ap = as < ae ? as + 1 : as;
        bp = bs < be ? bs + 1 : bs;
    }
    if (ap >= ae && bp >= be) return 0;
    return ap >= ae ? -1 : 1;
}

int yamd_version_compare(const char *a, const char *b) {
    const char *ac, *bc, *ap, *bp;
    size_t al, bl, apl, bpl;
    int c;
    ver_split(a, &ac, &al, &ap, &apl);
    ver_split(b, &bc, &bl, &bp, &bpl);
    c = ver_core_cmp(ac, al, bc, bl);
    if (c != 0) return c;
    return ver_pre_cmp(ap, apl, bp, bpl);
}

/* ---- tiny JSON reader (enough for the GitHub release object) ------------- */

typedef struct upd_json {
    const char *s;
    size_t len;
    size_t at;
} upd_json;

static void uj_ws(upd_json *j) {
    while (j->at < j->len) {
        char c = j->s[j->at];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            j->at++;
        else
            break;
    }
}

static int uj_hex4(upd_json *j, unsigned *out) {
    unsigned v = 0;
    int i;
    if (j->at + 4 > j->len) return 0;
    for (i = 0; i < 4; i++) {
        char c = j->s[j->at + (size_t)i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    j->at += 4;
    *out = v;
    return 1;
}

static void uj_put(char *out, size_t cap, size_t *n, unsigned char b) {
    if (out && cap && *n + 1 < cap) out[*n] = (char)b;
    if (out && cap) (*n)++;
}

static void uj_put_cp(char *out, size_t cap, size_t *n, unsigned cp) {
    if (cp < 0x80u) {
        uj_put(out, cap, n, (unsigned char)cp);
    } else if (cp < 0x800u) {
        uj_put(out, cap, n, (unsigned char)(0xC0u | (cp >> 6)));
        uj_put(out, cap, n, (unsigned char)(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        uj_put(out, cap, n, (unsigned char)(0xE0u | (cp >> 12)));
        uj_put(out, cap, n, (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu)));
        uj_put(out, cap, n, (unsigned char)(0x80u | (cp & 0x3Fu)));
    } else {
        uj_put(out, cap, n, (unsigned char)(0xF0u | (cp >> 18)));
        uj_put(out, cap, n, (unsigned char)(0x80u | ((cp >> 12) & 0x3Fu)));
        uj_put(out, cap, n, (unsigned char)(0x80u | ((cp >> 6) & 0x3Fu)));
        uj_put(out, cap, n, (unsigned char)(0x80u | (cp & 0x3Fu)));
    }
}

/* Reads a JSON string into `out` (truncated to `cap` bytes if longer) and
 * consumes the whole literal. `out` may be NULL to skip. */
static int uj_string(upd_json *j, char *out, size_t cap) {
    size_t n = 0;
    if (out && cap) out[0] = '\0';
    uj_ws(j);
    if (j->at >= j->len || j->s[j->at] != '"') return 0;
    j->at++;
    while (j->at < j->len) {
        unsigned char c = (unsigned char)j->s[j->at++];
        if (c == '"') {
            if (out && cap) {
                size_t at = n < cap - 1 ? n : cap - 1;
                out[at] = '\0';
            }
            return 1;
        }
        if (c < 0x20u) return 0;
        if (c != '\\') {
            uj_put(out, cap, &n, c);
            continue;
        }
        if (j->at >= j->len) return 0;
        c = (unsigned char)j->s[j->at++];
        switch (c) {
        case '"': uj_put(out, cap, &n, '"'); break;
        case '\\': uj_put(out, cap, &n, '\\'); break;
        case '/': uj_put(out, cap, &n, '/'); break;
        case 'b': uj_put(out, cap, &n, '\b'); break;
        case 'f': uj_put(out, cap, &n, '\f'); break;
        case 'n': uj_put(out, cap, &n, '\n'); break;
        case 'r': uj_put(out, cap, &n, '\r'); break;
        case 't': uj_put(out, cap, &n, '\t'); break;
        case 'u': {
            unsigned cp, lo;
            if (!uj_hex4(j, &cp)) return 0;
            if (cp >= 0xD800u && cp <= 0xDBFFu) {
                if (j->at + 6 <= j->len && j->s[j->at] == '\\' && j->s[j->at + 1] == 'u') {
                    size_t save = j->at;
                    j->at += 2;
                    if (uj_hex4(j, &lo) && lo >= 0xDC00u && lo <= 0xDFFFu) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                    } else {
                        j->at = save;
                        cp = 0xFFFDu;
                    }
                } else {
                    cp = 0xFFFDu;
                }
            } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                cp = 0xFFFDu;
            }
            uj_put_cp(out, cap, &n, cp);
            break;
        }
        default: return 0;
        }
    }
    return 0;
}

static int uj_skip_number(upd_json *j) {
    size_t start = j->at;
    if (j->at < j->len && j->s[j->at] == '-') j->at++;
    if (j->at >= j->len || !upd_is_digit(j->s[j->at])) return 0;
    if (j->s[j->at] == '0') {
        j->at++;
    } else {
        while (j->at < j->len && upd_is_digit(j->s[j->at])) j->at++;
    }
    if (j->at < j->len && j->s[j->at] == '.') {
        j->at++;
        if (j->at >= j->len || !upd_is_digit(j->s[j->at])) return 0;
        while (j->at < j->len && upd_is_digit(j->s[j->at])) j->at++;
    }
    if (j->at < j->len && (j->s[j->at] == 'e' || j->s[j->at] == 'E')) {
        j->at++;
        if (j->at < j->len && (j->s[j->at] == '+' || j->s[j->at] == '-')) j->at++;
        if (j->at >= j->len || !upd_is_digit(j->s[j->at])) return 0;
        while (j->at < j->len && upd_is_digit(j->s[j->at])) j->at++;
    }
    return j->at > start;
}

static int uj_uint(upd_json *j, unsigned long long *out) {
    unsigned long long v = 0;
    size_t digits = 0;
    uj_ws(j);
    if (j->at >= j->len || !upd_is_digit(j->s[j->at])) return 0;
    while (j->at < j->len && upd_is_digit(j->s[j->at])) {
        unsigned d = (unsigned)(j->s[j->at] - '0');
        if (v > (0xFFFFFFFFFFFFFFFFull - d) / 10ull) return 0;
        v = v * 10ull + d;
        digits++;
        j->at++;
    }
    *out = v;
    return digits > 0;
}

static int uj_literal(upd_json *j, const char *lit) {
    size_t n = strlen(lit);
    if (j->at + n > j->len || memcmp(j->s + j->at, lit, n) != 0) return 0;
    j->at += n;
    return 1;
}

static int uj_skip_value(upd_json *j, int depth) {
    char c;
    if (depth > 64) return 0;
    uj_ws(j);
    if (j->at >= j->len) return 0;
    c = j->s[j->at];
    if (c == '"') return uj_string(j, NULL, 0);
    if (c == '{') {
        j->at++;
        uj_ws(j);
        if (j->at < j->len && j->s[j->at] == '}') {
            j->at++;
            return 1;
        }
        for (;;) {
            if (!uj_string(j, NULL, 0)) return 0;
            uj_ws(j);
            if (j->at >= j->len || j->s[j->at] != ':') return 0;
            j->at++;
            if (!uj_skip_value(j, depth + 1)) return 0;
            uj_ws(j);
            if (j->at >= j->len) return 0;
            if (j->s[j->at] == ',') {
                j->at++;
                continue;
            }
            if (j->s[j->at] == '}') {
                j->at++;
                return 1;
            }
            return 0;
        }
    }
    if (c == '[') {
        j->at++;
        uj_ws(j);
        if (j->at < j->len && j->s[j->at] == ']') {
            j->at++;
            return 1;
        }
        for (;;) {
            if (!uj_skip_value(j, depth + 1)) return 0;
            uj_ws(j);
            if (j->at >= j->len) return 0;
            if (j->s[j->at] == ',') {
                j->at++;
                continue;
            }
            if (j->s[j->at] == ']') {
                j->at++;
                return 1;
            }
            return 0;
        }
    }
    if (c == 't') return uj_literal(j, "true");
    if (c == 'f') return uj_literal(j, "false");
    if (c == 'n') return uj_literal(j, "null");
    return uj_skip_number(j);
}

/* ---- release JSON -------------------------------------------------------- */

typedef struct upd_asset {
    char name[YAMD_UPDATE_NAME_MAX];
    char url[YAMD_UPDATE_URL_MAX];
    char sha[65];
    unsigned long long size;
    int has_url;
} upd_asset;

static void uj_asset_reset(upd_asset *a) {
    memset(a, 0, sizeof *a);
}

/* "sha256:<64 hex>" -> lowercase hex. Other algorithms are ignored. */
static void uj_parse_digest(const char *digest, char out[65]) {
    const char *p;
    size_t i;
    out[0] = '\0';
    if (strncmp(digest, "sha256:", 7) != 0) return;
    p = digest + 7;
    if (strlen(p) != 64) return;
    for (i = 0; i < 64; i++) {
        char c = p[i];
        if (c >= '0' && c <= '9') out[i] = c;
        else if (c >= 'a' && c <= 'f') out[i] = c;
        else if (c >= 'A' && c <= 'F') out[i] = (char)(c - 'A' + 'a');
        else {
            out[0] = '\0';
            return;
        }
    }
    out[64] = '\0';
}

static int uj_parse_asset(upd_json *j, upd_asset *a) {
    char digest[160];
    uj_asset_reset(a);
    digest[0] = '\0';
    uj_ws(j);
    if (j->at >= j->len || j->s[j->at] != '{') return 0;
    j->at++;
    uj_ws(j);
    if (j->at < j->len && j->s[j->at] == '}') {
        j->at++;
        return 1;
    }
    for (;;) {
        char key[64];
        if (!uj_string(j, key, sizeof key)) return 0;
        uj_ws(j);
        if (j->at >= j->len || j->s[j->at] != ':') return 0;
        j->at++;
        uj_ws(j);
        if (strcmp(key, "name") == 0) {
            if (!uj_string(j, a->name, sizeof a->name)) return 0;
        } else if (strcmp(key, "browser_download_url") == 0) {
            if (!uj_string(j, a->url, sizeof a->url)) return 0;
            a->has_url = a->url[0] != '\0';
        } else if (strcmp(key, "size") == 0) {
            if (!uj_uint(j, &a->size)) return 0;
        } else if (strcmp(key, "digest") == 0) {
            if (j->at < j->len && j->s[j->at] == '"') {
                if (!uj_string(j, digest, sizeof digest)) return 0;
            } else if (!uj_literal(j, "null")) {
                return 0;
            }
        } else if (!uj_skip_value(j, 1)) {
            return 0;
        }
        uj_ws(j);
        if (j->at >= j->len) return 0;
        if (j->s[j->at] == ',') {
            j->at++;
            continue;
        }
        if (j->s[j->at] == '}') {
            j->at++;
            break;
        }
        return 0;
    }
    uj_parse_digest(digest, a->sha);
    return 1;
}

/* Chooses the Windows installer asset: a `*setup.exe` asset preferred, else
 * the first `.exe`; other assets (portable zip, etc.) are skipped. */
static int uj_parse_assets(upd_json *j, yamd_update_info *out) {
    upd_asset setup, exe, cur;
    int has_setup = 0, has_exe = 0;
    uj_asset_reset(&setup);
    uj_asset_reset(&exe);
    uj_ws(j);
    if (j->at >= j->len || j->s[j->at] != '[') return 0;
    j->at++;
    uj_ws(j);
    if (j->at < j->len && j->s[j->at] == ']') {
        j->at++;
        return 1;
    }
    for (;;) {
        uj_ws(j);
        if (j->at < j->len && j->s[j->at] == '{') {
            if (!uj_parse_asset(j, &cur)) return 0;
            if (cur.has_url && strncmp(cur.url, "https://", 8) == 0 && cur.name[0]) {
                if (upd_ci_ends_with(cur.name, "setup.exe")) {
                    if (!has_setup) {
                        setup = cur;
                        has_setup = 1;
                    }
                } else if (upd_ci_ends_with(cur.name, ".exe") && !has_exe) {
                    exe = cur;
                    has_exe = 1;
                }
            }
        } else if (!uj_skip_value(j, 1)) {
            return 0;
        }
        uj_ws(j);
        if (j->at >= j->len) return 0;
        if (j->s[j->at] == ',') {
            j->at++;
            continue;
        }
        if (j->s[j->at] == ']') {
            j->at++;
            break;
        }
        return 0;
    }
    if (has_setup || has_exe) {
        const upd_asset *pick = has_setup ? &setup : &exe;
        out->has_asset = 1;
        snprintf(out->asset_name, sizeof out->asset_name, "%s", pick->name);
        snprintf(out->asset_url, sizeof out->asset_url, "%s", pick->url);
        snprintf(out->asset_sha256, sizeof out->asset_sha256, "%s", pick->sha);
        out->asset_size = pick->size;
    }
    return 1;
}

static int uj_parse_release(upd_json *j, yamd_update_info *out) {
    memset(out, 0, sizeof *out);
    uj_ws(j);
    if (j->at >= j->len || j->s[j->at] != '{') return 0;
    j->at++;
    uj_ws(j);
    if (j->at < j->len && j->s[j->at] == '}') {
        j->at++;
        return 0; /* an empty object has no tag */
    }
    for (;;) {
        char key[64];
        if (!uj_string(j, key, sizeof key)) return 0;
        uj_ws(j);
        if (j->at >= j->len || j->s[j->at] != ':') return 0;
        j->at++;
        uj_ws(j);
        if (strcmp(key, "tag_name") == 0) {
            if (!uj_string(j, out->tag, sizeof out->tag)) return 0;
        } else if (strcmp(key, "html_url") == 0) {
            if (!uj_string(j, out->release_url, sizeof out->release_url)) return 0;
        } else if (strcmp(key, "body") == 0) {
            if (j->at < j->len && j->s[j->at] == '"') {
                if (!uj_string(j, out->notes, sizeof out->notes)) return 0;
            } else if (!uj_literal(j, "null")) {
                return 0;
            }
        } else if (strcmp(key, "assets") == 0) {
            if (!uj_parse_assets(j, out)) return 0;
        } else if (!uj_skip_value(j, 1)) {
            return 0;
        }
        uj_ws(j);
        if (j->at >= j->len) return 0;
        if (j->s[j->at] == ',') {
            j->at++;
            continue;
        }
        if (j->s[j->at] == '}') {
            j->at++;
            break;
        }
        return 0;
    }
    if (!out->tag[0]) return 0;
    {
        const char *v = out->tag;
        if (v[0] == 'v' || v[0] == 'V') v++;
        if (!(v[0] >= '0' && v[0] <= '9')) return 0; /* must look like a version */
        snprintf(out->version, sizeof out->version, "%s", v);
    }
    return 1;
}

int yamd_update_parse(const char *json, size_t len, yamd_update_info *out,
                      char *err, size_t err_cap) {
    upd_json j;
    if (err && err_cap) err[0] = '\0';
    if (!json || !out) {
        upd_err(err, err_cap, "invalid update information");
        return 0;
    }
    if (len > YAMD_UPDATE_MAX_JSON) {
        upd_err(err, err_cap, "the update response is too large");
        return 0;
    }
    j.s = json;
    j.len = len;
    j.at = 0;
    if (!uj_parse_release(&j, out)) {
        memset(out, 0, sizeof *out);
        upd_err(err, err_cap, "invalid update information");
        return 0;
    }
    uj_ws(&j);
    if (j.at != j.len) {
        memset(out, 0, sizeof *out);
        upd_err(err, err_cap, "invalid update information");
        return 0;
    }
    return 1;
}

/* ---- HTTP getter --------------------------------------------------------- */

#if defined(_WIN32)
static wchar_t *upd_wide(const char *s) {
    int n;
    wchar_t *w;
    if (!s) return NULL;
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) {
        free(w);
        return NULL;
    }
    return w;
}

static wchar_t *upd_proxy_wide(const char *url) {
    const char *p = NULL;
    char buf[512];
    if (strncmp(url, "https://", 8) == 0) {
        p = getenv("HTTPS_PROXY");
        if (!p || !p[0]) p = getenv("https_proxy");
    }
    if (!p || !p[0]) {
        p = getenv("HTTP_PROXY");
        if (!p || !p[0]) p = getenv("http_proxy");
    }
    if (!p || !p[0]) return NULL;
    if (strstr(p, "://")) snprintf(buf, sizeof buf, "%s", p);
    else snprintf(buf, sizeof buf, "http://%s", p);
    return upd_wide(buf);
}

int yamd_update_get_http(void *user, const char *url, unsigned long long max_bytes,
                         yamd_update_progress_fn progress, void *progress_user,
                         yamd_update_cancel_fn cancelled, void *cancel_user,
                         unsigned char **data, size_t *len, char *err, size_t err_cap) {
    wchar_t *wurl = NULL, *wproxy = NULL, *whost = NULL, *wpath = NULL, *wheaders = NULL;
    URL_COMPONENTS uc;
    HINTERNET session = NULL, connect = NULL, request = NULL;
    unsigned char *buf = NULL;
    size_t got_total = 0, cap = 0;
    unsigned long long total = 0;
    int ok = 0;
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DEFAULT;

    (void)user;
    if (err && err_cap) err[0] = '\0';
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!url || !data || !len) {
        upd_err(err, err_cap, "invalid update information");
        return -1;
    }
    if (strncmp(url, "https://", 8) != 0 && strncmp(url, "http://", 7) != 0) {
        upd_err(err, err_cap, "invalid update information");
        return -1;
    }
    wurl = upd_wide(url);
    if (!wurl) {
        upd_err(err, err_cap, "could not check for updates");
        return -1;
    }
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) {
        upd_err(err, err_cap, "invalid update information");
        goto done;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS && uc.nScheme != INTERNET_SCHEME_HTTP) {
        upd_err(err, err_cap, "invalid update information");
        goto done;
    }
    whost = (wchar_t *)malloc(((size_t)uc.dwHostNameLength + 1) * sizeof *whost);
    if (!whost) goto oom;
    memcpy(whost, uc.lpszHostName, (size_t)uc.dwHostNameLength * sizeof *whost);
    whost[uc.dwHostNameLength] = 0;
    {
        size_t plen = (size_t)uc.dwUrlPathLength + (size_t)uc.dwExtraInfoLength;
        wpath = (wchar_t *)malloc((plen + 2) * sizeof *wpath);
        if (!wpath) goto oom;
        if (uc.dwUrlPathLength)
            memcpy(wpath, uc.lpszUrlPath, (size_t)uc.dwUrlPathLength * sizeof *wpath);
        if (uc.dwExtraInfoLength)
            memcpy(wpath + uc.dwUrlPathLength, uc.lpszExtraInfo,
                   (size_t)uc.dwExtraInfoLength * sizeof *wpath);
        if (plen == 0) wpath[plen++] = L'/';
        wpath[plen] = 0;
    }
    wproxy = upd_proxy_wide(url);
    session = WinHttpOpen(UPD_WLIT(UPD_UA),
                          wproxy ? WINHTTP_ACCESS_TYPE_NAMED_PROXY : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                          wproxy ? wproxy : WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) goto fail_connect;
    (void)WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
    if (wproxy) {
        WINHTTP_PROXY_INFO info;
        info.dwAccessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
        info.lpszProxy = wproxy;
        info.lpszProxyBypass = WINHTTP_NO_PROXY_BYPASS;
        (void)WinHttpSetOption(session, WINHTTP_OPTION_PROXY, &info, sizeof info);
    }
    (void)WinHttpSetTimeouts(session, 8000, 8000, 8000, 15000);
    connect = WinHttpConnect(session, whost, uc.nPort, 0);
    if (!connect) goto fail_connect;
    request = WinHttpOpenRequest(connect, L"GET", wpath, NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request) goto fail_connect;
    if (strncmp(url, "https://api.github.com/", 23) == 0)
        wheaders = upd_wide("Accept: application/vnd.github+json\r\n"
                            "X-GitHub-Api-Version: 2022-11-28\r\n"
                            "User-Agent: " UPD_UA "\r\n");
    else
        wheaders = upd_wide("Accept: */*\r\nUser-Agent: " UPD_UA "\r\n");
    if (!wheaders) goto oom;
    {
        DWORD hlen = (DWORD)-1L;
        if (!WinHttpSendRequest(request, wheaders, hlen, WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
            goto fail_connect;
    }
    if (!WinHttpReceiveResponse(request, NULL)) goto fail_connect;
    {
        DWORD status = 0, sz = sizeof status;
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                                 WINHTTP_NO_HEADER_INDEX)) {
            upd_err(err, err_cap, "could not check for updates");
            goto done;
        }
        if (status != 200) {
            if (status == 403) {
                WCHAR remw[32];
                DWORD rsz = sizeof remw;
                memset(remw, 0, sizeof remw);
                if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM,
                                        L"X-RateLimit-Remaining", remw, &rsz,
                                        WINHTTP_NO_HEADER_INDEX) &&
                    (remw[0] == L'0' || remw[0] == 0)) {
                    upd_err(err, err_cap, "GitHub API rate limit exceeded (HTTP 403)");
                    goto done;
                }
            }
            upd_err(err, err_cap, "server returned HTTP %lu", (unsigned long)status);
            goto done;
        }
    }
    {
        DWORD clen = 0, sz = sizeof clen;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &clen, &sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            total = (unsigned long long)clen;
        }
    }
    if (total > max_bytes) {
        upd_err(err, err_cap, "the update download is too large");
        goto done;
    }
    if (progress && progress(progress_user, 0, total) != 0) {
        upd_err(err, err_cap, "cancelled");
        goto done;
    }
    for (;;) {
        unsigned char chunk[16384];
        DWORD got = 0;
        size_t need;
        if (cancelled && cancelled(cancel_user)) {
            upd_err(err, err_cap, "cancelled");
            goto done;
        }
        if (!WinHttpReadData(request, chunk, (DWORD)sizeof chunk, &got)) {
            upd_err(err, err_cap, "could not check for updates");
            goto done;
        }
        if (got == 0) break;
        if ((unsigned long long)got_total + (unsigned long long)got > max_bytes) {
            upd_err(err, err_cap, "the update download is too large");
            goto done;
        }
        need = got_total + (size_t)got;
        if (need > cap) {
            size_t next = cap ? cap * 2 : 16384;
            unsigned char *grown;
            while (next < need) next *= 2;
            grown = (unsigned char *)realloc(buf, next);
            if (!grown) goto oom;
            buf = grown;
            cap = next;
        }
        memcpy(buf + got_total, chunk, got);
        got_total += (size_t)got;
        if (progress && progress(progress_user, (unsigned long long)got_total, total) != 0) {
            upd_err(err, err_cap, "cancelled");
            goto done;
        }
    }
    *data = buf;
    *len = got_total;
    buf = NULL;
    ok = 1;
    goto done;

oom:
    upd_err(err, err_cap, "out of memory");
    goto done;
fail_connect:
    upd_err(err, err_cap, "cannot connect to the update server");
done:
    free(buf);
    if (request) WinHttpCloseHandle(request);
    if (connect) WinHttpCloseHandle(connect);
    if (session) WinHttpCloseHandle(session);
    free(wheaders);
    free(wpath);
    free(whost);
    free(wproxy);
    free(wurl);
    return ok ? 0 : -1;
}
#else
int yamd_update_get_http(void *user, const char *url, unsigned long long max_bytes,
                         yamd_update_progress_fn progress, void *progress_user,
                         yamd_update_cancel_fn cancelled, void *cancel_user,
                         unsigned char **data, size_t *len, char *err, size_t err_cap) {
    (void)user;
    (void)url;
    (void)max_bytes;
    (void)progress;
    (void)progress_user;
    (void)cancelled;
    (void)cancel_user;
    if (data) *data = NULL;
    if (len) *len = 0;
    upd_err(err, err_cap, "updates are not available on this platform");
    return -1;
}
#endif

/* ---- check / download / verify ------------------------------------------- */

/* Bounded substring search so untrusted response bytes need no NUL. */
static const char *upd_find_n(const char *s, size_t n, const char *pat) {
    size_t pn = strlen(pat), i;
    if (pn == 0 || n < pn) return NULL;
    for (i = 0; i <= n - pn; i++) {
        if (memcmp(s + i, pat, pn) == 0) return s + i;
    }
    return NULL;
}

static int upd_tag_char_ok(char c) {
    return isalnum((unsigned char)c) || c == '.' || c == '_' || c == '-' || c == '+';
}

static int upd_web_tag_valid(const char *tag) {
    size_t n, i;
    const char *v;
    if (!tag || !tag[0]) return 0;
    n = strlen(tag);
    if (n < 2 || n >= YAMD_UPDATE_VERSION_MAX) return 0;
    for (i = 0; i < n; i++) {
        if (!upd_tag_char_ok(tag[i])) return 0;
    }
    v = tag;
    if (*v == 'v' || *v == 'V') v++;
    return upd_is_digit(v[0]);
}

static int upd_extract_web_tag(const char *html, size_t len,
                               char *tag, size_t cap) {
    static const char *keys[] = { "releases/expanded_assets/", "/releases/tag/" };
    size_t k;
    if (!html || cap < YAMD_UPDATE_VERSION_MAX) return 0;
    tag[0] = '\0';
    for (k = 0; k < 2; k++) {
        const char *hit = upd_find_n(html, len, keys[k]);
        if (hit) {
            size_t tlen, off = strlen(keys[k]);
            const char *start = hit + off;
            size_t avail = len - (size_t)(start - html);
            for (tlen = 0; tlen < avail; tlen++) {
                if (!upd_tag_char_ok(start[tlen])) break;
            }
            if (tlen >= 2 && tlen < cap) {
                char cand[YAMD_UPDATE_VERSION_MAX];
                memcpy(cand, start, tlen);
                cand[tlen] = '\0';
                if (upd_web_tag_valid(cand)) {
                    snprintf(tag, cap, "%s", cand);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int upd_hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

/* Finds the `sha256:<64 hex>` digest label inside [p, end). */
static void upd_sha_in_span(const char *p, const char *end, char out[65]) {
    size_t i;
    out[0] = '\0';
    if (end <= p) return;
    while ((size_t)(end - p) >= 71) {
        const char *hit = upd_find_n(p, (size_t)(end - p), "sha256:");
        if (!hit) return;
        p = hit + 7;
        for (i = 0; i < 64; i++) {
            if (p + (size_t)i >= end || !upd_hex_digit(p[i])) break;
            out[i] = p[i] >= 'A' && p[i] <= 'F' ? (char)(p[i] - 'A' + 'a') : p[i];
        }
        if (i == 64) {
            out[64] = '\0';
            return;
        }
        out[0] = '\0';
    }
}

static int upd_safe_asset_name(const char *s, size_t n) {
    size_t i;
    if (n < 5 || n >= YAMD_UPDATE_NAME_MAX) return 0;
    if (s[n - 4] != '.' ||
        tolower((unsigned char)s[n - 3]) != 'e' ||
        tolower((unsigned char)s[n - 2]) != 'x' ||
        tolower((unsigned char)s[n - 1]) != 'e')
        return 0;
    if (s[0] == '.') return 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || s[i] == '.' || s[i] == '_' || s[i] == '-')) return 0;
    }
    return 1;
}

int yamd_update_parse_assets_html(const char *html, size_t len, const char *tag,
                                  yamd_update_info *out, char *err, size_t err_cap) {
    static const char prefix_rel[] = "/lichuhui/YaMD/releases/download/";
    static const char prefix_abs[] = "https://github.com/lichuhui/YaMD/releases/download/";
    char setup_name[YAMD_UPDATE_NAME_MAX] = "", exe_name[YAMD_UPDATE_NAME_MAX] = "";
    char setup_url[YAMD_UPDATE_URL_MAX] = "", exe_url[YAMD_UPDATE_URL_MAX] = "";
    char setup_sha[65] = "", exe_sha[65] = "";
    int has_setup = 0, has_exe = 0;
    const char *cur, *end;

    if (err && err_cap) err[0] = '\0';
    if (!html || !out || !upd_web_tag_valid(tag)) {
        upd_err(err, err_cap, "invalid update information");
        return 0;
    }
    if (len > YAMD_UPDATE_MAX_JSON) {
        upd_err(err, err_cap, "the update response is too large");
        return 0;
    }
    memset(out, 0, sizeof *out);
    snprintf(out->tag, sizeof out->tag, "%s", tag);
    snprintf(out->version, sizeof out->version, "%s",
             (tag[0] == 'v' || tag[0] == 'V') ? tag + 1 : tag);
    snprintf(out->release_url, sizeof out->release_url,
             "https://github.com/lichuhui/YaMD/releases/tag/%s", tag);

    cur = html;
    end = html + len;
    while ((size_t)(end - cur) > 8) {
        const char *h = upd_find_n(cur, (size_t)(end - cur), "href=");
        const char *val, *vend, *scan_end, *next_tag, *next_href;
        char url[YAMD_UPDATE_URL_MAX], name[YAMD_UPDATE_NAME_MAX], sha[65];
        size_t href_len, nlen;
        int is_abs, is_setup;
        if (!h) break;
        val = h + 5;
        if (val >= end) break;
        if (*val != '"' && *val != '\'') {
            cur = val;
            continue;
        }
        {
            const char *q = (const char *)memchr(val + 1, *val, (size_t)(end - (val + 1)));
            if (!q) break;
            vend = q;
        }
        href_len = (size_t)(vend - val) - 1;
        val++;
        cur = vend + 1;
        if (href_len == 0 || href_len >= sizeof url) continue;
        memcpy(url, val, href_len);
        url[href_len] = '\0';
        if (href_len >= sizeof prefix_abs - 1 &&
            memcmp(url, prefix_abs, sizeof prefix_abs - 1) == 0) {
            is_abs = 1;
        } else if (href_len >= sizeof prefix_rel - 1 &&
                   memcmp(url, prefix_rel, sizeof prefix_rel - 1) == 0) {
            is_abs = 0;
        } else {
            continue;
        }
        /* Path is <fixed prefix>/<tag>/<single safe filename>. */
        {
            const char *slash = strrchr(url, '/');
            const char *seg = url + (is_abs ? sizeof prefix_abs - 1 : sizeof prefix_rel - 1);
            size_t seg_len;
            if (!slash || slash <= seg) continue;
            seg_len = (size_t)(slash - seg);
            if (seg_len != strlen(tag) || memcmp(seg, tag, seg_len) != 0) continue;
            nlen = strlen(slash + 1);
            if (!upd_safe_asset_name(slash + 1, nlen)) continue;
            memcpy(name, slash + 1, nlen);
            name[nlen] = '\0';
        }
        if (!is_abs) {
            char full[YAMD_UPDATE_URL_MAX];
            int n = snprintf(full, sizeof full, "https://github.com%s", url);
            if (n <= 0 || (size_t)n >= sizeof url) continue;
            snprintf(url, sizeof url, "%s", full);
        }

        /* The digest label sits in the same asset row, before the next <li>. */
        scan_end = end;
        next_tag = upd_find_n(vend + 1, (size_t)(end - (vend + 1)), "<li");
        if (next_tag && next_tag < scan_end) scan_end = next_tag;
        next_href = upd_find_n(vend + 1, (size_t)(end - (vend + 1)), "href=");
        if (next_href && next_href < scan_end) scan_end = next_href;
        if ((size_t)(scan_end - (vend + 1)) > 8192) scan_end = vend + 1 + 8192;
        upd_sha_in_span(vend + 1, scan_end, sha);

        is_setup = upd_ci_ends_with(name, "setup.exe");
        if (is_setup) {
            if (!has_setup) {
                has_setup = 1;
                snprintf(setup_name, sizeof setup_name, "%s", name);
                snprintf(setup_url, sizeof setup_url, "%s", url);
                snprintf(setup_sha, sizeof setup_sha, "%s", sha);
            }
        } else if (!has_exe) {
            has_exe = 1;
            snprintf(exe_name, sizeof exe_name, "%s", name);
            snprintf(exe_url, sizeof exe_url, "%s", url);
            snprintf(exe_sha, sizeof exe_sha, "%s", sha);
        }
    }
    if (has_setup || has_exe) {
        out->has_asset = 1;
        snprintf(out->asset_name, sizeof out->asset_name, "%s",
                 has_setup ? setup_name : exe_name);
        snprintf(out->asset_url, sizeof out->asset_url, "%s",
                 has_setup ? setup_url : exe_url);
        snprintf(out->asset_sha256, sizeof out->asset_sha256, "%s",
                 has_setup ? setup_sha : exe_sha);
        out->asset_size = 0; /* Page prints only a rounded size; SHA-256 verifies. */
    }
    return 1;
}

int yamd_update_check(const yamd_update_net *net, yamd_update_info *out,
                      char *err, size_t err_cap) {
    yamd_update_get_fn get = net && net->get ? net->get : yamd_update_get_http;
    void *user = net ? net->user : NULL;
    unsigned char *data = NULL;
    size_t len = 0;
    char e[256];
    int ok;

    e[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!out) {
        upd_err(err, err_cap, "invalid update information");
        return 0;
    }
    if (get(user, YAMD_UPDATE_API_URL, YAMD_UPDATE_MAX_JSON, NULL, NULL, NULL, NULL, &data, &len,
            e, sizeof e) != 0) {
        free(data);
        /* Anonymous API quota is shared per egress IP; on 403 resolve the
         * release through github.com web pages (no REST quota), which still
         * provide download URLs and SHA-256 digests for verified downloads. */
        if (e[0] && strstr(e, "HTTP 403") != NULL) {
            unsigned char *wdata = NULL, *adata = NULL;
            size_t wlen = 0, alen = 0;
            char tag[YAMD_UPDATE_VERSION_MAX], expanded_url[256], fe[256];
            fe[0] = '\0';
            if (get(user, YAMD_UPDATE_LATEST_WEB_URL, YAMD_UPDATE_MAX_JSON, NULL, NULL,
                    NULL, NULL, &wdata, &wlen, fe, sizeof fe) == 0 &&
                upd_extract_web_tag((const char *)wdata, wlen, tag, sizeof tag)) {
                int n = snprintf(expanded_url, sizeof expanded_url,
                                 "https://github.com/lichuhui/YaMD/releases/expanded_assets/%s",
                                 tag);
                if (n > 0 && (size_t)n < sizeof expanded_url &&
                    get(user, expanded_url, YAMD_UPDATE_MAX_JSON, NULL, NULL, NULL, NULL,
                        &adata, &alen, fe, sizeof fe) == 0) {
                    ok = yamd_update_parse_assets_html((const char *)adata, alen, tag,
                                                      out, err, err_cap);
                    free(wdata);
                    free(adata);
                    return ok;
                }
            }
            free(wdata);
            free(adata);
        }
        if (e[0]) {
            if (err && err_cap) snprintf(err, err_cap, "%s", e);
        } else {
            upd_err(err, err_cap, "could not check for updates");
        }
        return 0;
    }
    ok = yamd_update_parse(data ? (const char *)data : "", len, out, err, err_cap);
    free(data);
    return ok;
}

static int upd_mkdir_p(const char *path) {
    char buf[1200];
    size_t len, i;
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
        char sep;
        if (buf[i] != '/' && buf[i] != '\\') continue;
        sep = buf[i];
        buf[i] = '\0';
        if (buf[0] && !yamd_path_is_dir(buf)) (void)yamd_path_mkdir(buf);
        buf[i] = sep;
    }
    if (!yamd_path_is_dir(buf)) (void)yamd_path_mkdir(buf);
    return yamd_path_is_dir(path);
}

int yamd_update_download(const yamd_update_net *net, const yamd_update_info *info,
                         const char *dest,
                         yamd_update_progress_fn progress, void *progress_user,
                         yamd_update_cancel_fn cancelled, void *cancel_user,
                         char *err, size_t err_cap) {
    yamd_update_get_fn get = net && net->get ? net->get : yamd_update_get_http;
    void *user = net ? net->user : NULL;
    unsigned char *data = NULL;
    size_t len = 0;
    char e[256], hex[65], temp[1300], dir[1200];
    const char *slash;
    FILE *f;
    size_t wrote;
    int ok = 0;

    e[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!info || !info->asset_url[0] || !dest || !dest[0]) {
        upd_err(err, err_cap, "no installer is available for this release");
        return 0;
    }
    if (!info->asset_sha256[0]) {
        upd_err(err, err_cap, "the update has no checksum");
        return 0;
    }
    if (info->asset_size > YAMD_UPDATE_MAX_ASSET) {
        upd_err(err, err_cap, "the update download is too large");
        return 0;
    }
    if (get(user, info->asset_url, YAMD_UPDATE_MAX_ASSET, progress, progress_user, cancelled,
            cancel_user, &data, &len, e, sizeof e) != 0) {
        if ((cancelled && cancelled(cancel_user)) || (e[0] && strcmp(e, "cancelled") == 0))
            upd_err(err, err_cap, "cancelled");
        else if (e[0]) {
            if (err && err_cap) snprintf(err, err_cap, "%s", e);
        } else
            upd_err(err, err_cap, "the update download failed");
        free(data);
        return 0;
    }
    if (cancelled && cancelled(cancel_user)) {
        upd_err(err, err_cap, "cancelled");
        free(data);
        return 0;
    }
    if (len == 0 || (info->asset_size > 0 && (unsigned long long)len != info->asset_size)) {
        upd_err(err, err_cap, "the downloaded update has an unexpected size");
        goto done;
    }
    yamd_sha256_hex(data, len, hex);
    if (strcmp(hex, info->asset_sha256) != 0) {
        upd_err(err, err_cap, "the downloaded update failed verification");
        goto done;
    }
    slash = strrchr(dest, '/');
    if (!slash) slash = strrchr(dest, '\\');
    if (slash) {
        size_t dlen = (size_t)(slash - dest);
        if (dlen >= sizeof dir) {
            upd_err(err, err_cap, "cannot save the update");
            goto done;
        }
        memcpy(dir, dest, dlen);
        dir[dlen] = '\0';
        if (dir[0] && !upd_mkdir_p(dir)) {
            upd_err(err, err_cap, "cannot save the update");
            goto done;
        }
    }
    if (snprintf(temp, sizeof temp, "%s.part", dest) >= (int)sizeof temp) {
        upd_err(err, err_cap, "cannot save the update");
        goto done;
    }
    f = yamd_path_fopen(temp, "wb");
    if (!f) {
        upd_err(err, err_cap, "cannot save the update");
        goto done;
    }
    wrote = fwrite(data, 1, len, f);
    if (fclose(f) != 0 || wrote != len) {
        (void)yamd_path_remove(temp);
        upd_err(err, err_cap, "cannot save the update");
        goto done;
    }
    if (yamd_path_replace(temp, dest) != 0) {
        (void)yamd_path_remove(temp);
        upd_err(err, err_cap, "cannot save the update");
        goto done;
    }
    if (progress) (void)progress(progress_user, (unsigned long long)len, (unsigned long long)len);
    ok = 1;
done:
    free(data);
    return ok;
}

int yamd_update_verify_file(const char *path, const yamd_update_info *info,
                            char *err, size_t err_cap) {
    yamd_path_stat_info st;
    yamd_sha256_ctx ctx;
    FILE *f;
    unsigned char buf[65536];
    char hex[65];
    size_t got;

    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0] || !info) {
        upd_err(err, err_cap, "the update file is missing");
        return 0;
    }
    if (!info->asset_sha256[0]) {
        upd_err(err, err_cap, "the update has no checksum");
        return 0;
    }
    if (yamd_path_stat(path, &st) != 0 || st.is_dir) {
        upd_err(err, err_cap, "the update file is missing");
        return 0;
    }
    if (info->asset_size > 0 && st.size != (uint64_t)info->asset_size) {
        upd_err(err, err_cap, "the downloaded update has an unexpected size");
        return 0;
    }
    f = yamd_path_fopen(path, "rb");
    if (!f) {
        upd_err(err, err_cap, "the update file is missing");
        return 0;
    }
    yamd_sha256_init(&ctx);
    while ((got = fread(buf, 1, sizeof buf, f)) > 0) yamd_sha256_update(&ctx, buf, got);
    if (ferror(f)) {
        fclose(f);
        upd_err(err, err_cap, "cannot verify the update file");
        return 0;
    }
    fclose(f);
    yamd_sha256_final(&ctx, hex);
    if (strcmp(hex, info->asset_sha256) != 0) {
        upd_err(err, err_cap, "the downloaded update failed verification");
        return 0;
    }
    return 1;
}

int yamd_update_download_path(const char *config_path, const yamd_update_info *info,
                              char *out, size_t cap) {
    char name[YAMD_UPDATE_NAME_MAX];
    const char *slash;
    size_t n = 0, dlen, i;
    int sep;
    char sepchar;
    if (!config_path || !config_path[0] || !info || !out || cap == 0) return 0;
    for (i = 0; info->asset_name[i] && n + 1 < sizeof name; i++) {
        unsigned char c = (unsigned char)info->asset_name[i];
        if (isalnum(c) || c == '.' || c == '_' || c == '-')
            name[n++] = (char)c;
        else if (c == '/' || c == '\\')
            n = 0; /* keep the base name only */
    }
    name[n] = '\0';
    if (n == 0 || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        char base[128];
        size_t bn = 0;
        if (!info->version[0]) return 0;
        for (i = 0; info->version[i] && bn + 1 < sizeof base; i++) {
            unsigned char c = (unsigned char)info->version[i];
            if (isalnum(c) || c == '.' || c == '_' || c == '-') base[bn++] = (char)c;
        }
        base[bn] = '\0';
        if (bn) snprintf(name, sizeof name, "update-%s.exe", base);
        else snprintf(name, sizeof name, "%s", "update-setup.exe");
    }
    slash = NULL;
    for (i = 0; config_path[i]; i++)
        if (config_path[i] == '/' || config_path[i] == '\\') slash = config_path + i;
    if (!slash) {
        if (snprintf(out, cap, "updates/%s", name) >= (int)cap) return 0;
        return 1;
    }
    sepchar = *slash == '\\' ? '\\' : '/';
    dlen = (size_t)(slash - config_path);
    sep = (dlen == 0 || (config_path[dlen - 1] != '/' && config_path[dlen - 1] != '\\')) ? 1 : 0;
    if (sep) {
        if (snprintf(out, cap, "%.*s%cupdates%c%s", (int)dlen, config_path, sepchar, sepchar,
                     name) >= (int)cap)
            return 0;
    } else {
        if (snprintf(out, cap, "%.*supdates%c%s", (int)dlen, config_path, sepchar, name) >=
            (int)cap)
            return 0;
    }
    return 1;
}

/* ---- launching the installer after exit -------------------------------- */

#if defined(_WIN32)

static int upd_ps_append(wchar_t *out, size_t cap, size_t *used, const wchar_t *lit) {
    size_t n = wcslen(lit);
    if (*used + n + 1 > cap) return 0;
    memcpy(out + *used, lit, (n + 1) * sizeof(wchar_t));
    *used += n;
    return 1;
}

/* Appends `s` as a single-quoted literal, doubling embedded quotes. */
static int upd_ps_quote(wchar_t *out, size_t cap, size_t *used, const wchar_t *s) {
    const wchar_t *p;
    int ok = 1;
    if (!s) return 0;
    if (*used + 3 >= cap) return 0;
    out[(*used)++] = L'\'';
    for (p = s; *p && ok; p++) {
        if (*p == L'\'') {
            if (*used + 2 >= cap) {
                ok = 0;
                break;
            }
            out[(*used)++] = L'\'';
        }
        if (*used + 1 >= cap) {
            ok = 0;
            break;
        }
        out[(*used)++] = *p;
    }
    if (!ok) {
        out[*used] = L'\0';
        return 0;
    }
    out[(*used)++] = L'\'';
    out[*used] = L'\0';
    return 1;
}

int yamd_update_apply(const char *installer, char *err, size_t err_cap) {
    wchar_t script[MAX_PATH + 64];
    wchar_t tmp[MAX_PATH + 1];
    wchar_t sysdir[MAX_PATH + 1];
    wchar_t ps[MAX_PATH + 64];
    wchar_t cmd[MAX_PATH * 4];
    wchar_t body[4096];
    wchar_t *winst = NULL;
    size_t used = 0;
    DWORD pid = GetCurrentProcessId(), n, written = 0;
    HANDLE h;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    int ok;
    static const wchar_t bom = 0xFEFF;

    if (!installer || !installer[0] || !upd_ci_ends_with(installer, ".exe") ||
        !yamd_path_exists(installer) || yamd_path_is_dir(installer))
        goto fail;
    winst = upd_wide(installer);
    if (!winst) goto fail;
    n = GetTempPathW(MAX_PATH, tmp);
    if (n == 0 || n >= MAX_PATH || tmp[0] == L'\0') goto fail;
    if (swprintf(script, sizeof script / sizeof script[0], L"%syamd-update-%lu.ps1", tmp,
                 (unsigned long)pid) < 0)
        goto fail;

    /* The helper waits for this process to exit, installs silently, then
     * reopens the installed copy and removes its own script. Paths are
     * embedded as single-quoted literals, so spaces need no escaping. */
    ok = upd_ps_append(body, sizeof body / sizeof body[0], &used,
                       L"$ErrorActionPreference='SilentlyContinue'\n"
                       L"$p=Get-Process -Id ") &&
         swprintf(body + used, sizeof body / sizeof body[0] - used, L"%lu", (unsigned long)pid) > 0;
    if (!ok) goto fail;
    used += wcslen(body + used);
    ok = upd_ps_append(body, sizeof body / sizeof body[0], &used,
                       L" -ErrorAction SilentlyContinue\n"
                       L"if($p){$null=$p.WaitForExit(60000)}\n"
                       L"Start-Sleep -Milliseconds 400\n"
                       L"$r=Start-Process -FilePath ") &&
         upd_ps_quote(body, sizeof body / sizeof body[0], &used, winst) &&
         upd_ps_append(body, sizeof body / sizeof body[0], &used,
                       L" -ArgumentList '/S' -PassThru -Wait\n"
                       L"if($r -ne $null -and $r.ExitCode -eq 0){\n"
                       L"$exe=Join-Path $env:LOCALAPPDATA 'Programs\\YaMD\\yamd.exe'\n"
                       L"if(Test-Path -LiteralPath $exe){Start-Process -FilePath $exe}\n"
                       L"}\n"
                       L"Remove-Item -LiteralPath ") &&
         upd_ps_quote(body, sizeof body / sizeof body[0], &used, script) &&
         upd_ps_append(body, sizeof body / sizeof body[0], &used, L" -Force\n");
    if (!ok) goto fail;
    free(winst);
    winst = NULL;

    /* Windows PowerShell 5.1 reads BOM-less scripts as ANSI, so store UTF-16LE. */
    h = CreateFileW(script, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) goto fail;
    ok = WriteFile(h, &bom, (DWORD)sizeof bom, &written, NULL) &&
         written == (DWORD)sizeof bom &&
         WriteFile(h, body, (DWORD)(used * sizeof(wchar_t)), &written, NULL) &&
         written == (DWORD)(used * sizeof(wchar_t));
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(script);
        goto fail;
    }

    if (GetSystemDirectoryW(sysdir, MAX_PATH) > 0) {
        if (swprintf(ps, sizeof ps / sizeof ps[0],
                     L"%s\\WindowsPowerShell\\v1.0\\powershell.exe", sysdir) < 0 ||
            GetFileAttributesW(ps) == INVALID_FILE_ATTRIBUTES)
            swprintf(ps, sizeof ps / sizeof ps[0], L"powershell.exe");
    } else {
        swprintf(ps, sizeof ps / sizeof ps[0], L"powershell.exe");
    }
    if (swprintf(cmd, sizeof cmd / sizeof cmd[0],
                 L"\"%s\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden "
                 L"-File \"%s\"",
                 ps, script) < 0 ||
        wcslen(cmd) >= sizeof cmd / sizeof cmd[0]) {
        DeleteFileW(script);
        goto fail;
    }

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    memset(&pi, 0, sizeof pi);
    if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 1;
    }
    DeleteFileW(script);

fail:
    free(winst);
    upd_err(err, err_cap, "cannot start the update installer");
    return 0;
}

#else

int yamd_update_apply(const char *installer, char *err, size_t err_cap) {
    (void)installer;
    upd_err(err, err_cap, "updates are not available on this platform");
    return 0;
}

#endif
