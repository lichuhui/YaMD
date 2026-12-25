#include "service/i18n.h"

#include "support/path.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <dirent.h>
#endif

#define I18N_NAME_MAX 64
#define I18N_KEY_MAX 1024
#define I18N_VALUE_MAX 2048
#define I18N_FILE_MAX (1024 * 1024)
#define I18N_PAIRS_MAX 4096
#define I18N_LOCALE_MAX 64

typedef struct i18n_pair {
    const char *src; /* English source string, the message id */
    const char *dst; /* translation in this language */
} i18n_pair;

typedef struct i18n_lang {
    char id[YAMD_I18N_ID_MAX];
    char name[I18N_NAME_MAX];
    int builtin;
    i18n_pair *pairs;
    int pair_count;
} i18n_lang;

/* Built-in Simplified Chinese table, sorted by `src` in byte order. The keys
 * are the English source strings used with YAMD_T() across the UI. */
#include "service/i18n_zh.inc"

static i18n_lang g_langs[YAMD_I18N_MAX_LANGUAGES];
static int g_lang_count;
static int g_current;
static int g_ready;

static void i18n_free_lang(i18n_lang *lang) {
    int i;
    if (!lang || lang->builtin) return;
    for (i = 0; i < lang->pair_count; i++) {
        free((char *)lang->pairs[i].src);
        free((char *)lang->pairs[i].dst);
    }
    free(lang->pairs);
    memset(lang, 0, sizeof *lang);
}

static void i18n_reset(void) {
    int i;
    for (i = 0; i < g_lang_count; i++) {
        if (i < YAMD_I18N_MAX_LANGUAGES) i18n_free_lang(&g_langs[i]);
    }
    memset(g_langs, 0, sizeof g_langs);
    g_lang_count = 0;
    g_current = 0;

    snprintf(g_langs[0].id, sizeof g_langs[0].id, "%s", "en");
    snprintf(g_langs[0].name, sizeof g_langs[0].name, "%s", "English");
    g_langs[0].builtin = 1;

    snprintf(g_langs[1].id, sizeof g_langs[1].id, "%s", "zh-CN");
    snprintf(g_langs[1].name, sizeof g_langs[1].name, "%s", "简体中文");
    g_langs[1].builtin = 1;
    g_langs[1].pairs = (i18n_pair *)k_zh_pairs;
    g_langs[1].pair_count = (int)(sizeof k_zh_pairs / sizeof k_zh_pairs[0]);
    g_lang_count = 2;
    g_ready = 1;
}

void yamd_i18n_init(void) {
    i18n_reset();
}

void yamd_i18n_shutdown(void) {
    i18n_reset();
}

int yamd_i18n_language_count(void) {
    if (!g_ready) i18n_reset();
    return g_lang_count;
}

const char *yamd_i18n_language_id(int index) {
    if (!g_ready) i18n_reset();
    if (index < 0 || index >= g_lang_count) return NULL;
    return g_langs[index].id;
}

const char *yamd_i18n_language_name(int index) {
    if (!g_ready) i18n_reset();
    if (index < 0 || index >= g_lang_count) return NULL;
    return g_langs[index].name;
}

int yamd_i18n_find_language(const char *id) {
    int i;
    if (!g_ready) i18n_reset();
    if (!id || !id[0]) return -1;
    for (i = 0; i < g_lang_count; i++)
        if (strcmp(g_langs[i].id, id) == 0) return i;
    return -1;
}

int yamd_i18n_has_language(const char *id) {
    return yamd_i18n_find_language(id) >= 0;
}

int yamd_i18n_set_language(const char *id) {
    int index = yamd_i18n_find_language(id);
    if (index < 0) return 0;
    g_current = index;
    return 1;
}

const char *yamd_i18n_language(void) {
    if (!g_ready) i18n_reset();
    return g_langs[g_current].id;
}

/* ---- system locale detection ------------------------------------------- */

static int i18n_fold(int c) {
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static int i18n_ci_equal(const char *a, const char *b) {
    while (*a && *b) {
        if (i18n_fold((unsigned char)*a) != i18n_fold((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static const char *i18n_find_ci(const char *id) {
    int i;
    if (!g_ready) i18n_reset();
    if (!id || !id[0]) return NULL;
    for (i = 0; i < g_lang_count; i++)
        if (i18n_ci_equal(g_langs[i].id, id)) return g_langs[i].id;
    return NULL;
}

static int i18n_same_base(const char *id, const char *base) {
    size_t n = 0, i;
    while (id[n] && id[n] != '-' && id[n] != '_') n++;
    if (n == 0 || strlen(base) != n) return 0;
    for (i = 0; i < n; i++)
        if (i18n_fold((unsigned char)id[i]) != i18n_fold((unsigned char)base[i])) return 0;
    return 1;
}

/* Lower-cases a locale tag, turns '_' into '-', and stops before the encoding
 * (".UTF-8") and modifier ("@euro"). Returns 0 when empty, longer than `cap`
 * or not tag-like. "C" and "POSIX" are rejected so they fall back to English. */
static int i18n_normalize_locale(const char *locale, char *out, size_t cap) {
    size_t n = 0;
    const char *p;
    if (!locale || !out || cap < 2) return 0;
    while (*locale == ' ' || *locale == '\t') locale++;
    for (p = locale; *p && *p != '.' && *p != '@'; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ' || c == '\t') {
            const char *q = p;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '\0') break;
            return 0;
        }
        if (c == '_') c = '-';
        c = (unsigned char)i18n_fold(c);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0;
        if (n + 1 >= cap) return 0;
        out[n++] = (char)c;
    }
    out[n] = '\0';
    if (n == 0 || strcmp(out, "c") == 0 || strcmp(out, "posix") == 0) return 0;
    return 1;
}

static int i18n_os_locale(char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t wbuf[LOCALE_NAME_MAX_LENGTH];
    LANGID langid = GetUserDefaultUILanguage();
    int n = 0;
    if (langid != 0)
        n = LCIDToLocaleName(MAKELCID(langid, SORT_DEFAULT), wbuf, LOCALE_NAME_MAX_LENGTH, 0);
    if (n <= 0) n = GetUserDefaultLocaleName(wbuf, LOCALE_NAME_MAX_LENGTH);
    if (n <= 0) return 0;
    return WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, out, (int)cap, NULL, NULL) > 0;
#else
    static const char *const k_vars[] = { "LC_ALL", "LC_MESSAGES", "LANG", NULL };
    int i;
    for (i = 0; k_vars[i]; i++) {
        const char *value = getenv(k_vars[i]);
        if (value && value[0]) {
            snprintf(out, cap, "%s", value);
            return 1;
        }
    }
    return 0;
#endif
}

const char *yamd_i18n_match_locale(const char *locale) {
    char norm[I18N_LOCALE_MAX] = {0}, base[I18N_LOCALE_MAX] = {0};
    const char *hit;
    size_t i, len;
    if (!g_ready) i18n_reset();
    if (!i18n_normalize_locale(locale, norm, sizeof norm)) return NULL;
    hit = i18n_find_ci(norm);
    if (hit) return hit;
    len = strlen(norm);
    for (i = 0; i < len && norm[i] != '-'; i++) base[i] = norm[i];
    base[i] = '\0';
    if (strcmp(base, "zh") == 0) {
        static const char *const k_trad[] = { "zh-tw", "zh-hk", "zh-mo", "zh-hant", NULL };
        int j, trad = 0;
        if (strstr(norm, "hant") || strstr(norm, "-tw") || strstr(norm, "-hk") ||
            strstr(norm, "-mo"))
            trad = 1;
        if (trad) {
            for (j = 0; k_trad[j]; j++) {
                hit = i18n_find_ci(k_trad[j]);
                if (hit) return hit;
            }
        }
        /* Built-in Simplified Chinese is always registered. */
        hit = i18n_find_ci("zh-CN");
        if (hit) return hit;
        return NULL;
    }
    for (i = 0; i < (size_t)g_lang_count; i++)
        if (i18n_same_base(g_langs[i].id, base)) return g_langs[i].id;
    return NULL;
}

const char *yamd_i18n_system_language(void) {
    const char *override = getenv("YAMD_LANG");
    const char *hit;
    char locale[128];
    if (!g_ready) i18n_reset();
    if (override && override[0]) {
        hit = yamd_i18n_match_locale(override);
        return hit ? hit : "en";
    }
    locale[0] = '\0';
    if (i18n_os_locale(locale, sizeof locale)) {
        hit = yamd_i18n_match_locale(locale);
        if (hit) return hit;
    }
    return "en";
}

static int i18n_compare_pairs(const void *a, const void *b) {
    const i18n_pair *pa = (const i18n_pair *)a;
    const i18n_pair *pb = (const i18n_pair *)b;
    return strcmp(pa->src, pb->src);
}

const char *yamd_i18n_tr(const char *msgid) {
    const i18n_lang *lang;
    int lo = 0, hi;
    if (!msgid || !msgid[0]) return msgid ? msgid : "";
    if (!g_ready) i18n_reset();
    lang = &g_langs[g_current];
    if (!lang->pairs || lang->pair_count <= 0) return msgid;
    hi = lang->pair_count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        int cmp = strcmp(msgid, lang->pairs[mid].src);
        if (cmp == 0) return lang->pairs[mid].dst;
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return msgid;
}

/* Error helpers pass a format string; the cancellation sentinel is compared
 * literally by the shell and must never be translated. */
const char *yamd_i18n_tr_error(const char *fmt) {
    if (!fmt) return NULL;
    if (strcmp(fmt, "cancelled") == 0) return fmt;
    return yamd_i18n_tr(fmt);
}

/* ---- language pack JSON reader ------------------------------------------ */

typedef struct i18n_json {
    const char *s;
    size_t len, at;
} i18n_json;

static void ij_skip(i18n_json *j) {
    while (j->at < j->len) {
        unsigned char c = (unsigned char)j->s[j->at];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            j->at++;
        else
            break;
    }
}

static int ij_hex4(i18n_json *j, unsigned *out) {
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

static int ij_buf_put(char **buf, size_t *len, size_t *cap, size_t need) {
    char *next;
    size_t next_cap;
    (void)len;
    if (need <= *cap) return 1;
    next_cap = *cap ? *cap : 64;
    while (next_cap < need) next_cap *= 2;
    next = (char *)realloc(*buf, next_cap);
    if (!next) return 0;
    *buf = next;
    *cap = next_cap;
    return 1;
}

static int ij_buf_cp(char **buf, size_t *len, size_t *cap, unsigned cp) {
    unsigned char tmp[4];
    size_t n = 0, i;
    if (cp < 0x80) {
        tmp[n++] = (unsigned char)cp;
    } else if (cp < 0x800) {
        tmp[n++] = (unsigned char)(0xC0 | (cp >> 6));
        tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        tmp[n++] = (unsigned char)(0xE0 | (cp >> 12));
        tmp[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F));
    } else {
        tmp[n++] = (unsigned char)(0xF0 | (cp >> 18));
        tmp[n++] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
        tmp[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[n++] = (unsigned char)(0x80 | (cp & 0x3F));
    }
    if (!ij_buf_put(buf, len, cap, *len + n + 1)) return 0;
    for (i = 0; i < n; i++) (*buf)[(*len)++] = (char)tmp[i];
    return 1;
}

/* Parses a JSON string into an allocated buffer (always NUL-terminated). */
static int ij_string(i18n_json *j, char **out, size_t *out_len) {
    char *buf = NULL;
    size_t len = 0, cap = 0;
    if (j->at >= j->len || j->s[j->at] != '"') return 0;
    j->at++;
    while (j->at < j->len) {
        unsigned char c = (unsigned char)j->s[j->at++];
        if (c == '"') {
            if (!ij_buf_put(&buf, &len, &cap, len + 1)) {
                free(buf);
                return 0;
            }
            buf[len] = '\0';
            if (out)
                *out = buf;
            else
                free(buf);
            if (out_len) *out_len = len;
            return 1;
        }
        if (c < 0x20) {
            free(buf);
            return 0;
        }
        if (c == '\\') {
            unsigned cp = 0;
            if (j->at >= j->len) {
                free(buf);
                return 0;
            }
            c = (unsigned char)j->s[j->at++];
            switch (c) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': cp = '\b'; break;
            case 'f': cp = '\f'; break;
            case 'n': cp = '\n'; break;
            case 'r': cp = '\r'; break;
            case 't': cp = '\t'; break;
            case 'u': {
                unsigned hi = 0;
                if (!ij_hex4(j, &hi)) {
                    free(buf);
                    return 0;
                }
                if (hi >= 0xD800 && hi <= 0xDBFF && j->at + 2 <= j->len &&
                    j->s[j->at] == '\\' && j->s[j->at + 1] == 'u') {
                    unsigned lo = 0;
                    j->at += 2;
                    if (!ij_hex4(j, &lo) || lo < 0xDC00 || lo > 0xDFFF) {
                        free(buf);
                        return 0;
                    }
                    cp = 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
                } else {
                    cp = hi;
                }
                if (!ij_buf_cp(&buf, &len, &cap, cp)) {
                    free(buf);
                    return 0;
                }
                continue;
            }
            default:
                free(buf);
                return 0;
            }
            if (!ij_buf_put(&buf, &len, &cap, len + 2)) {
                free(buf);
                return 0;
            }
            buf[len++] = (char)cp;
            continue;
        }
        if (!ij_buf_put(&buf, &len, &cap, len + 2)) {
            free(buf);
            return 0;
        }
        buf[len++] = (char)c;
    }
    free(buf);
    return 0;
}

static int ij_skip_value(i18n_json *j, int depth);

static int ij_skip_container(i18n_json *j, char open, char close, int depth) {
    if (depth > 32) return 0;
    j->at++;
    ij_skip(j);
    if (j->at < j->len && j->s[j->at] == close) {
        j->at++;
        return 1;
    }
    for (;;) {
        ij_skip(j);
        if (open == '{') {
            if (!ij_string(j, NULL, NULL)) return 0;
            ij_skip(j);
            if (j->at >= j->len || j->s[j->at] != ':') return 0;
            j->at++;
            ij_skip(j);
        }
        if (!ij_skip_value(j, depth + 1)) return 0;
        ij_skip(j);
        if (j->at < j->len && j->s[j->at] == ',') {
            j->at++;
            ij_skip(j);
            if (j->at < j->len && j->s[j->at] == close) {
                j->at++;
                return 1;
            }
            continue;
        }
        if (j->at < j->len && j->s[j->at] == close) {
            j->at++;
            return 1;
        }
        return 0;
    }
}

static int ij_skip_value(i18n_json *j, int depth) {
    ij_skip(j);
    if (j->at >= j->len) return 0;
    if (j->s[j->at] == '"') return ij_string(j, NULL, NULL);
    if (j->s[j->at] == '{') return ij_skip_container(j, '{', '}', depth);
    if (j->s[j->at] == '[') return ij_skip_container(j, '[', ']', depth);
    if (j->at + 4 <= j->len && strncmp(j->s + j->at, "true", 4) == 0) {
        j->at += 4;
        return 1;
    }
    if (j->at + 5 <= j->len && strncmp(j->s + j->at, "false", 5) == 0) {
        j->at += 5;
        return 1;
    }
    if (j->at + 4 <= j->len && strncmp(j->s + j->at, "null", 4) == 0) {
        j->at += 4;
        return 1;
    }
    {
        size_t start = j->at;
        if (j->s[j->at] == '-') j->at++;
        while (j->at < j->len &&
               (isdigit((unsigned char)j->s[j->at]) || j->s[j->at] == '.' ||
                j->s[j->at] == 'e' || j->s[j->at] == 'E' || j->s[j->at] == '+' ||
                j->s[j->at] == '-'))
            j->at++;
        return j->at > start;
    }
}

static void ij_free_pairs(i18n_pair *pairs, int count) {
    int i;
    for (i = 0; i < count; i++) {
        free((char *)pairs[i].src);
        free((char *)pairs[i].dst);
    }
    free(pairs);
}

static int ij_push_pair(i18n_pair **pairs, int *count, int *cap, char *src, char *dst) {
    if (*count >= I18N_PAIRS_MAX) return 0;
    if (*count >= *cap) {
        int next = *cap ? *cap * 2 : 32;
        i18n_pair *grown = (i18n_pair *)realloc(*pairs, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        *pairs = grown;
        *cap = next;
    }
    (*pairs)[*count].src = src;
    (*pairs)[*count].dst = dst;
    (*count)++;
    return 1;
}

static int ij_parse_strings(i18n_json *j, i18n_pair **pairs, int *count) {
    int cap = 0;
    ij_skip(j);
    if (j->at >= j->len || j->s[j->at] != '{') return 0;
    j->at++;
    for (;;) {
        char *key = NULL, *val = NULL;
        size_t klen = 0, vlen = 0;
        ij_skip(j);
        if (j->at < j->len && j->s[j->at] == '}') {
            j->at++;
            return 1;
        }
        if (!ij_string(j, &key, &klen)) goto fail;
        ij_skip(j);
        if (j->at >= j->len || j->s[j->at] != ':') goto fail;
        j->at++;
        ij_skip(j);
        if (!ij_string(j, &val, &vlen)) goto fail;
        if (klen == 0 || klen > I18N_KEY_MAX || vlen > I18N_VALUE_MAX) goto fail;
        {
            size_t i;
            for (i = 0; i < vlen; i++)
                if ((unsigned char)val[i] < 0x20) goto fail;
        }
        if (!ij_push_pair(pairs, count, &cap, key, val)) goto fail;
        key = NULL;
        val = NULL;
        ij_skip(j);
        if (j->at < j->len && j->s[j->at] == ',') {
            j->at++;
            ij_skip(j);
            if (j->at < j->len && j->s[j->at] == '}') {
                j->at++;
                return 1;
            }
            continue;
        }
        if (j->at < j->len && j->s[j->at] == '}') {
            j->at++;
            return 1;
        }
        goto fail;
    fail:
        free(key);
        free(val);
        return 0;
    }
}

/* Parses one pack file. Returns 1 with allocated fields on success. */
static int ij_parse_pack(const char *data, size_t len, char **id_out, char **name_out,
                         i18n_pair **pairs_out, int *count_out) {
    i18n_json j;
    char *id = NULL, *name = NULL;
    i18n_pair *pairs = NULL;
    int count = 0;
    int ok = 0;

    j.s = data;
    j.len = len;
    j.at = 0;
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF)
        j.at = 3;
    ij_skip(&j);
    if (j.at >= j.len || j.s[j.at] != '{') goto done;
    j.at++;
    for (;;) {
        char *key = NULL;
        size_t klen = 0, vlen = 0;
        ij_skip(&j);
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        if (!ij_string(&j, &key, &klen)) goto done;
        ij_skip(&j);
        if (j.at >= j.len || j.s[j.at] != ':') {
            free(key);
            goto done;
        }
        j.at++;
        ij_skip(&j);
        if (klen == 2 && strcmp(key, "id") == 0) {
            free(id);
            id = NULL;
            if (!ij_string(&j, &id, &vlen)) {
                free(key);
                goto done;
            }
        } else if (klen == 4 && strcmp(key, "name") == 0) {
            free(name);
            name = NULL;
            if (!ij_string(&j, &name, &vlen)) {
                free(key);
                goto done;
            }
        } else if (klen == 7 && strcmp(key, "strings") == 0) {
            i18n_pair *parsed = NULL;
            int parsed_count = 0;
            if (pairs) {
                ij_free_pairs(pairs, count);
                pairs = NULL;
                count = 0;
            }
            if (!ij_parse_strings(&j, &parsed, &parsed_count)) {
                ij_free_pairs(parsed, parsed_count);
                free(key);
                goto done;
            }
            pairs = parsed;
            count = parsed_count;
        } else if (!ij_skip_value(&j, 0)) {
            free(key);
            goto done;
        }
        free(key);
        ij_skip(&j);
        if (j.at < j.len && j.s[j.at] == ',') {
            j.at++;
            ij_skip(&j);
            if (j.at < j.len && j.s[j.at] == '}') {
                j.at++;
                break;
            }
            continue;
        }
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        goto done;
    }
    ij_skip(&j);
    if (j.at != j.len) goto done;
    if (!id || !name) goto done;
    {
        /* id: 1..31 bytes of [A-Za-z0-9_.-]; name: 1..63 printable bytes. */
        size_t i, ilen = strlen(id), nlen = strlen(name);
        if (ilen == 0 || ilen >= YAMD_I18N_ID_MAX) goto done;
        for (i = 0; i < ilen; i++) {
            unsigned char c = (unsigned char)id[i];
            if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) goto done;
        }
        if (nlen == 0 || nlen >= I18N_NAME_MAX) goto done;
        for (i = 0; i < nlen; i++)
            if ((unsigned char)name[i] < 0x20 || name[i] == 0x7F) goto done;
    }
    /* Sort by source string and drop duplicate keys (first one wins). */
    if (count > 1) {
        int i, out = 0;
        qsort(pairs, (size_t)count, sizeof *pairs, i18n_compare_pairs);
        for (i = 0; i < count; i++) {
            if (out > 0 && strcmp(pairs[out - 1].src, pairs[i].src) == 0) {
                free((char *)pairs[i].src);
                free((char *)pairs[i].dst);
                continue;
            }
            pairs[out++] = pairs[i];
        }
        count = out;
    }
    *id_out = id;
    *name_out = name;
    *pairs_out = pairs;
    *count_out = count;
    id = NULL;
    name = NULL;
    pairs = NULL;
    count = 0;
    ok = 1;
done:
    free(id);
    free(name);
    ij_free_pairs(pairs, count);
    return ok;
}

static int i18n_register_pack(const char *data, size_t len) {
    char *id = NULL, *name = NULL;
    i18n_pair *pairs = NULL;
    int count = 0;
    i18n_lang *lang;
    if (!ij_parse_pack(data, len, &id, &name, &pairs, &count)) return 0;
    if (g_lang_count >= YAMD_I18N_MAX_LANGUAGES || yamd_i18n_find_language(id) >= 0) {
        free(id);
        free(name);
        ij_free_pairs(pairs, count);
        return 0;
    }
    lang = &g_langs[g_lang_count++];
    memset(lang, 0, sizeof *lang);
    snprintf(lang->id, sizeof lang->id, "%s", id);
    snprintf(lang->name, sizeof lang->name, "%s", name);
    lang->builtin = 0;
    lang->pairs = pairs;
    lang->pair_count = count;
    free(id);
    free(name);
    return 1;
}

static char *i18n_read_file(const char *path, size_t *len_out) {
    FILE *f = yamd_path_fopen(path, "rb");
    long size;
    char *data;
    size_t got;
    *len_out = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > I18N_FILE_MAX) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (char *)malloc((size_t)size + 1);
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
    data[size] = '\0';
    *len_out = (size_t)size;
    return data;
}

static int i18n_lang_dir(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    static const char k_suffix[] = "/lang";
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        if (cap < 8) return 0;
        snprintf(out, cap, "./lang");
        return 1;
    }
    n = (size_t)(slash - config_path);
    if (n + sizeof k_suffix > cap) return 0;
    if (n == 0) {
        memcpy(out, k_suffix, sizeof k_suffix);
        return 1;
    }
    memcpy(out, config_path, n);
    memcpy(out + n, k_suffix, sizeof k_suffix);
    return 1;
}

static int i18n_name_compare(const void *a, const void *b) {
    const char *const *pa = (const char *const *)a;
    const char *const *pb = (const char *const *)b;
    return strcmp(*pa, *pb);
}

static int i18n_has_json_ext(const char *name) {
    size_t n = strlen(name);
    char c;
    if (n < 6) return 0;
    if (name[n - 5] != '.') return 0;
    c = name[n - 4];
    if (c != 'j' && c != 'J') return 0;
    return (name[n - 3] == 's' || name[n - 3] == 'S') &&
           (name[n - 2] == 'o' || name[n - 2] == 'O') &&
           (name[n - 1] == 'n' || name[n - 1] == 'N');
}

static int i18n_collect_name(char ***names_io, int *count, int *cap, const char *name) {
    char *copy;
    size_t n;
    if (*count >= *cap) {
        int next = *cap ? *cap * 2 : 8;
        char **grown = (char **)realloc(*names_io, (size_t)next * sizeof **names_io);
        if (!grown) return 0;
        *names_io = grown;
        *cap = next;
    }
    n = strlen(name);
    copy = (char *)malloc(n + 1);
    if (!copy) return 0;
    memcpy(copy, name, n + 1);
    (*names_io)[(*count)++] = copy;
    return 1;
}

int yamd_i18n_load_packs(const char *config_path) {
    char dir[1024], full[1600];
    char **names = NULL;
    int count = 0, cap = 0, i, loaded = 0;
    if (!g_ready) i18n_reset();
    if (!i18n_lang_dir(config_path, dir, sizeof dir)) return 0;
#if defined(_WIN32)
    {
        char pattern[1100], name[512];
        void *h;
        int is_dir = 0;
        if (snprintf(pattern, sizeof pattern, "%s/*", dir) >= (int)sizeof pattern) return 0;
        h = yamd_path_find_first(pattern, name, sizeof name, &is_dir);
        if (!h) return 0;
        do {
            if (!is_dir && strcmp(name, ".") != 0 && strcmp(name, "..") != 0 &&
                i18n_has_json_ext(name)) {
                if (!i18n_collect_name(&names, &count, &cap, name)) break;
            }
        } while (yamd_path_find_next(h, name, sizeof name, &is_dir));
        yamd_path_find_close(h);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *ent;
        if (!d) return 0;
        while ((ent = readdir(d)) != NULL) {
            const char *name = ent->d_name;
            if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
                !i18n_has_json_ext(name))
                continue;
            if (!i18n_collect_name(&names, &count, &cap, name)) break;
        }
        closedir(d);
    }
#endif
    if (count > 1) qsort(names, (size_t)count, sizeof *names, i18n_name_compare);
    for (i = 0; i < count; i++) {
        size_t len = 0;
        char *data;
        if (g_lang_count >= YAMD_I18N_MAX_LANGUAGES) {
            free(names[i]);
            continue;
        }
        if (snprintf(full, sizeof full, "%s/%s", dir, names[i]) < (int)sizeof full) {
            data = i18n_read_file(full, &len);
            if (data) {
                if (i18n_register_pack(data, len)) loaded++;
                free(data);
            }
        }
        free(names[i]);
    }
    free(names);
    return loaded;
}
