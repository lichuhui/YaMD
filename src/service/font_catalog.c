/* The body-font catalogue shown in Preferences > Appearance (settings.h).
 *
 * The list is the machine's installed font families, not a fixed shortlist:
 * every platform font directory is scanned (recursively on POSIX and in the
 * Windows Fonts folders), each file is probed for its sfnt family name and
 * style in core/font_file.c, and families that cannot be drawn by this
 * renderer (no TrueType `glyf` outlines) are skipped. One regular face per
 * family is kept, families are sorted case-insensitively, and legacy ids from
 * the earlier shortlist still resolve to their family names. */
#include "service/settings.h"

#include "core/font_file.h"
#include "support/path.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <dirent.h>
#endif

typedef struct font_entry {
    char *family;
    char *path;
    int score;
} font_entry;

static int g_fonts_built = 0;
static font_entry *g_fonts = NULL;
static int g_font_count = 0;

static char **g_candidates = NULL;
static size_t g_candidate_count = 0;
static size_t g_candidate_cap = 0;

static char *fc_strdup(const char *s) {
    size_t n;
    char *copy;
    if (!s) return NULL;
    n = strlen(s) + 1;
    copy = (char *)malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

static int fc_ci_equal(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static int fc_ci_contains(const char *hay, const char *needle) {
    size_t n;
    if (!hay || !needle || !*needle) return 0;
    n = strlen(needle);
    while (*hay) {
        size_t i = 0;
        while (i < n && hay[i] &&
               tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == n) return 1;
        hay++;
    }
    return 0;
}

static int fc_has_font_ext(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    return fc_ci_equal(dot, ".ttf") || fc_ci_equal(dot, ".ttc") || fc_ci_equal(dot, ".otf");
}

static void fc_add_candidate(const char *path) {
    char *copy;
    size_t i;
    if (!path || !path[0]) return;
    for (i = 0; i < g_candidate_count; i++)
        if (fc_ci_equal(g_candidates[i], path)) return;
    if (g_candidate_count == g_candidate_cap) {
        size_t cap = g_candidate_cap ? g_candidate_cap * 2 : 128;
        char **grown = (char **)realloc(g_candidates, cap * sizeof *grown);
        if (!grown) return;
        g_candidates = grown;
        g_candidate_cap = cap;
    }
    copy = fc_strdup(path);
    if (!copy) return;
    g_candidates[g_candidate_count++] = copy;
}

static int fc_candidate_cmp(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

#if defined(_WIN32)
/* Fonts installed by application installers are registered in the Fonts key
 * even when the file lives outside %WINDIR%\Fonts (Office/WPS addins, for
 * example). Read both machine and per-user keys so those families are listed
 * too. Values are either a bare file name in the Fonts folder or a full path. */
static void fc_add_wide_font_path(const wchar_t *value, const char *fonts_dir) {
    char converted[1024], path[1024];
    if (!value || !value[0]) return;
    if (WideCharToMultiByte(CP_UTF8, 0, value, -1, converted, sizeof converted, NULL, NULL) <= 0)
        return;
    if (wcschr(value, L':') || (value[0] == L'\\' && value[1] == L'\\')) {
        if (snprintf(path, sizeof path, "%s", converted) >= (int)sizeof path) return;
    } else {
        if (snprintf(path, sizeof path, "%s\\%s", fonts_dir, converted) >= (int)sizeof path)
            return;
    }
    if (fc_has_font_ext(path)) fc_add_candidate(path);
}

static void fc_scan_registry_fonts(HKEY root, const wchar_t *subkey, const char *fonts_dir) {
    HKEY key;
    DWORD count = 0, i;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    if (RegQueryInfoKeyW(key, NULL, NULL, NULL, NULL, NULL, NULL, &count, NULL, NULL, NULL,
                         NULL) == ERROR_SUCCESS) {
        for (i = 0; i < count; i++) {
            wchar_t name[512], value[1024], expanded[1024];
            DWORD name_len = (DWORD)(sizeof name / sizeof name[0]);
            DWORD type = 0, value_len = (DWORD)(sizeof value - sizeof value[0]);
            LSTATUS st = RegEnumValueW(key, i, name, &name_len, NULL, &type, (LPBYTE)value,
                                       &value_len);
            if (st != ERROR_SUCCESS) continue;
            value[value_len / sizeof(wchar_t)] = L'\0';
            if (type == REG_EXPAND_SZ) {
                DWORD n = ExpandEnvironmentStringsW(
                    value, expanded, (DWORD)(sizeof expanded / sizeof expanded[0]));
                if (n > 0 && n <= (DWORD)(sizeof expanded / sizeof expanded[0]))
                    fc_add_wide_font_path(expanded, fonts_dir);
            } else if (type == REG_SZ) {
                fc_add_wide_font_path(value, fonts_dir);
            }
        }
    }
    RegCloseKey(key);
}

static void fc_scan_dir(const char *dir, int depth) {
    char pattern[1200];
    char name[420];
    int is_dir = 0;
    void *h;
    if (!dir || !dir[0] || depth > 4) return;
    if (snprintf(pattern, sizeof pattern, "%s\\*", dir) >= (int)sizeof pattern) return;
    h = yamd_path_find_first(pattern, name, sizeof name, &is_dir);
    while (h) {
        if (strcmp(name, ".") != 0 && strcmp(name, "..") != 0) {
            char full[1200];
            if (snprintf(full, sizeof full, "%s\\%s", dir, name) < (int)sizeof full) {
                if (is_dir)
                    fc_scan_dir(full, depth + 1);
                else if (fc_has_font_ext(name))
                    fc_add_candidate(full);
            }
        }
        if (!yamd_path_find_next(h, name, sizeof name, &is_dir)) break;
    }
    if (h) yamd_path_find_close(h);
}
#else
static void fc_scan_dir(const char *dir, int depth) {
    DIR *d;
    struct dirent *de;
    if (!dir || !dir[0] || depth > 5) return;
    d = opendir(dir);
    if (!d) return;
    while ((de = readdir(d)) != NULL) {
        char full[1200];
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (snprintf(full, sizeof full, "%s/%s", dir, de->d_name) >= (int)sizeof full) continue;
        if (yamd_path_is_dir(full))
            fc_scan_dir(full, depth + 1);
        else if (fc_has_font_ext(de->d_name))
            fc_add_candidate(full);
    }
    closedir(d);
}
#endif

static void fc_scan_installed(void) {
#if defined(_WIN32)
    const char *windir = getenv("WINDIR");
    const char *local = getenv("LOCALAPPDATA");
    char dir[1024];
    if (!windir || !windir[0]) windir = "C:\\Windows";
    if (snprintf(dir, sizeof dir, "%s\\Fonts", windir) < (int)sizeof dir) {
        fc_scan_dir(dir, 0);
        fc_scan_registry_fonts(HKEY_LOCAL_MACHINE,
                               L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", dir);
        fc_scan_registry_fonts(HKEY_CURRENT_USER,
                               L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", dir);
    }
    if (local && local[0] &&
        snprintf(dir, sizeof dir, "%s\\Microsoft\\Windows\\Fonts", local) < (int)sizeof dir)
        fc_scan_dir(dir, 0);
#else
    const char *home = getenv("HOME");
    char dir[1024];
    fc_scan_dir("/usr/share/fonts", 0);
    fc_scan_dir("/usr/local/share/fonts", 0);
    fc_scan_dir("/Library/Fonts", 0);
    fc_scan_dir("/System/Library/Fonts", 0);
    fc_scan_dir("/Network/Library/Fonts", 0);
    if (home && home[0]) {
        if (snprintf(dir, sizeof dir, "%s/.fonts", home) < (int)sizeof dir) fc_scan_dir(dir, 0);
        if (snprintf(dir, sizeof dir, "%s/.local/share/fonts", home) < (int)sizeof dir)
            fc_scan_dir(dir, 0);
        if (snprintf(dir, sizeof dir, "%s/Library/Fonts", home) < (int)sizeof dir)
            fc_scan_dir(dir, 0);
    }
#endif
}

/* Prefer the regular face of a family over bold/italic/light siblings. The
 * style name from the font's own `name` table is authoritative; the filename
 * check only breaks ties when the table leaves the subfamily empty. */
static int fc_face_score(const char *style, const char *path) {
    const char *base = strrchr(path, '/');
    const char *slash = strrchr(path, '\\');
    int score = 50;
    if (slash && (!base || slash > base)) base = slash;
    base = base ? base + 1 : path;
    if (style && style[0]) {
        if (fc_ci_contains(style, "regular") || fc_ci_contains(style, "normal") ||
            fc_ci_contains(style, "book") || fc_ci_equal(style, "Roman") ||
            strcmp(style, "标准") == 0 || strcmp(style, "常规") == 0)
            score = 100;
        else if (fc_ci_contains(style, "bold") || fc_ci_contains(style, "black") ||
                 fc_ci_contains(style, "heavy"))
            score = 20;
        else if (fc_ci_contains(style, "italic") || fc_ci_contains(style, "oblique"))
            score = 15;
        else if (fc_ci_contains(style, "light") || fc_ci_contains(style, "thin"))
            score = 25;
    }
    if (score == 50) {
        if (fc_ci_contains(base, "bold") || fc_ci_contains(base, "bd."))
            score = 20;
        else if (fc_ci_contains(base, "italic") || fc_ci_contains(base, "oblique"))
            score = 15;
        else if (fc_ci_contains(base, "light") || fc_ci_contains(base, "thin"))
            score = 25;
    }
    return score;
}

static int fc_entry_cmp(const void *a, const void *b) {
    const font_entry *ea = (const font_entry *)a;
    const font_entry *eb = (const font_entry *)b;
    const char *sa = ea->family;
    const char *sb = eb->family;
    while (*sa && *sb) {
        int ca = tolower((unsigned char)*sa);
        int cb = tolower((unsigned char)*sb);
        if (ca != cb) return ca - cb;
        sa++;
        sb++;
    }
    if (*sa || *sb) return (unsigned char)*sa - (unsigned char)*sb;
    return strcmp(ea->family, eb->family);
}

static void fc_build(void) {
    size_t i;
    if (g_fonts_built) return;
    g_fonts_built = 1;
    fc_scan_installed();
    if (g_candidate_count > 1)
        qsort(g_candidates, g_candidate_count, sizeof *g_candidates, fc_candidate_cmp);
    for (i = 0; i < g_candidate_count; i++) {
        char family[256], style[128];
        int outlines = 0, score, found = -1, j;
        if (yamd_face_probe_file(g_candidates[i], family, sizeof family, style, sizeof style,
                                 &outlines) != 0 ||
            !outlines || !family[0])
            continue;
        score = fc_face_score(style, g_candidates[i]);
        for (j = 0; j < g_font_count; j++) {
            if (!fc_ci_equal(g_fonts[j].family, family)) continue;
            found = j;
            break;
        }
        if (found >= 0) {
            if (score > g_fonts[found].score) {
                char *copy = fc_strdup(g_candidates[i]);
                if (copy) {
                    free(g_fonts[found].path);
                    g_fonts[found].path = copy;
                    g_fonts[found].score = score;
                }
            }
            continue;
        }
        {
            font_entry *grown =
                (font_entry *)realloc(g_fonts, (size_t)(g_font_count + 1) * sizeof *grown);
            if (!grown) continue;
            g_fonts = grown;
            g_fonts[g_font_count].family = fc_strdup(family);
            g_fonts[g_font_count].path = fc_strdup(g_candidates[i]);
            g_fonts[g_font_count].score = score;
            if (!g_fonts[g_font_count].family || !g_fonts[g_font_count].path) {
                free(g_fonts[g_font_count].family);
                free(g_fonts[g_font_count].path);
                continue;
            }
            g_font_count++;
        }
    }
    if (g_font_count > 1)
        qsort(g_fonts, (size_t)g_font_count, sizeof *g_fonts, fc_entry_cmp);
    for (i = 0; i < g_candidate_count; i++) free(g_candidates[i]);
    free(g_candidates);
    g_candidates = NULL;
    g_candidate_count = g_candidate_cap = 0;
}

/* Earlier builds stored shortlist ids ("simsun", "segoe-ui"); keep those
 * configs working now that ids are the font files' own family names. */
static const struct legacy_font_id {
    const char *id;
    const char *family;
} k_legacy_font_ids[] = {
    { "microsoft-yahei", "Microsoft YaHei" },
    { "simsun", "SimSun" },
    { "simhei", "SimHei" },
    { "kaiti", "KaiTi" },
    { "fangsong", "FangSong" },
    { "dengxian", "DengXian" },
    { "segoe-ui", "Segoe UI" },
    { "arial", "Arial" },
    { "times-new-roman", "Times New Roman" },
    { "georgia", "Georgia" },
    { "calibri", "Calibri" },
    { "consolas", "Consolas" },
    { "courier-new", "Courier New" },
    { "pingfang", "PingFang SC" },
    { "hiragino", "Hiragino Sans GB" },
    { "songti", "Songti SC" },
    { "heiti", "Heiti SC" },
    { "noto-sans-cjk", "Noto Sans CJK SC" },
    { "wqy-microhei", "WenQuanYi Micro Hei" },
    { "noto-serif-cjk", "Noto Serif CJK SC" },
    { "dejavu-sans", "DejaVu Sans" },
    { "dejavu-serif", "DejaVu Serif" },
    { "dejavu-sans-mono", "DejaVu Sans Mono" },
    { "liberation-sans", "Liberation Sans" },
    { "liberation-serif", "Liberation Serif" },
    { "liberation-mono", "Liberation Mono" },
};

int yamd_font_choice_count(void) {
    fc_build();
    return g_font_count + 1;
}

const char *yamd_font_choice_id(int index) {
    fc_build();
    if (index <= 0 || index > g_font_count) return "";
    return g_fonts[index - 1].family;
}

const char *yamd_font_choice_label(int index) {
    fc_build();
    if (index <= 0 || index > g_font_count) return NULL;
    return g_fonts[index - 1].family;
}

int yamd_font_choice_index(const char *id) {
    int i;
    const char *target = NULL;
    if (!id || !id[0]) return 0;
    fc_build();
    for (i = 0; i < g_font_count; i++)
        if (strcmp(g_fonts[i].family, id) == 0) return i + 1;
    for (i = 0; i < (int)(sizeof k_legacy_font_ids / sizeof k_legacy_font_ids[0]); i++) {
        if (strcmp(k_legacy_font_ids[i].id, id) == 0 ||
            fc_ci_equal(k_legacy_font_ids[i].id, id)) {
            target = k_legacy_font_ids[i].family;
            break;
        }
    }
    for (i = 0; i < g_font_count; i++) {
        if (fc_ci_equal(g_fonts[i].family, target ? target : id)) return i + 1;
    }
    return -1;
}

int yamd_font_choice_path(int index, char *out, size_t cap) {
    const char *path;
    fc_build();
    if (index <= 0 || index > g_font_count) return 0;
    path = g_fonts[index - 1].path;
    if (!path || !yamd_path_exists(path)) return 0;
    if (out && cap > 0) {
        if (strlen(path) + 1 > cap) return 0;
        snprintf(out, cap, "%s", path);
    }
    return 1;
}

int yamd_font_choice_available(int index) {
    if (index == 0) return 1;
    return yamd_font_choice_path(index, NULL, 0);
}
