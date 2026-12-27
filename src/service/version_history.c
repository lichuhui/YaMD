#include "service/version_history.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#endif

#define VH_NAMES_CAP 256
#define VH_NAME_MAX 64

static void vh_key(const char *s, char out[17]) {
    unsigned long long h = 1469598103934665603ULL;
    while (*s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;
    }
    snprintf(out, 17, "%016llx", h);
}

static int vh_mkdir_one(const char *p) {
#if defined(_WIN32)
    (void)_mkdir(p);
#else
    (void)mkdir(p, 0755);
#endif
    return 1;
}

static int vh_dir_exists(const char *p) {
#if defined(_WIN32)
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int vh_mkdirs(char *path) {
    size_t i, n = strlen(path);
    if (n >= YAMD_VERSION_HISTORY_PATH_MAX - 64) return 0;
    for (i = 1; i < n; i++) {
        if (path[i] == '/' || path[i] == '\\') {
            char saved = path[i];
            path[i] = '\0';
            (void)vh_mkdir_one(path);
            path[i] = saved;
        }
    }
    (void)vh_mkdir_one(path);
    return vh_dir_exists(path);
}

static void vh_dir_for(const char *store_root, const char *doc_path, char out[YAMD_VERSION_HISTORY_PATH_MAX]) {
    char key[17];
    vh_key(doc_path, key);
    snprintf(out, YAMD_VERSION_HISTORY_PATH_MAX, "%s/%s", store_root, key);
}

static int vh_is_snapshot_name(const char *name) {
    size_t n = strlen(name);
    return n >= 8 && n < VH_NAME_MAX && name[0] >= '0' && name[0] <= '9' &&
           strcmp(name + n - 3, ".md") == 0;
}

static int vh_list_dir(const char *dir, char names[VH_NAMES_CAP][VH_NAME_MAX]) {
    int count = 0;
#if defined(_WIN32)
    char pat[YAMD_VERSION_HISTORY_PATH_MAX];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (vh_is_snapshot_name(fd.cFileName)) {
            if (count < VH_NAMES_CAP)
                snprintf(names[count], VH_NAME_MAX, "%s", fd.cFileName);
            count++;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return 0;
    while ((e = readdir(d)) != NULL) {
        if (vh_is_snapshot_name(e->d_name)) {
            if (count < VH_NAMES_CAP)
                snprintf(names[count], VH_NAME_MAX, "%s", e->d_name);
            count++;
        }
    }
    closedir(d);
#endif
    return count;
}

static int cmp_asc(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

static int cmp_desc(const void *a, const void *b) {
    return -strcmp((const char *)a, (const char *)b);
}

static int vh_file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}

static int vh_prune(const char *dir, int max_keep) {
    for (;;) {
        char names[VH_NAMES_CAP][VH_NAME_MAX];
        char full[YAMD_VERSION_HISTORY_PATH_MAX];
        int count = vh_list_dir(dir, names);
        int nwrite = count < VH_NAMES_CAP ? count : VH_NAMES_CAP;
        int i, del;
        if (count <= max_keep) return 1;
        qsort(names, (size_t)nwrite, sizeof names[0], cmp_asc);
        del = count - max_keep;
        if (del > nwrite) del = nwrite;
        for (i = 0; i < del; i++) {
            snprintf(full, sizeof full, "%s/%s", dir, names[i]);
            if (remove(full) != 0) return 0;
        }
        if (count < VH_NAMES_CAP) return 1;
    }
}

int yamd_version_history_record(const char *store_root, const char *doc_path,
                                const char *text, size_t len, int max_keep) {
    char root_copy[YAMD_VERSION_HISTORY_PATH_MAX];
    char dir[YAMD_VERSION_HISTORY_PATH_MAX];
    char path[YAMD_VERSION_HISTORY_PATH_MAX];
    char name[VH_NAME_MAX];
    unsigned long long ts_ms;
    unsigned seq;
    FILE *f = NULL;
    int wrote;

    if (!store_root || !store_root[0] || !doc_path || !doc_path[0] ||
        (!text && len > 0)) return 0;
    if (max_keep <= 0) max_keep = YAMD_VERSION_HISTORY_DEFAULT_KEEP;
    if (strlen(store_root) >= sizeof root_copy - 2) return 0;
    snprintf(root_copy, sizeof root_copy, "%s", store_root);
    if (!vh_mkdirs(root_copy)) return 0;
    vh_dir_for(root_copy, doc_path, dir);
    if (!vh_mkdirs(dir)) return 0;

    ts_ms = (unsigned long long)(yamd_clock_system() * 1000.0);
    for (seq = 0; seq < 1000; seq++) {
        snprintf(name, sizeof name, "%020llu_%03u.md", ts_ms, seq);
        snprintf(path, sizeof path, "%s/%s", dir, name);
        if (!vh_file_exists(path)) break;
    }
    if (seq == 1000) return 0;

    f = fopen(path, "wb");
    if (!f) return 0;
    wrote = (len == 0 || fwrite(text, 1, len, f) == len);
    if (fflush(f) != 0) wrote = 0;
    if (fclose(f) != 0) wrote = 0;
    if (!wrote) {
        (void)remove(path);
        return 0;
    }
    return vh_prune(dir, max_keep);
}

int yamd_version_history_list(const char *store_root, const char *doc_path,
                              char (*paths)[YAMD_VERSION_HISTORY_PATH_MAX],
                              int max_out) {
    char dir[YAMD_VERSION_HISTORY_PATH_MAX];
    char names[VH_NAMES_CAP][VH_NAME_MAX];
    int count, nwrite, i;

    if (!store_root || !store_root[0] || !doc_path || !doc_path[0]) return 0;
    vh_dir_for(store_root, doc_path, dir);
    count = vh_list_dir(dir, names);
    nwrite = count < VH_NAMES_CAP ? count : VH_NAMES_CAP;
    qsort(names, (size_t)nwrite, sizeof names[0], cmp_desc);
    if (paths && max_out > 0) {
        int limit = nwrite < max_out ? nwrite : max_out;
        for (i = 0; i < limit; i++)
            snprintf(paths[i], YAMD_VERSION_HISTORY_PATH_MAX, "%s/%s", dir, names[i]);
    }
    return count;
}
