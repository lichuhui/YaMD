#include "service/settings.h"
#include "support/path.h"

#include "service/i18n.h"
#include "service/image_export.h"
#include "service/pdf.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

static int settings_dup_into(char *out, size_t cap, const char *s, size_t len) {
    if (!out || cap == 0 || len + 1 > cap) return 0;
    memcpy(out, s, len);
    out[len] = '\0';
    return 1;
}

void yamd_settings_defaults(yamd_settings *settings) {
    if (!settings) return;
    memset(settings, 0, sizeof *settings);
    settings->remote_images = 0;
    settings->cache_dir[0] = '\0';
    settings->auto_save_interval = 300;
    settings->restore_session = 1;
    settings->auto_update = 0;
    /* Default interface language: whatever the current system asks for
     * (YAMD_LANG or the OS UI locale mapped to an installed language, English
     * when nothing matches). A saved ui_language in config.jsonc overrides it. */
    snprintf(settings->ui_language, sizeof settings->ui_language, "%s",
             yamd_i18n_system_language());
    settings->dark_mode = 0;
    settings->font_size = YAMD_FONT_SIZE_DEFAULT;
    settings->font_family[0] = '\0';
    settings->content_width = YAMD_CONTENT_WIDTH_DEFAULT;
    settings->show_status_bar = 1;
    snprintf(settings->light_theme, sizeof settings->light_theme, "%s", "github");
    snprintf(settings->dark_theme, sizeof settings->dark_theme, "%s", "night");
    settings->default_eol = YAMD_DEFAULT_EOL_LF;
    settings->auto_pair_brackets = 1;
    settings->auto_pair_markdown = 1;
    settings->smart_quotes = 0;
    settings->smart_dashes = 0;
    settings->code_highlight = 1;
    settings->markdown_strict = 0;
    settings->code_line_numbers = 1;
    settings->code_wrap = 0;
    settings->code_default_language[0] = '\0';
    settings->code_last_language[0] = '\0';
    settings->spell_check = 0;
    settings->spell_dictionary[0] = '\0';
    settings->image_insert_rule = YAMD_IMAGE_COPY;
    settings->image_folder[0] = '\0';
    settings->image_path_relative = 1;
    settings->image_path_dot_prefix = 0;
    settings->image_upload_command[0] = '\0';
    settings->image_upload_preset = YAMD_UPLOAD_PRESET_CUSTOM;
    settings->image_upload_confirmed = 0;
    yamd_export_options_defaults(&settings->export_opts);
    settings->export_dir[0] = '\0';
    settings->export_command[0] = '\0';
    settings->export_command_confirmed = 0;
    yamd_export_menu_init(&settings->export_menu);
    settings->markdown_inline_math = 0;
    settings->math_paren = 0;
    settings->edit_preserve_softbreak = 0;
    settings->edit_preserve_spaces = 0;
    settings->export_preserve_softbreak = 0;
    settings->export_preserve_spaces = 0;
    settings->emoji_autocomplete = 1;
    settings->selection_toolbar = 0;
    settings->reading_wpm = 400;
    settings->recent_save_history = 1;
    (void)snprintf(settings->recent_files_json, sizeof settings->recent_files_json, "[]");
}

int yamd_settings_clean_ui_language(const char *raw, char *out, size_t cap) {
    size_t start = 0, end, i, n = 0;
    if (!raw || !out || cap == 0) return 0;
    end = strlen(raw);
    while (raw[start] == ' ' || raw[start] == '\t') start++;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t')) end--;
    if (end == start || end - start + 1 > cap) return 0;
    for (i = start; i < end; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) return 0;
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return 1;
}


int yamd_settings_clean_theme_name(const char *raw, char *out, size_t cap) {
    size_t start = 0, end, i, n = 0;
    if (!raw || !out || cap == 0) return 0;
    end = strlen(raw);
    while (raw[start] == ' ' || raw[start] == '\t') start++;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t')) end--;
    if (end == start || end - start + 1 > cap) return 0;
    for (i = start; i < end; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 0x20 || c == 0x7F) return 0;
        if (c == '/' || c == '\\' || c == ':' || c == '<' || c == '>' || c == '"' ||
            c == '|' || c == '?' || c == '*')
            return 0;
    }
    {
        size_t len = end - start;
        for (i = 0; i + 2 <= len; i++)
            if (raw[start + i] == '.' && raw[start + i + 1] == '.') return 0;
    }
    for (i = start; i < end; i++) out[n++] = raw[i];
    out[n] = '\0';
    return 1;
}

int yamd_settings_clean_language(const char *raw, char *out, size_t cap) {
    size_t start = 0, end, i, n = 0;
    if (!raw || !out || cap == 0) return 0;
    end = strlen(raw);
    while (raw[start] == ' ' || raw[start] == '\t') start++;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t')) end--;
    if (end - start + 1 > cap) return 0;
    for (i = start; i < end; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 0x20 || c == 0x7F || c == '`') return 0;
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return 1;
}

const char *yamd_upload_preset_name(int preset) {
    switch (preset) {
    case YAMD_UPLOAD_PRESET_PICGO_CORE: return "picgo-core";
    case YAMD_UPLOAD_PRESET_PICGO: return "picgo";
    case YAMD_UPLOAD_PRESET_UPIC: return "upic";
    case YAMD_UPLOAD_PRESET_IPIC: return "ipic";
    default: return "custom";
    }
}

int yamd_upload_preset_from_name(const char *name) {
    int i;
    if (!name) return -1;
    for (i = 0; i < YAMD_UPLOAD_PRESET_COUNT; i++)
        if (strcmp(name, yamd_upload_preset_name(i)) == 0) return i;
    return -1;
}

const char *yamd_upload_preset_label(int preset) {
    switch (preset) {
    case YAMD_UPLOAD_PRESET_PICGO_CORE: return "PicGo-Core (CLI)";
    case YAMD_UPLOAD_PRESET_PICGO: return "PicGo (desktop app)";
    case YAMD_UPLOAD_PRESET_UPIC: return "uPic (CLI)";
    case YAMD_UPLOAD_PRESET_IPIC: return "iPic (macOS URL scheme)";
    default: return "Custom command";
    }
}

const char *yamd_upload_preset_command(int preset) {
    switch (preset) {
    case YAMD_UPLOAD_PRESET_PICGO_CORE: return "picgo upload";
    case YAMD_UPLOAD_PRESET_PICGO:
#if defined(_WIN32)
        return "PicGo.exe upload";
#elif defined(__APPLE__)
        return "/Applications/PicGo.app/Contents/MacOS/PicGo upload";
#else
        return "PicGo.AppImage upload";
#endif
    case YAMD_UPLOAD_PRESET_UPIC:
#if defined(__APPLE__)
        return "/Applications/uPic.app/Contents/MacOS/uPic -o url -u";
#else
        return "uPic -o url -u";
#endif
    case YAMD_UPLOAD_PRESET_IPIC: return "";
    default: return "";
    }
}

int yamd_settings_default_path(char *out, size_t cap) {
    const char *explicit_path;
    if (!out || cap == 0) return 0;
    explicit_path = getenv("YAMD_CONFIG");
    if (explicit_path && explicit_path[0]) {
        if (strlen(explicit_path) >= cap) return 0;
        snprintf(out, cap, "%s", explicit_path);
        return 1;
    }
#if defined(_WIN32)
    {
        const char *base = getenv("APPDATA");
        if (!base || !base[0]) {
            base = getenv("USERPROFILE");
            if (base && base[0]) {
                snprintf(out, cap, "%s/.config/yamd/config.jsonc", base);
                return 1;
            }
            return 0;
        }
        snprintf(out, cap, "%s/YaMD/config.jsonc", base);
        return 1;
    }
#else
    {
        const char *base = getenv("XDG_CONFIG_HOME");
        if (base && base[0]) {
            snprintf(out, cap, "%s/yamd/config.jsonc", base);
            return 1;
        }
        base = getenv("HOME");
        if (!base || !base[0]) return 0;
        snprintf(out, cap, "%s/.config/yamd/config.jsonc", base);
        return 1;
    }
#endif
}

/* ---- path expansion ---- */

static const char *settings_home(void) {
#if defined(_WIN32)
    const char *home = getenv("USERPROFILE");
    if (!home || !home[0]) home = getenv("HOME");
#else
    const char *home = getenv("HOME");
#endif
    return home && home[0] ? home : NULL;
}

static int settings_is_absolute(const char *p) {
    if (!p || !p[0]) return 0;
    if (p[0] == '/' || p[0] == '\\') return 1;
    if (isalpha((unsigned char)p[0]) && p[1] == ':' && (p[2] == '/' || p[2] == '\\'))
        return 1;
    return 0;
}

static int settings_dirname(const char *path, char *out, size_t cap) {
    size_t len, i;
    const char *slash = NULL;
    if (!path) return 0;
    len = strlen(path);
    for (i = 0; i < len; i++)
        if (path[i] == '/' || path[i] == '\\') slash = path + i;
    if (!slash) {
        if (cap < 2) return 0;
        out[0] = '.';
        out[1] = '\0';
        return 1;
    }
    if (slash == path) return settings_dup_into(out, cap, "/", 1);
    return settings_dup_into(out, cap, path, (size_t)(slash - path));
}

/* Expands `~` at the front, %NAME% and $NAME / ${NAME} environment references,
 * and resolves a relative result against `base_dir`. */
static int settings_expand_path(const char *in, const char *base_dir, char *out, size_t cap) {
    size_t at = 0, i = 0;

    if (!in || !out || cap == 0) return 0;
    if (in[0] == '~' && (in[1] == '\0' || in[1] == '/' || in[1] == '\\')) {
        const char *home = settings_home();
        size_t hlen;
        if (!home) return 0;
        hlen = strlen(home);
        if (hlen + 1 > cap) return 0;
        memcpy(out, home, hlen);
        at = hlen;
        out[at] = '\0';
        i = 1;
    }
    while (in[i]) {
        if (in[i] == '%' || in[i] == '$') {
            const char *ref = in + i;
            char name[128];
            const char *value = NULL;
            size_t n = 0, consumed = 0;
            if (*ref == '%') {
                const char *end = strchr(ref + 1, '%');
                if (end && (size_t)(end - ref - 1) > 0 && (size_t)(end - ref - 1) < sizeof name) {
                    n = (size_t)(end - ref - 1);
                    memcpy(name, ref + 1, n);
                    name[n] = '\0';
                    value = getenv(name);
                    consumed = n + 2;
                }
            } else if (ref[1] == '{') {
                const char *end = strchr(ref + 2, '}');
                if (end && (size_t)(end - ref - 2) > 0 &&
                    (size_t)(end - ref - 2) < sizeof name) {
                    n = (size_t)(end - ref - 2);
                    memcpy(name, ref + 2, n);
                    name[n] = '\0';
                    value = getenv(name);
                    consumed = n + 3;
                }
            } else {
                size_t k = 0;
                while (isalnum((unsigned char)ref[1 + k]) || ref[1 + k] == '_') k++;
                if (k > 0 && k < sizeof name) {
                    memcpy(name, ref + 1, k);
                    name[k] = '\0';
                    value = getenv(name);
                    consumed = k + 1;
                }
            }
            if (value && consumed) {
                size_t vlen = strlen(value);
                if (at + vlen + 1 > cap) return 0;
                memcpy(out + at, value, vlen);
                at += vlen;
                out[at] = '\0';
                i += consumed;
                continue;
            }
            if (!value && consumed) {
                /* Unknown variable: keep the literal text. */
                if (at + consumed + 1 > cap) return 0;
                memcpy(out + at, ref, consumed);
                at += consumed;
                out[at] = '\0';
                i += consumed;
                continue;
            }
        }
        if (at + 2 > cap) return 0;
        out[at++] = in[i++];
        out[at] = '\0';
    }
    if (settings_is_absolute(out)) return 1;
    if (base_dir && base_dir[0]) {
        char joined[2048];
        if (strlen(base_dir) + 1 + strlen(out) + 1 > sizeof joined) return 0;
        snprintf(joined, sizeof joined, "%s/%s", base_dir, out);
        return settings_dup_into(out, cap, joined, strlen(joined));
    }
    return 1;
}

/* ---- the tiny JSON-with-comments reader ---- */

typedef struct settings_json {
    const char *s;
    size_t len, at;
} settings_json;

static void sj_skip(settings_json *j) {
    for (;;) {
        while (j->at < j->len &&
               (j->s[j->at] == ' ' || j->s[j->at] == '\t' || j->s[j->at] == '\r' ||
                j->s[j->at] == '\n'))
            j->at++;
        if (j->at + 1 < j->len && j->s[j->at] == '/' && j->s[j->at + 1] == '/') {
            j->at += 2;
            while (j->at < j->len && j->s[j->at] != '\n') j->at++;
            continue;
        }
        if (j->at + 1 < j->len && j->s[j->at] == '/' && j->s[j->at + 1] == '*') {
            j->at += 2;
            while (j->at + 1 < j->len && !(j->s[j->at] == '*' && j->s[j->at + 1] == '/'))
                j->at++;
            if (j->at + 1 < j->len) j->at += 2;
            else j->at = j->len;
            continue;
        }
        break;
    }
}

static int sj_hex4(settings_json *j, unsigned *out) {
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

static int sj_put_utf8(char *out, size_t cap, size_t *at, unsigned cp) {
    if (cp < 0x80) {
        if (*at + 1 >= cap) return 0;
        out[(*at)++] = (char)cp;
    } else if (cp < 0x800) {
        if (*at + 2 >= cap) return 0;
        out[(*at)++] = (char)(0xC0 | (cp >> 6));
        out[(*at)++] = (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        if (*at + 3 >= cap) return 0;
        out[(*at)++] = (char)(0xE0 | (cp >> 12));
        out[(*at)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*at)++] = (char)(0x80 | (cp & 0x3F));
    } else {
        if (*at + 4 >= cap) return 0;
        out[(*at)++] = (char)(0xF0 | (cp >> 18));
        out[(*at)++] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[(*at)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*at)++] = (char)(0x80 | (cp & 0x3F));
    }
    return 1;
}

/* Parses a JSON string. When `out` is NULL it only validates and skips. */
static int sj_string(settings_json *j, char *out, size_t cap, size_t *out_len) {
    size_t at = 0;
    if (j->at >= j->len || j->s[j->at] != '"') return 0;
    j->at++;
    while (j->at < j->len) {
        unsigned char c = (unsigned char)j->s[j->at++];
        if (c == '"') {
            if (out) {
                if (at >= cap) return 0;
                out[at] = '\0';
            }
            if (out_len) *out_len = at;
            return 1;
        }
        if (c < 0x20) return 0;
        if (c == '\\') {
            unsigned cp = 0;
            if (j->at >= j->len) return 0;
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
                if (!sj_hex4(j, &hi)) return 0;
                if (hi >= 0xD800 && hi <= 0xDBFF && j->at + 2 <= j->len && j->s[j->at] == '\\' &&
                    j->s[j->at + 1] == 'u') {
                    unsigned lo = 0;
                    j->at += 2;
                    if (!sj_hex4(j, &lo) || lo < 0xDC00 || lo > 0xDFFF) return 0;
                    cp = 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
                } else {
                    cp = hi;
                }
                break;
            }
            default: return 0;
            }
            if (c == 'u') {
                if (out && !sj_put_utf8(out, cap, &at, cp)) return 0;
            } else {
                if (out) {
                    if (at + 1 >= cap) return 0;
                    out[at++] = (char)cp;
                }
            }
            continue;
        }
        if (out) {
            if (at + 1 >= cap) return 0;
            out[at++] = (char)c;
        }
    }
    return 0;
}

static int sj_skip_value(settings_json *j);

static int sj_skip_container(settings_json *j, char open, char close) {
    j->at++;
    sj_skip(j);
    if (j->at < j->len && j->s[j->at] == close) {
        j->at++;
        return 1;
    }
    for (;;) {
        sj_skip(j);
        if (open == '{') {
            if (!sj_string(j, NULL, 0, NULL)) return 0;
            sj_skip(j);
            if (j->at >= j->len || j->s[j->at] != ':') return 0;
            j->at++;
            sj_skip(j);
        }
        if (!sj_skip_value(j)) return 0;
        sj_skip(j);
        if (j->at < j->len && j->s[j->at] == ',') {
            j->at++;
            sj_skip(j);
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

static int sj_skip_value(settings_json *j) {
    sj_skip(j);
    if (j->at >= j->len) return 0;
    if (j->s[j->at] == '"') return sj_string(j, NULL, 0, NULL);
    if (j->s[j->at] == '{') return sj_skip_container(j, '{', '}');
    if (j->s[j->at] == '[') return sj_skip_container(j, '[', ']');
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
        while (j->at < j->len && (isdigit((unsigned char)j->s[j->at]) || j->s[j->at] == '.' ||
                                   j->s[j->at] == 'e' || j->s[j->at] == 'E' ||
                                   j->s[j->at] == '+' || j->s[j->at] == '-'))
            j->at++;
        return j->at > start;
    }
}

static int sj_bool(settings_json *j, int *value) {
    sj_skip(j);
    if (j->at + 4 <= j->len && strncmp(j->s + j->at, "true", 4) == 0) {
        j->at += 4;
        *value = 1;
        return 1;
    }
    if (j->at + 5 <= j->len && strncmp(j->s + j->at, "false", 5) == 0) {
        j->at += 5;
        *value = 0;
        return 1;
    }
    return 0;
}

static int sj_int(settings_json *j, int *value) {
    long v = 0;
    int any = 0, neg = 0;
    sj_skip(j);
    if (j->at < j->len && j->s[j->at] == '-') {
        neg = 1;
        j->at++;
    }
    while (j->at < j->len && isdigit((unsigned char)j->s[j->at])) {
        if (v < 100000000L) v = v * 10 + (j->s[j->at] - '0');
        j->at++;
        any = 1;
    }
    if (!any) return 0;
    *value = (int)(neg ? -v : v);
    return 1;
}

/* ---- load and save ---- */

static unsigned char *settings_read_file(const char *path, size_t *len_out) {
    FILE *f = yamd_path_fopen(path, "rb");
    long size;
    unsigned char *data;
    size_t got;
    *len_out = 0;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)size + 1);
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
    *len_out = (size_t)size;
    return data;
}

int yamd_settings_resolve_export_dir(const char *raw, const char *config_path, char *out,
                                     size_t cap) {
    char base_dir[1024];
    if (!raw || !out || cap == 0) return 0;
    if (!raw[0]) {
        out[0] = '\0';
        return 1;
    }
    base_dir[0] = '\0';
    if (config_path && config_path[0] &&
        !settings_dirname(config_path, base_dir, sizeof base_dir))
        base_dir[0] = '\0';
    return settings_expand_path(raw, base_dir, out, cap);
}

int yamd_settings_load(yamd_settings *settings, const char *path) {
    yamd_settings parsed;
    unsigned char *data;
    size_t len = 0;
    char base_dir[1024];
    settings_json j;

    if (!settings) return 0;
    yamd_settings_defaults(settings);
    if (!path || !path[0]) return 0;
    data = settings_read_file(path, &len);
    if (!data) return 1; /* missing or unreadable: defaults */
    yamd_settings_defaults(&parsed);
    j.s = (const char *)data;
    j.len = len;
    j.at = 0;
    if (!settings_dirname(path, base_dir, sizeof base_dir)) base_dir[0] = '\0';
    sj_skip(&j);
    if (j.at >= j.len || j.s[j.at] != '{') goto fail;
    j.at++;
    for (;;) {
        char key[128] = {0};
        size_t key_len = 0;
        sj_skip(&j);
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        if (!sj_string(&j, key, sizeof key, &key_len)) goto fail;
        sj_skip(&j);
        if (j.at >= j.len || j.s[j.at] != ':') goto fail;
        j.at++;
        sj_skip(&j);
        if (strcmp(key, "remote_images") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.remote_images = value;
        } else if (strcmp(key, "image_cache_dir") == 0) {
            char raw[2048] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (raw_len > 0 && !settings_expand_path(raw, base_dir, parsed.cache_dir,
                                                      sizeof parsed.cache_dir))
                goto fail;
        } else if (strcmp(key, "auto_save_interval") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            parsed.auto_save_interval = value >= 0 ? value : 300;
        } else if (strcmp(key, "restore_session") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.restore_session = value;
        } else if (strcmp(key, "auto_update") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.auto_update = value;
        } else if (strcmp(key, "ui_language") == 0) {
            char raw[256] = {0}, cleaned[YAMD_UI_LANGUAGE_MAX] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            /* Invalid or unknown ids keep the default (the system language);
             * the app also falls back when a saved pack is no longer installed. */
            if (strlen(raw) == raw_len &&
                yamd_settings_clean_ui_language(raw, cleaned, sizeof cleaned))
                do { char *dst_p = parsed.ui_language; size_t mn = strlen(cleaned); if (mn >= sizeof parsed.ui_language) mn = sizeof parsed.ui_language - 1; memcpy(dst_p, cleaned, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "dark_mode") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.dark_mode = value;
        } else if (strcmp(key, "font_size") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            /* Out of range falls back to the default instead of rejecting the
             * whole file (docs/04 §4.11.2: invalid values use the default). */
            if (value >= YAMD_FONT_SIZE_MIN && value <= YAMD_FONT_SIZE_MAX)
                parsed.font_size = value;
        } else if (strcmp(key, "content_width") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            if (value >= YAMD_CONTENT_WIDTH_MIN && value <= YAMD_CONTENT_WIDTH_MAX)
                parsed.content_width = value;
        } else if (strcmp(key, "font_family") == 0) {
            char raw[YAMD_FONT_FAMILY_MAX * 2] = {0}, cleaned[YAMD_FONT_FAMILY_MAX] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len &&
                yamd_settings_clean_language(raw, cleaned, sizeof cleaned)) {
                int choice = yamd_font_choice_index(cleaned);
                if (choice >= 0 &&
                    (choice == 0 || yamd_font_choice_available(choice)))
                    do { char *dst_p = parsed.font_family; size_t mn = strlen(cleaned); if (mn >= sizeof parsed.font_family) mn = sizeof parsed.font_family - 1; memcpy(dst_p, cleaned, mn); dst_p[mn] = '\0'; } while (0);
            }
        } else if (strcmp(key, "show_status_bar") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.show_status_bar = value;
        } else if (strcmp(key, "light_theme") == 0 || strcmp(key, "dark_theme") == 0) {
            char raw[256] = {0}, cleaned[64] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len &&
                yamd_settings_clean_theme_name(raw, cleaned, sizeof cleaned)) {
                if (key[1] == 'i') {
                    snprintf(parsed.light_theme, sizeof parsed.light_theme, "%s", cleaned);
                } else {
                    snprintf(parsed.dark_theme, sizeof parsed.dark_theme, "%s", cleaned);
                }
            }
        } else if (strcmp(key, "default_eol") == 0) {
            char raw[16] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strcmp(raw, "lf") == 0) parsed.default_eol = YAMD_DEFAULT_EOL_LF;
            else if (strcmp(raw, "crlf") == 0) parsed.default_eol = YAMD_DEFAULT_EOL_CRLF;
            else if (strcmp(raw, "cr") == 0) parsed.default_eol = YAMD_DEFAULT_EOL_CR;
        } else if (strcmp(key, "auto_pair_brackets") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.auto_pair_brackets = value;
        } else if (strcmp(key, "auto_pair_markdown") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.auto_pair_markdown = value;
        } else if (strcmp(key, "smart_quotes") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.smart_quotes = value;
        } else if (strcmp(key, "smart_dashes") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.smart_dashes = value;
        } else if (strcmp(key, "code_highlight") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.code_highlight = value;
        } else if (strcmp(key, "markdown_strict") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.markdown_strict = value;
        } else if (strcmp(key, "code_line_numbers") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.code_line_numbers = value;
        } else if (strcmp(key, "code_wrap") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.code_wrap = value;
        } else if (strcmp(key, "spell_check") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.spell_check = value;
        } else if (strcmp(key, "spell_dictionary") == 0) {
            char raw[1024] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len)
                do { char *dst_p = parsed.spell_dictionary; size_t mn = strlen(raw); if (mn >= sizeof parsed.spell_dictionary) mn = sizeof parsed.spell_dictionary - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "code_default_language") == 0 ||
                   strcmp(key, "code_last_language") == 0) {
            char raw[256] = {0}, cleaned[64] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len &&
                yamd_settings_clean_language(raw, cleaned, sizeof cleaned)) {
                if (key[5] == 'd') {
                    snprintf(parsed.code_default_language, sizeof parsed.code_default_language, "%s", cleaned);
                } else {
                    snprintf(parsed.code_last_language, sizeof parsed.code_last_language, "%s", cleaned);
                }
            }
        } else if (strcmp(key, "image_insert_rule") == 0) {
            char raw[64] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strcmp(raw, "keep") == 0) parsed.image_insert_rule = YAMD_IMAGE_KEEP;
            else if (strcmp(raw, "copy") == 0) parsed.image_insert_rule = YAMD_IMAGE_COPY;
            else if (strcmp(raw, "upload") == 0) parsed.image_insert_rule = YAMD_IMAGE_UPLOAD;
        } else if (strcmp(key, "image_folder") == 0) {
            char raw[2048] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (raw_len > 0 && !settings_expand_path(raw, base_dir, parsed.image_folder,
                                                     sizeof parsed.image_folder))
                goto fail;
        } else if (strcmp(key, "image_relative_path") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.image_path_relative = value;
        } else if (strcmp(key, "image_dot_prefix") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.image_path_dot_prefix = value;
        } else if (strcmp(key, "image_upload_command") == 0) {
            char raw[1024] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            do { char *dst_p = parsed.image_upload_command; size_t mn = strlen(raw); if (mn >= sizeof parsed.image_upload_command) mn = sizeof parsed.image_upload_command - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "image_upload_preset") == 0) {
            char raw[64] = {0};
            size_t raw_len = 0;
            int preset;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            preset = yamd_upload_preset_from_name(raw);
            if (preset >= 0) parsed.image_upload_preset = preset;
        } else if (strcmp(key, "image_upload_confirmed") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.image_upload_confirmed = value;
        } else if (strcmp(key, "export_format") == 0) {
            char raw[2048] = {0};
            size_t raw_len = 0;
            int format;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            format = yamd_export_format_from_name(raw);
            if (format >= 0) parsed.export_opts.format = format;
        } else if (strcmp(key, "export_include_theme") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.include_theme = value;
        } else if (strcmp(key, "export_outline") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.outline = value;
        } else if (strcmp(key, "export_embed_images") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.embed_images = value;
        } else if (strcmp(key, "export_strict") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.strict = value;
        } else if (strcmp(key, "export_head_extra") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.head_extra)
                do { char *dst_p = parsed.export_opts.head_extra; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.head_extra) mn = sizeof parsed.export_opts.head_extra - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_body_extra") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.body_extra)
                do { char *dst_p = parsed.export_opts.body_extra; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.body_extra) mn = sizeof parsed.export_opts.body_extra - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_image_width") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            if (value >= YAMD_IMAGE_EXPORT_WIDTH_MIN && value <= YAMD_IMAGE_EXPORT_WIDTH_MAX)
                parsed.export_opts.image_width = value;
        } else if (strcmp(key, "export_image_font_size") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            if (value >= YAMD_IMAGE_EXPORT_FONT_MIN && value <= YAMD_IMAGE_EXPORT_FONT_MAX)
                parsed.export_opts.image_font_size = value;
        } else if (strcmp(key, "export_image_quality") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            if (value >= YAMD_IMAGE_EXPORT_QUALITY_MIN &&
                value <= YAMD_IMAGE_EXPORT_QUALITY_MAX)
                parsed.export_opts.image_quality = value;
        } else if (strcmp(key, "export_image_format") == 0) {
            char raw[32] = {0};
            size_t raw_len = 0;
            int format;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            format = yamd_image_format_from_name(raw);
            if (format >= 0) parsed.export_opts.image_format = format;
        } else if (strcmp(key, "export_pdf_paper") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            double w = 0.0, h = 0.0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_paper &&
                yamd_pdf_paper_size(raw, &w, &h))
                do { char *dst_p = parsed.export_opts.pdf_paper; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_paper) mn = sizeof parsed.export_opts.pdf_paper - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_margins") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            double m[4];
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_margins &&
                yamd_pdf_parse_margins(raw, m))
                do { char *dst_p = parsed.export_opts.pdf_margins; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_margins) mn = sizeof parsed.export_opts.pdf_margins - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_page_break_h1") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.pdf_page_break_h1 = value;
        } else if (strcmp(key, "export_pdf_bookmarks") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_opts.pdf_bookmarks = value;
        } else if (strcmp(key, "export_pdf_header") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_header)
                do { char *dst_p = parsed.export_opts.pdf_header; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_header) mn = sizeof parsed.export_opts.pdf_header - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_footer") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_footer)
                do { char *dst_p = parsed.export_opts.pdf_footer; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_footer) mn = sizeof parsed.export_opts.pdf_footer - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_title") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_title)
                do { char *dst_p = parsed.export_opts.pdf_title; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_title) mn = sizeof parsed.export_opts.pdf_title - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_author") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_author)
                do { char *dst_p = parsed.export_opts.pdf_author; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_author) mn = sizeof parsed.export_opts.pdf_author - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_subject") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_subject)
                do { char *dst_p = parsed.export_opts.pdf_subject; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_subject) mn = sizeof parsed.export_opts.pdf_subject - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_pdf_keywords") == 0) {
            char raw[4096] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.pdf_keywords)
                do { char *dst_p = parsed.export_opts.pdf_keywords; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_opts.pdf_keywords) mn = sizeof parsed.export_opts.pdf_keywords - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_theme") == 0) {
            char raw[256] = {0}, cleaned[64] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (raw_len == 0) {
                parsed.export_opts.theme[0] = '\0';
            } else if (strlen(raw) == raw_len &&
                       yamd_settings_clean_theme_name(raw, cleaned, sizeof cleaned)) {
                do { char *dst_p = parsed.export_opts.theme; size_t mn = strlen(cleaned); if (mn >= sizeof parsed.export_opts.theme) mn = sizeof parsed.export_opts.theme - 1; memcpy(dst_p, cleaned, mn); dst_p[mn] = '\0'; } while (0);
            }
        } else if (strcmp(key, "export_dir") == 0) {
            char raw[2048] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (raw_len > 0 && !settings_expand_path(raw, base_dir, parsed.export_dir,
                                                     sizeof parsed.export_dir))
                goto fail;
        } else if (strcmp(key, "export_command") == 0) {
            char raw[2048] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_command)
                do { char *dst_p = parsed.export_command; size_t mn = strlen(raw); if (mn >= sizeof parsed.export_command) mn = sizeof parsed.export_command - 1; memcpy(dst_p, raw, mn); dst_p[mn] = '\0'; } while (0);
        } else if (strcmp(key, "export_command_confirmed") == 0) {
            int value = 0;
            if (!sj_bool(&j, &value)) goto fail;
            parsed.export_command_confirmed = value;
        } else if (strcmp(key, "export_menu_order") == 0) {
            char raw[512] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) == raw_len)
                yamd_export_menu_set_order(&parsed.export_menu, raw);
        } else if (strncmp(key, "export_menu_label_", 18) == 0) {
            char raw[256] = {0}, cleaned[YAMD_EXPORT_MENU_LABEL_MAX + 1] = {0};
            size_t raw_len = 0;
            int fmt = yamd_export_format_from_name(key + 18);
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (fmt >= 0 && strlen(raw) == raw_len &&
                yamd_export_menu_clean_label(raw, cleaned, sizeof cleaned)) {
                /* Invalid labels fall back to the built-in label rather than
                 * rejecting the whole configuration file. */
                yamd_export_menu_set_label(&parsed.export_menu, fmt, cleaned);
            }
        } else if (strcmp(key, "markdown_inline_math") == 0) {
            if (!sj_bool(&j, &parsed.markdown_inline_math)) goto fail;
        } else if (strcmp(key, "math_paren") == 0) {
            if (!sj_bool(&j, &parsed.math_paren)) goto fail;
        } else if (strcmp(key, "edit_preserve_softbreak") == 0) {
            if (!sj_bool(&j, &parsed.edit_preserve_softbreak)) goto fail;
        } else if (strcmp(key, "edit_preserve_spaces") == 0) {
            if (!sj_bool(&j, &parsed.edit_preserve_spaces)) goto fail;
        } else if (strcmp(key, "export_preserve_softbreak") == 0) {
            if (!sj_bool(&j, &parsed.export_preserve_softbreak)) goto fail;
        } else if (strcmp(key, "export_preserve_spaces") == 0) {
            if (!sj_bool(&j, &parsed.export_preserve_spaces)) goto fail;
        } else if (strcmp(key, "emoji_autocomplete") == 0) {
            if (!sj_bool(&j, &parsed.emoji_autocomplete)) goto fail;
        } else if (strcmp(key, "selection_toolbar") == 0) {
            if (!sj_bool(&j, &parsed.selection_toolbar)) goto fail;
        } else if (strcmp(key, "recent_save_history") == 0) {
            if (!sj_bool(&j, &parsed.recent_save_history)) goto fail;
        } else if (strcmp(key, "reading_wpm") == 0) {
            int value = 0;
            if (!sj_int(&j, &value)) goto fail;
            if (value < 50) value = 50;
            if (value > 2000) value = 2000;
            parsed.reading_wpm = value;
        } else if (strcmp(key, "recent_files_json") == 0) {
            char raw[16384] = {0};
            size_t raw_len = 0;
            if (!sj_string(&j, raw, sizeof raw, &raw_len)) goto fail;
            if (strlen(raw) != raw_len || raw_len >= sizeof parsed.recent_files_json) goto fail;
            memcpy(parsed.recent_files_json, raw, raw_len + 1);
        } else {
            if (!sj_skip_value(&j)) goto fail;
        }
        sj_skip(&j);
        if (j.at < j.len && j.s[j.at] == ',') {
            j.at++;
            continue;
        }
        if (j.at < j.len && j.s[j.at] == '}') {
            j.at++;
            break;
        }
        goto fail;
    }
    sj_skip(&j);
    if (j.at != j.len) goto fail;
    *settings = parsed;
    free(data);
    return 1;
fail:
    free(data);
    return 0;
}

int yamd_settings_load_default(yamd_settings *settings) {
    char path[1024];
    if (!settings) return 0;
    if (!yamd_settings_default_path(path, sizeof path)) {
        yamd_settings_defaults(settings);
        return 0;
    }
    return yamd_settings_load(settings, path);
}

static int settings_mkdir_one(const char *path) {
#if defined(_WIN32)
    if (yamd_path_mkdir(path) == 0) return 1;
#else
    if (mkdir(path, 0700) == 0) return 1;
#endif
    return errno == EEXIST;
}

static int settings_mkdir_p(const char *path) {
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
        if (buf[0] && !settings_mkdir_one(buf)) {
            buf[i] = sep;
            return 0;
        }
        buf[i] = sep;
    }
    return settings_mkdir_one(buf);
}

static int settings_put_escaped(FILE *f, const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    if (fputc('"', f) == EOF) return 0;
    while (*p) {
        switch (*p) {
        case '"': if (fputs("\\\"", f) == EOF) return 0; break;
        case '\\': if (fputs("\\\\", f) == EOF) return 0; break;
        case '\n': if (fputs("\\n", f) == EOF) return 0; break;
        case '\r': if (fputs("\\r", f) == EOF) return 0; break;
        case '\t': if (fputs("\\t", f) == EOF) return 0; break;
        default:
            if (*p < 0x20) {
                if (fprintf(f, "\\u%04x", (unsigned)*p) < 0) return 0;
            } else if (fputc((int)*p, f) == EOF) {
                return 0;
            }
            break;
        }
        p++;
    }
    return fputc('"', f) != EOF;
}

int yamd_settings_save(const yamd_settings *settings, const char *path) {
    char dir[1024], temp[1200];
    FILE *f;
    int ok;

    if (!settings || !path || !path[0]) return 0;
    if (!settings_dirname(path, dir, sizeof dir) || !dir[0]) return 0;
    if (!settings_mkdir_p(dir)) return 0;
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) return 0;
    f = yamd_path_fopen(temp, "wb");
    if (!f) return 0;
    ok = fputs("{\n", f) >= 0;
    if (ok) ok = fputs("  \"remote_images\": ", f) >= 0;
    if (ok) ok = fputs(settings->remote_images ? "true,\n" : "false,\n", f) >= 0;
    if (ok) ok = fprintf(f, "  \"auto_save_interval\": %d,\n", settings->auto_save_interval) > 0;
    if (ok)
        ok = fputs(settings->restore_session ? "  \"restore_session\": true,\n"
                                             : "  \"restore_session\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->auto_update ? "  \"auto_update\": true,\n"
                                         : "  \"auto_update\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"ui_language\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->ui_language);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fputs(settings->dark_mode ? "  \"dark_mode\": true,\n"
                                       : "  \"dark_mode\": false,\n",
                   f) >= 0;
    if (ok) ok = fprintf(f, "  \"font_size\": %d,\n", settings->font_size) > 0;
    if (ok) ok = fprintf(f, "  \"content_width\": %d,\n", settings->content_width) > 0;
    if (ok) ok = fputs("  \"font_family\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->font_family);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"light_theme\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->light_theme);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"dark_theme\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->dark_theme);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fputs(settings->show_status_bar ? "  \"show_status_bar\": true,\n"
                                             : "  \"show_status_bar\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fprintf(f, "  \"default_eol\": \"%s\",\n",
                     settings->default_eol == YAMD_DEFAULT_EOL_CRLF ? "crlf"
                     : settings->default_eol == YAMD_DEFAULT_EOL_CR ? "cr"
                                                                   : "lf") > 0;
    if (ok)
        ok = fputs(settings->auto_pair_brackets ? "  \"auto_pair_brackets\": true,\n"
                                                : "  \"auto_pair_brackets\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->auto_pair_markdown ? "  \"auto_pair_markdown\": true,\n"
                                                : "  \"auto_pair_markdown\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->smart_quotes ? "  \"smart_quotes\": true,\n"
                                          : "  \"smart_quotes\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->smart_dashes ? "  \"smart_dashes\": true,\n"
                                          : "  \"smart_dashes\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->code_highlight ? "  \"code_highlight\": true,\n"
                                            : "  \"code_highlight\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->markdown_strict ? "  \"markdown_strict\": true,\n"
                                             : "  \"markdown_strict\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->code_line_numbers ? "  \"code_line_numbers\": true,\n"
                                               : "  \"code_line_numbers\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->code_wrap ? "  \"code_wrap\": true,\n"
                                       : "  \"code_wrap\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"code_default_language\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->code_default_language);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"code_last_language\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->code_last_language);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fputs(settings->spell_check ? "  \"spell_check\": true,\n"
                                         : "  \"spell_check\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"spell_dictionary\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->spell_dictionary);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"image_cache_dir\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->cache_dir);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"image_insert_rule\": ", f) >= 0;
    if (ok)
        ok = fputs(settings->image_insert_rule == YAMD_IMAGE_KEEP
                       ? "\"keep\",\n"
                       : settings->image_insert_rule == YAMD_IMAGE_UPLOAD ? "\"upload\",\n"
                                                                          : "\"copy\",\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"image_folder\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->image_folder);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fputs(settings->image_path_relative ? "  \"image_relative_path\": true,\n"
                                                 : "  \"image_relative_path\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->image_path_dot_prefix ? "  \"image_dot_prefix\": true,\n"
                                                   : "  \"image_dot_prefix\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"image_upload_command\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->image_upload_command);
    if (ok) ok = fputs(",\n  \"image_upload_preset\": ", f) >= 0;
    if (ok) {
        char preset[32];
        snprintf(preset, sizeof preset, "\"%s\"", yamd_upload_preset_name(settings->image_upload_preset));
        ok = fputs(preset, f) >= 0;
    }
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fputs(settings->image_upload_confirmed
                       ? "  \"image_upload_confirmed\": true,\n"
                       : "  \"image_upload_confirmed\": false,\n",
                   f) >= 0;
    if (ok) {
        int format = settings->export_opts.format;
        if (format < 0 || format >= YAMD_EXPORT_FORMAT_COUNT) format = YAMD_EXPORT_HTML;
        ok = fprintf(f, "  \"export_format\": \"%s\",\n", yamd_export_format_name(format)) > 0;
    }
    if (ok)
        ok = fputs(settings->export_opts.include_theme
                       ? "  \"export_include_theme\": true,\n"
                       : "  \"export_include_theme\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->export_opts.outline ? "  \"export_outline\": true,\n"
                                                 : "  \"export_outline\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->export_opts.embed_images
                       ? "  \"export_embed_images\": true,\n"
                       : "  \"export_embed_images\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->export_opts.strict ? "  \"export_strict\": true,\n"
                                                : "  \"export_strict\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"export_head_extra\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.head_extra);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_body_extra\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.body_extra);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok)
        ok = fprintf(f, "  \"export_image_width\": %d,\n",
                     settings->export_opts.image_width) > 0;
    if (ok)
        ok = fprintf(f, "  \"export_image_font_size\": %d,\n",
                     settings->export_opts.image_font_size) > 0;
    if (ok)
        ok = fprintf(f, "  \"export_image_quality\": %d,\n",
                     settings->export_opts.image_quality) > 0;
    if (ok) {
        int format = settings->export_opts.image_format;
        const char *name = yamd_image_format_name(format);
        if (!name) name = "png";
        ok = fprintf(f, "  \"export_image_format\": \"%s\",\n", name) > 0;
    }
    if (ok)
        ok = fputs(settings->export_opts.pdf_page_break_h1
                       ? "  \"export_pdf_page_break_h1\": true,\n"
                       : "  \"export_pdf_page_break_h1\": false,\n",
                   f) >= 0;
    if (ok)
        ok = fputs(settings->export_opts.pdf_bookmarks
                       ? "  \"export_pdf_bookmarks\": true,\n"
                       : "  \"export_pdf_bookmarks\": false,\n",
                   f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_paper\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_paper);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_margins\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_margins);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_header\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_header);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_footer\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_footer);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_title\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_title);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_author\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_author);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_subject\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_subject);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_pdf_keywords\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.pdf_keywords);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_theme\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_opts.theme);
    if (ok) ok = fputs(",\n", f) >= 0;
    if (ok) ok = fputs("  \"export_dir\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_dir);
    if (ok) ok = fputs(",\n  \"export_command\": ", f) >= 0;
    if (ok) ok = settings_put_escaped(f, settings->export_command);
    if (ok) {
        char order[256];
        ok = yamd_export_menu_order_string(&settings->export_menu, order, sizeof order) &&
             fputs(",\n  \"export_menu_order\": ", f) >= 0 && settings_put_escaped(f, order);
    }
    if (ok) {
        int fi;
        for (fi = 0; fi < YAMD_EXPORT_FORMAT_COUNT && ok; fi++) {
            ok = fprintf(f, ",\n  \"export_menu_label_%s\": ",
                         yamd_export_format_name(fi)) > 0 &&
                 settings_put_escaped(f, settings->export_menu.label[fi]);
        }
    }
    if (ok)
        ok = fputs(settings->export_command_confirmed
                       ? ",\n  \"export_command_confirmed\": true,\n"
                       : ",\n  \"export_command_confirmed\": false,\n",
                   f) >= 0;
    if (ok) ok = fprintf(f, "  \"markdown_inline_math\": %s,\n", settings->markdown_inline_math ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"math_paren\": %s,\n", settings->math_paren ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"edit_preserve_softbreak\": %s,\n", settings->edit_preserve_softbreak ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"edit_preserve_spaces\": %s,\n", settings->edit_preserve_spaces ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"export_preserve_softbreak\": %s,\n", settings->export_preserve_softbreak ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"export_preserve_spaces\": %s,\n", settings->export_preserve_spaces ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"emoji_autocomplete\": %s,\n", settings->emoji_autocomplete ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"selection_toolbar\": %s,\n", settings->selection_toolbar ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"recent_save_history\": %s,\n", settings->recent_save_history ? "true" : "false") > 0;
    if (ok) ok = fprintf(f, "  \"reading_wpm\": %d,\n", settings->reading_wpm) > 0;
    if (ok) {
        ok = fputs("  \"recent_files_json\": ", f) >= 0 &&
             settings_put_escaped(f, settings->recent_files_json);
    }
    if (ok) ok = fputs("\n}\n", f) >= 0;
    if (ok) {
        if (fclose(f) != 0) ok = 0;
    } else {
        fclose(f);
    }
    if (!ok) {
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
