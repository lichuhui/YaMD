#include "service/workspace.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

/* ---- small helpers ------------------------------------------------------- */

static int ascii_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int name_compare_ci(const char *a, const char *b) {
    while (*a && *b) {
        int ca = ascii_lower((unsigned char)*a), cb = ascii_lower((unsigned char)*b);
        if (ca != cb) return ca < cb ? -1 : 1;
        a++;
        b++;
    }
    if (*a || *b) return *a ? 1 : -1;
    return 0;
}

/* Natural order: runs of digits compare by numeric value, then case-insensitive
 * name. Leading zeros break a numeric tie by shorter run first, and the
 * remaining bytes decide the result so the order is total and stable. */
static int name_compare_natural(const char *a, const char *b) {
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            const char *sa = a, *sb = b;
            size_t na, nb;
            int i;
            while (*a == '0') a++;
            while (*b == '0') b++;
            na = 0;
            nb = 0;
            while (a[na] >= '0' && a[na] <= '9') na++;
            while (b[nb] >= '0' && b[nb] <= '9') nb++;
            if (na != nb) return na < nb ? -1 : 1;
            for (i = 0; i < (int)na; i++) {
                if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
            }
            /* Same numeric value: fewer leading zeros first, then continue. */
            {
                size_t za = (size_t)(a - sa), zb = (size_t)(b - sb);
                if (za != zb) return za < zb ? -1 : 1;
            }
            a += na;
            b += nb;
            continue;
        }
        {
            int ca = ascii_lower((unsigned char)*a), cb = ascii_lower((unsigned char)*b);
            if (ca != cb) return ca < cb ? -1 : 1;
        }
        a++;
        b++;
    }
    if (*a || *b) return *a ? 1 : -1;
    return 0;
}

static int glob_match_ci(const char *pattern, const char *name) {
    const char *star = NULL, *retry = NULL;
    while (*name) {
        if (*pattern == '*') {
            star = pattern++;
            retry = name;
        } else if (*pattern == '?' ||
                   ascii_lower((unsigned char)*pattern) == ascii_lower((unsigned char)*name)) {
            pattern++;
            name++;
        } else if (star) {
            pattern = star + 1;
            name = ++retry;
        } else {
            return 0;
        }
    }
    while (*pattern == '*') pattern++;
    return *pattern == '\0';
}

int yamd_workspace_fuzzy_score(const char *query, const char *text) {
    int qi = 0, qlen, score = 0, last = -1, consecutive = 0, i;
    int basename_start = 0;
    if (!query || !text) return -1;
    qlen = (int)strlen(query);
    if (qlen == 0) return 0;
    for (i = 0; text[i]; i++)
        if (text[i] == '/' || text[i] == '\\') basename_start = i + 1;
    for (i = 0; text[i] && qi < qlen; i++) {
        if (ascii_lower((unsigned char)text[i]) != ascii_lower((unsigned char)query[qi]))
            continue;
        if (last >= 0) {
            int gap = i - last - 1;
            if (gap == 0) {
                consecutive++;
                score += 12 + consecutive * 4;
            } else {
                consecutive = 0;
                score += 4 - gap;
            }
        } else {
            score += 8 - i + (i >= basename_start ? 6 : 0);
        }
        last = i;
        qi++;
    }
    if (qi < qlen) return -1;
    score -= (int)strlen(text) / 4;
    return score > 0 ? score : 1;
}

int yamd_workspace_is_markdown_name(const char *name) {
    static const char *const k_ext[] = { ".md", ".markdown", ".mdown", ".mkd", ".qmd" };
    size_t len, i;
    if (!name) return 0;
    len = strlen(name);
    for (i = 0; i < sizeof k_ext / sizeof k_ext[0]; i++) {
        size_t el = strlen(k_ext[i]);
        if (len > el && name_compare_ci(name + len - el, k_ext[i]) == 0) return 1;
    }
    return 0;
}

static void path_join(char *out, size_t cap, const char *dir, const char *name) {
    size_t n = dir ? strlen(dir) : 0;
    char sep = '/';
    if (n == 0) {
        snprintf(out, cap, "%s", name);
        return;
    }
    if (dir[n - 1] == '/' || dir[n - 1] == '\\') {
        snprintf(out, cap, "%s%s", dir, name);
        return;
    }
    if (strchr(dir, '\\') && !strchr(dir, '/')) sep = '\\';
    snprintf(out, cap, "%s%c%s", dir, sep, name);
}

int yamd_workspace_root_from_document(const char *path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    if (!path || !path[0]) return 0;
    for (p = path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        snprintf(out, cap, ".");
        return 1;
    }
    n = (size_t)(slash - path);
    if (n == 0) {
        snprintf(out, cap, "%c", path[0]);
        return 1;
    }
    if (n >= cap) n = cap - 1;
    memcpy(out, path, n);
    out[n] = '\0';
    return 1;
}

/* ---- expanded folder list ------------------------------------------------ */

static int expanded_find(const yamd_workspace *ws, const char *rel) {
    int i;
    if (!ws || !rel) return -1;
    for (i = 0; i < ws->expanded_count; i++)
        if (strcmp(ws->expanded[i], rel) == 0) return i;
    return -1;
}

int yamd_workspace_is_expanded(const yamd_workspace *ws, const char *rel) {
    return expanded_find(ws, rel) >= 0;
}

void yamd_workspace_set_expanded(yamd_workspace *ws, const char *rel, int open) {
    int at;
    if (!ws || !rel || !rel[0]) return;
    at = expanded_find(ws, rel);
    if (open) {
        char *copy;
        if (at >= 0) return;
        if (ws->expanded_count >= ws->expanded_cap) {
            int nc = ws->expanded_cap ? ws->expanded_cap * 2 : 8;
            char **ne = (char **)realloc(ws->expanded, sizeof *ne * (size_t)nc);
            if (!ne) return;
            ws->expanded = ne;
            ws->expanded_cap = nc;
        }
        copy = (char *)malloc(strlen(rel) + 1);
        if (!copy) return;
        memcpy(copy, rel, strlen(rel) + 1);
        ws->expanded[ws->expanded_count++] = copy;
    } else if (at >= 0) {
        free(ws->expanded[at]);
        for (; at + 1 < ws->expanded_count; at++) ws->expanded[at] = ws->expanded[at + 1];
        ws->expanded_count--;
    }
}

/* ---- raw directory listing ------------------------------------------------ */

typedef struct ws_raw_entry {
    char *name;
    int is_dir;
    int hidden;
    uint64_t size;
    double modified;
    double created;
} ws_raw_entry;

typedef struct ws_raw_list {
    ws_raw_entry *items;
    int count;
    int cap;
} ws_raw_list;

static void raw_list_free(ws_raw_list *list) {
    int i;
    if (!list) return;
    for (i = 0; i < list->count; i++) free(list->items[i].name);
    free(list->items);
    memset(list, 0, sizeof *list);
}

static int raw_list_push(ws_raw_list *list, const char *name, int is_dir, int hidden,
                         uint64_t size, double modified, double created) {
    ws_raw_entry *e;
    if (list->count >= list->cap) {
        int nc = list->cap ? list->cap * 2 : 16;
        ws_raw_entry *ni = (ws_raw_entry *)realloc(list->items, sizeof *ni * (size_t)nc);
        if (!ni) return 0;
        list->items = ni;
        list->cap = nc;
    }
    e = &list->items[list->count];
    e->name = (char *)malloc(strlen(name) + 1);
    if (!e->name) return 0;
    memcpy(e->name, name, strlen(name) + 1);
    e->is_dir = is_dir;
    e->hidden = hidden;
    e->size = size;
    e->modified = modified;
    e->created = created;
    list->count++;
    return 1;
}

#if defined(_WIN32)
static double filetime_seconds(const FILETIME *ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft->dwLowDateTime;
    u.HighPart = ft->dwHighDateTime;
    return ((double)u.QuadPart - 116444736000000000.0) / 10000000.0;
}

static int list_dir_raw(const char *dir, ws_raw_list *list) {
    char pattern[YAMD_WORKSPACE_PATH_MAX + 8];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    path_join(pattern, sizeof pattern, dir, "*");
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        uint64_t size;
        int hidden;
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        hidden = ((fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0) || fd.cFileName[0] == '.';
        size = ((uint64_t)fd.nFileSizeHigh << 32) | (uint64_t)fd.nFileSizeLow;
        if (!raw_list_push(list, fd.cFileName,
                           (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, hidden, size,
                           filetime_seconds(&fd.ftLastWriteTime),
                           filetime_seconds(&fd.ftCreationTime)))
            break;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return 0;
}
#else
static int list_dir_raw(const char *dir, ws_raw_list *list) {
    DIR *d;
    struct dirent *de;
    d = opendir(dir && dir[0] ? dir : ".");
    if (!d) return 0;
    while ((de = readdir(d)) != NULL) {
        char full[YAMD_WORKSPACE_PATH_MAX + 256];
        struct stat st;
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (strlen(dir) + strlen(de->d_name) + 2 >= sizeof full) continue;
        path_join(full, sizeof full, dir, de->d_name);
        if (stat(full, &st) != 0) continue;
        if (!raw_list_push(list, de->d_name, S_ISDIR(st.st_mode) ? 1 : 0,
                           de->d_name[0] == '.', (uint64_t)st.st_size,
                           (double)st.st_mtime, (double)st.st_ctime))
            break;
    }
    closedir(d);
    return 0;
}
#endif

static const yamd_workspace *g_cmp_ws;

static int cmp_raw_entry(const void *va, const void *vb) {
    const ws_raw_entry *a = (const ws_raw_entry *)va;
    const ws_raw_entry *b = (const ws_raw_entry *)vb;
    int r;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;
    switch (g_cmp_ws ? g_cmp_ws->sort : YAMD_WS_SORT_NATURAL) {
    case YAMD_WS_SORT_NAME:
        r = name_compare_ci(a->name, b->name);
        break;
    case YAMD_WS_SORT_MODIFIED:
        r = a->modified == b->modified ? 0 : (a->modified > b->modified ? -1 : 1);
        break;
    case YAMD_WS_SORT_CREATED:
        r = a->created == b->created ? 0 : (a->created > b->created ? -1 : 1);
        break;
    case YAMD_WS_SORT_NATURAL:
    default:
        r = name_compare_natural(a->name, b->name);
        break;
    }
    if (r == 0) r = name_compare_natural(a->name, b->name);
    return r;
}

/* ---- scanning ------------------------------------------------------------- */

static void entry_free(yamd_ws_entry *e) {
    free(e->name);
    free(e->rel);
    free(e->path);
    memset(e, 0, sizeof *e);
}

static void workspace_clear_entries(yamd_workspace *ws) {
    int i;
    if (!ws) return;
    for (i = 0; i < ws->count; i++) entry_free(&ws->entries[i]);
    ws->count = 0;
}

static int entry_push(yamd_workspace *ws, const char *name, const char *rel, const char *path,
                      int is_dir, int depth, uint64_t size, double modified, double created) {
    yamd_ws_entry *e;
    if (ws->count >= YAMD_WORKSPACE_MAX_ENTRIES) return -1;
    if (ws->count >= ws->cap) {
        int nc = ws->cap ? ws->cap * 2 : 32;
        yamd_ws_entry *ne = (yamd_ws_entry *)realloc(ws->entries, sizeof *ne * (size_t)nc);
        if (!ne) return -1;
        ws->entries = ne;
        ws->cap = nc;
    }
    e = &ws->entries[ws->count];
    memset(e, 0, sizeof *e);
    e->name = (char *)malloc(strlen(name) + 1);
    e->rel = (char *)malloc(strlen(rel) + 1);
    e->path = (char *)malloc(strlen(path) + 1);
    if (!e->name || !e->rel || !e->path) {
        entry_free(e);
        return -1;
    }
    memcpy(e->name, name, strlen(name) + 1);
    memcpy(e->rel, rel, strlen(rel) + 1);
    memcpy(e->path, path, strlen(path) + 1);
    e->is_dir = is_dir;
    e->depth = depth;
    e->expanded = is_dir ? yamd_workspace_is_expanded(ws, rel) : 0;
    e->size = size;
    e->modified = modified;
    e->created = created;
    e->subtree_end = ws->count + 1;
    return ws->count++;
}

static int file_visible(const yamd_workspace *ws, const ws_raw_entry *raw) {
    if (raw->hidden && !ws->show_hidden) return 0;
    if (!ws->show_non_markdown && !yamd_workspace_is_markdown_name(raw->name)) return 0;
    if (ws->filter[0] && !glob_match_ci(ws->filter, raw->name)) return 0;
    return 1;
}

static void scan_dir(yamd_workspace *ws, const char *dirpath, const char *relprefix, int depth,
                     const volatile int *cancel) {
    ws_raw_list list;
    int i;
    if (cancel && *cancel) return;
    if (depth > YAMD_WORKSPACE_MAX_DEPTH || ws->count >= YAMD_WORKSPACE_MAX_ENTRIES) return;
    memset(&list, 0, sizeof list);
    list_dir_raw(dirpath, &list);
    g_cmp_ws = ws;
    if (list.count > 1) qsort(list.items, (size_t)list.count, sizeof list.items[0], cmp_raw_entry);
    for (i = 0; i < list.count; i++) {
        ws_raw_entry *raw = &list.items[i];
        char rel[YAMD_WORKSPACE_PATH_MAX + 256];
        if (cancel && *cancel) break;
        char full[YAMD_WORKSPACE_PATH_MAX + 256];
        if (ws->count >= YAMD_WORKSPACE_MAX_ENTRIES) break;
        if (raw->hidden && !ws->show_hidden) continue;
        if (relprefix[0])
            snprintf(rel, sizeof rel, "%s/%s", relprefix, raw->name);
        else
            snprintf(rel, sizeof rel, "%s", raw->name);
        if (strlen(dirpath) + strlen(raw->name) + 2 >= sizeof full) continue;
        path_join(full, sizeof full, dirpath, raw->name);
        if (raw->is_dir) {
            int idx = entry_push(ws, raw->name, rel, full, 1, depth, raw->size, raw->modified,
                                 raw->created);
            int before;
            if (idx < 0) continue;
            before = ws->count;
            scan_dir(ws, full, rel, depth + 1, cancel);
            if (ws->count == before) {
                /* Empty after filtering: a folder with no visible file is not
                 * part of the Markdown tree. It is the last entry because no
                 * child was appended. */
                ws->count--;
                entry_free(&ws->entries[ws->count]);
            } else {
                ws->entries[idx].subtree_end = ws->count;
            }
        } else {
            if (!file_visible(ws, raw)) continue;
            (void)entry_push(ws, raw->name, rel, full, 0, depth, raw->size, raw->modified,
                             raw->created);
        }
    }
    raw_list_free(&list);
}

void yamd_workspace_init(yamd_workspace *ws) {
    if (!ws) return;
    memset(ws, 0, sizeof *ws);
    ws->sort = YAMD_WS_SORT_NATURAL;
}

void yamd_workspace_free(yamd_workspace *ws) {
    int i;
    if (!ws) return;
    workspace_clear_entries(ws);
    free(ws->entries);
    for (i = 0; i < ws->expanded_count; i++) free(ws->expanded[i]);
    free(ws->expanded);
    memset(ws, 0, sizeof *ws);
}

void yamd_workspace_set_root(yamd_workspace *ws, const char *root) {
    int i;
    if (!ws) return;
    if (!root) root = "";
    if (strcmp(ws->root, root) == 0) return;
    snprintf(ws->root, sizeof ws->root, "%s", root);
    workspace_clear_entries(ws);
    for (i = 0; i < ws->expanded_count; i++) free(ws->expanded[i]);
    ws->expanded_count = 0;
    ws->scanned = 0;
}

void yamd_workspace_set_sort(yamd_workspace *ws, yamd_ws_sort sort) {
    if (!ws) return;
    if (sort < YAMD_WS_SORT_NATURAL || sort > YAMD_WS_SORT_CREATED) sort = YAMD_WS_SORT_NATURAL;
    ws->sort = sort;
}

void yamd_workspace_set_show_hidden(yamd_workspace *ws, int show) {
    if (ws) ws->show_hidden = show ? 1 : 0;
}

void yamd_workspace_set_show_non_markdown(yamd_workspace *ws, int show) {
    if (ws) ws->show_non_markdown = show ? 1 : 0;
}

void yamd_workspace_set_filter(yamd_workspace *ws, const char *filter) {
    if (!ws) return;
    snprintf(ws->filter, sizeof ws->filter, "%s", filter ? filter : "");
}

int yamd_workspace_refresh_interruptible(yamd_workspace *ws, const volatile int *cancel) {
    if (!ws) return 0;
    workspace_clear_entries(ws);
    ws->scanned = 1;
    if (ws->root[0]) scan_dir(ws, ws->root, "", 0, cancel);
    return cancel && *cancel ? 0 : 1;
}

int yamd_workspace_refresh(yamd_workspace *ws) {
    return yamd_workspace_refresh_interruptible(ws, NULL);
}

void yamd_workspace_clone_settings(const yamd_workspace *src, yamd_workspace *dst) {
    int i;
    if (!dst) return;
    yamd_workspace_init(dst);
    if (!src) return;
    snprintf(dst->root, sizeof dst->root, "%s", src->root);
    dst->sort = src->sort;
    dst->show_hidden = src->show_hidden;
    dst->show_non_markdown = src->show_non_markdown;
    snprintf(dst->filter, sizeof dst->filter, "%s", src->filter);
    for (i = 0; i < src->expanded_count; i++)
        yamd_workspace_set_expanded(dst, src->expanded[i], 1);
}

void yamd_workspace_adopt(yamd_workspace *ws, yamd_workspace *scanned) {
    int i;
    if (!ws || !scanned) return;
    workspace_clear_entries(ws);
    free(ws->entries);
    ws->entries = scanned->entries;
    ws->count = scanned->count;
    ws->cap = scanned->cap;
    ws->scanned = scanned->scanned;
    scanned->entries = NULL;
    scanned->count = 0;
    scanned->cap = 0;
    scanned->scanned = 0;
    for (i = 0; i < ws->count; i++)
        ws->entries[i].expanded = yamd_workspace_is_expanded(ws, ws->entries[i].rel);
}

/* ---- walk Markdown files (search / quick open reuse) ---------------------- */

typedef struct walk_ctx {
    yamd_ws_file_visit_fn visit;
    void *user;
    int count;
    int stopped;
} walk_ctx;

static void walk_dir(const char *dirpath, const char *relprefix, int depth, walk_ctx *ctx) {
    ws_raw_list list;
    if (ctx->stopped || depth > YAMD_WORKSPACE_MAX_DEPTH || ctx->count >= 10000) return;
    memset(&list, 0, sizeof list);
    list_dir_raw(dirpath, &list);
    /* Walk in name order for deterministic search results; the comparator uses
     * the workspace pointer only for its sort mode, so a local workspace with
     * NAME order is enough. (The pointer is set only for this qsort call.) */
    {
        yamd_workspace order;
        memset(&order, 0, sizeof order);
        order.sort = YAMD_WS_SORT_NAME;
        g_cmp_ws = &order;
        if (list.count > 1) qsort(list.items, (size_t)list.count, sizeof list.items[0], cmp_raw_entry);
        g_cmp_ws = NULL;
    }
    for (int i = 0; i < list.count && !ctx->stopped; i++) {
        ws_raw_entry *raw = &list.items[i];
        char rel[YAMD_WORKSPACE_PATH_MAX + 256];
        char full[YAMD_WORKSPACE_PATH_MAX + 256];
        if (raw->hidden) continue;
        if (relprefix[0])
            snprintf(rel, sizeof rel, "%s/%s", relprefix, raw->name);
        else
            snprintf(rel, sizeof rel, "%s", raw->name);
        if (strlen(dirpath) + strlen(raw->name) + 2 >= sizeof full) continue;
        path_join(full, sizeof full, dirpath, raw->name);
        if (raw->is_dir) {
            walk_dir(full, rel, depth + 1, ctx);
        } else if (yamd_workspace_is_markdown_name(raw->name)) {
            ctx->count++;
            if (!ctx->visit(ctx->user, full, rel)) ctx->stopped = 1;
        }
    }
    raw_list_free(&list);
}

int yamd_workspace_walk_markdown(const char *root, yamd_ws_file_visit_fn visit, void *user) {
    walk_ctx ctx;
    if (!root || !root[0] || !visit) return 0;
    memset(&ctx, 0, sizeof ctx);
    ctx.visit = visit;
    ctx.user = user;
    walk_dir(root, "", 0, &ctx);
    return ctx.count;
}
