#include "service/fileops.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#define FSOP_MAX_DEPTH 16
#define FSOP_MAX_ENTRIES 4000

static void set_err(char *err, size_t cap, const char *msg) {
    if (err && cap) snprintf(err, cap, "%s", msg);
}

static int is_sep(char c) { return c == '/' || c == '\\'; }

/* Joins a folder and a base name with '/'; a trailing separator on `dir` is
 * not doubled. */
static int join_path(const char *dir, const char *name, char *out, size_t cap) {
    size_t n = dir ? strlen(dir) : 0;
    int written;
    if (n == 0) written = snprintf(out, cap, "%s", name);
    else if (is_sep(dir[n - 1])) written = snprintf(out, cap, "%s%s", dir, name);
    else written = snprintf(out, cap, "%s/%s", dir, name);
    return written >= 0 && (size_t)written < cap;
}

/* Copies the folder part of `path` into `out` (empty for a bare name). */
static int dir_of(const char *path, char *out, size_t cap) {
    const char *sep = NULL, *p;
    size_t n;
    for (p = path; *p; p++)
        if (is_sep(*p)) sep = p;
    if (!sep) {
        if (cap == 0) return 0;
        out[0] = '\0';
        return 1;
    }
    n = (size_t)(sep - path);
    if (n == 0) n = 1; /* "/name": the folder is the root */
    if (n >= cap) return 0;
    memcpy(out, path, n);
    out[n] = '\0';
    return 1;
}

static const char *base_of(const char *path) {
    const char *base = path, *p;
    for (p = path; *p; p++)
        if (is_sep(*p)) base = p + 1;
    return base;
}

static int path_exists(const char *path) {
#if defined(_WIN32)
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return stat(path, &st) == 0;
#endif
}

static int path_is_dir(const char *path) {
#if defined(_WIN32)
    DWORD attrs = GetFileAttributesA(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int dir_create(const char *path) {
#if defined(_WIN32)
    return _mkdir(path) == 0;
#else
    return mkdir(path, 0700) == 0;
#endif
}

static int dir_remove(const char *path) {
#if defined(_WIN32)
    return _rmdir(path) == 0;
#else
    return rmdir(path) == 0;
#endif
}

static int file_delete(const char *path) {
#if defined(_WIN32)
    return DeleteFileA(path) != 0;
#else
    return unlink(path) == 0;
#endif
}

static int mkdir_p(const char *dir) {
    char buf[1200];
    size_t n = strlen(dir), i;
    if (n == 0 || n >= sizeof buf) return 0;
    memcpy(buf, dir, n + 1);
    for (i = 1; i < n; i++) {
        if (!is_sep(buf[i])) continue;
        if (i == 2 && buf[1] == ':') continue; /* drive root "C:/" */
        buf[i] = '\0';
        if (!path_is_dir(buf) && !dir_create(buf)) return 0;
        buf[i] = dir[i];
    }
    if (path_is_dir(buf)) return 1;
    return dir_create(buf);
}

/* Rejects names that would escape the folder or that the platform cannot
 * store as one path component. */
static int valid_name(const char *name, char *err, size_t cap) {
    const char *p;
    size_t n;
    if (!name || !name[0]) {
        set_err(err, cap, "a name is required");
        return 0;
    }
    n = strlen(name);
    if (n > 200) {
        set_err(err, cap, "the name is too long");
        return 0;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        set_err(err, cap, "invalid name");
        return 0;
    }
    for (p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 32 || is_sep((char)c)) {
            set_err(err, cap, "invalid name");
            return 0;
        }
#if defined(_WIN32)
        if (strchr("<>:\"|?*", (int)c)) {
            set_err(err, cap, "invalid name");
            return 0;
        }
#endif
        (void)c;
    }
    return 1;
}

/* Names in one folder, sorted for deterministic copy/remove order. */
typedef struct fsop_names {
    char **items;
    int count;
    int cap;
} fsop_names;

static void names_free(fsop_names *list) {
    int i;
    for (i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->cap = 0;
}

static int names_add(fsop_names *list, const char *name) {
    char *copy;
    if (list->count >= FSOP_MAX_ENTRIES) return 0;
    if (list->count == list->cap) {
        int nc = list->cap ? list->cap * 2 : 32;
        char **ni = (char **)realloc(list->items, (size_t)nc * sizeof *ni);
        if (!ni) return 0;
        list->items = ni;
        list->cap = nc;
    }
    copy = (char *)malloc(strlen(name) + 1);
    if (!copy) return 0;
    memcpy(copy, name, strlen(name) + 1);
    list->items[list->count++] = copy;
    return 1;
}

static int name_cmp(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* Lists a folder's child names (without "." and ".."). */
static int list_names(const char *dir, fsop_names *out, char *err, size_t cap) {
#if defined(_WIN32)
    char pattern[1200];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    if (!join_path(dir, "*", pattern, sizeof pattern)) {
        set_err(err, cap, "the path is too long");
        return 0;
    }
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        set_err(err, cap, "cannot read the folder");
        return 0;
    }
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        if (!names_add(out, fd.cFileName)) {
            FindClose(h);
            set_err(err, cap, "too many entries in the folder");
            return 0;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    struct dirent *de;
    if (!d) {
        set_err(err, cap, "cannot read the folder");
        return 0;
    }
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (!names_add(out, de->d_name)) {
            closedir(d);
            set_err(err, cap, "too many entries in the folder");
            return 0;
        }
    }
    closedir(d);
#endif
    if (out->count > 1)
        qsort(out->items, (size_t)out->count, sizeof out->items[0], name_cmp);
    return 1;
}

static int copy_file_contents(const char *src, const char *dst, char *err, size_t cap) {
    FILE *in = fopen(src, "rb");
    FILE *out;
    char buf[16384];
    size_t got;
    if (!in) {
        set_err(err, cap, "cannot read the file to copy");
        return 0;
    }
    out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        set_err(err, cap, "cannot create the copy");
        return 0;
    }
    while ((got = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, got, out) != got) {
            fclose(in);
            fclose(out);
            file_delete(dst);
            set_err(err, cap, "cannot write the copy");
            return 0;
        }
    }
    if (ferror(in)) {
        fclose(in);
        fclose(out);
        file_delete(dst);
        set_err(err, cap, "cannot read the file to copy");
        return 0;
    }
    fclose(in);
    if (fclose(out) != 0) {
        file_delete(dst);
        set_err(err, cap, "cannot write the copy");
        return 0;
    }
    return 1;
}

static int copy_tree(const char *src, const char *dst, int depth, char *err, size_t cap) {
    fsop_names names;
    int i, ok = 1;
    if (depth > FSOP_MAX_DEPTH) {
        set_err(err, cap, "the folder is nested too deeply to copy");
        return 0;
    }
    if (!dir_create(dst)) {
        set_err(err, cap, "cannot create the folder copy");
        return 0;
    }
    memset(&names, 0, sizeof names);
    if (!list_names(src, &names, err, cap)) {
        names_free(&names);
        dir_remove(dst);
        return 0;
    }
    for (i = 0; i < names.count && ok; i++) {
        char from[1200], to[1200];
        if (!join_path(src, names.items[i], from, sizeof from) ||
            !join_path(dst, names.items[i], to, sizeof to)) {
            set_err(err, cap, "the path is too long");
            ok = 0;
            break;
        }
        if (path_is_dir(from)) ok = copy_tree(from, to, depth + 1, err, cap);
        else ok = copy_file_contents(from, to, err, cap);
    }
    names_free(&names);
    if (!ok) (void)yamd_fileop_remove(dst, NULL, 0);
    return ok;
}

static int remove_tree(const char *path, int depth, char *err, size_t cap) {
    fsop_names names;
    int i, ok = 1;
    if (depth > FSOP_MAX_DEPTH) {
        set_err(err, cap, "the folder is nested too deeply to remove");
        return 0;
    }
    memset(&names, 0, sizeof names);
    if (!list_names(path, &names, err, cap)) {
        names_free(&names);
        return 0;
    }
    for (i = 0; i < names.count && ok; i++) {
        char child[1200];
        if (!join_path(path, names.items[i], child, sizeof child)) {
            set_err(err, cap, "the path is too long");
            ok = 0;
            break;
        }
        if (path_is_dir(child)) ok = remove_tree(child, depth + 1, err, cap);
        else if (!file_delete(child)) {
            set_err(err, cap, "cannot remove an entry");
            ok = 0;
        }
    }
    names_free(&names);
    if (ok && !dir_remove(path)) {
        set_err(err, cap, "cannot remove the folder");
        ok = 0;
    }
    return ok;
}

int yamd_fileop_remove(const char *path, char *err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        set_err(err, err_cap, "no file selected");
        return 0;
    }
    if (!path_exists(path)) {
        set_err(err, err_cap, "the entry no longer exists");
        return 0;
    }
    if (path_is_dir(path)) return remove_tree(path, 0, err, err_cap);
    if (!file_delete(path)) {
        set_err(err, err_cap, "cannot remove the file");
        return 0;
    }
    return 1;
}

int yamd_fileop_move(const char *from, const char *to, char *err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!from || !from[0] || !to || !to[0]) {
        set_err(err, err_cap, "no path given");
        return 0;
    }
    if (strcmp(from, to) == 0) return 1;
    if (!path_exists(from)) {
        set_err(err, err_cap, "the entry no longer exists");
        return 0;
    }
    if (path_exists(to)) {
        set_err(err, err_cap, "an entry with that name already exists");
        return 0;
    }
#if defined(_WIN32)
    if (!MoveFileA(from, to)) {
        set_err(err, err_cap, "cannot move the entry");
        return 0;
    }
#else
    if (rename(from, to) != 0) {
        set_err(err, err_cap, "cannot move the entry");
        return 0;
    }
#endif
    return 1;
}

int yamd_fileop_new_file(const char *dir, const char *name, char *out, size_t out_cap,
                         char *err, size_t err_cap) {
    char path[1200];
    if (err && err_cap) err[0] = '\0';
    if (!dir || !dir[0]) {
        set_err(err, err_cap, "no folder open");
        return 0;
    }
    if (!valid_name(name, err, err_cap)) return 0;
    if (!join_path(dir, name, path, sizeof path)) {
        set_err(err, err_cap, "the path is too long");
        return 0;
    }
    if (path_exists(path)) {
        set_err(err, err_cap, "an entry with that name already exists");
        return 0;
    }
#if defined(_WIN32)
    {
        HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                               NULL);
        if (h == INVALID_HANDLE_VALUE) {
            set_err(err, err_cap, "cannot create the file");
            return 0;
        }
        CloseHandle(h);
    }
#else
    {
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
        if (fd < 0) {
            set_err(err, err_cap, errno == EEXIST ? "an entry with that name already exists"
                                                  : "cannot create the file");
            return 0;
        }
        close(fd);
    }
#endif
    if (out && out_cap) snprintf(out, out_cap, "%s", path);
    return 1;
}

int yamd_fileop_new_folder(const char *dir, const char *name, char *out, size_t out_cap,
                           char *err, size_t err_cap) {
    char path[1200];
    if (err && err_cap) err[0] = '\0';
    if (!dir || !dir[0]) {
        set_err(err, err_cap, "no folder open");
        return 0;
    }
    if (!valid_name(name, err, err_cap)) return 0;
    if (!join_path(dir, name, path, sizeof path)) {
        set_err(err, err_cap, "the path is too long");
        return 0;
    }
    if (path_exists(path)) {
        set_err(err, err_cap, "an entry with that name already exists");
        return 0;
    }
    if (!dir_create(path)) {
        set_err(err, err_cap, "cannot create the folder");
        return 0;
    }
    if (out && out_cap) snprintf(out, out_cap, "%s", path);
    return 1;
}

int yamd_fileop_rename(const char *path, const char *name, char *out, size_t out_cap,
                       char *err, size_t err_cap) {
    char dir[1024], to[1200];
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        set_err(err, err_cap, "no file selected");
        return 0;
    }
    if (!valid_name(name, err, err_cap)) return 0;
    if (!dir_of(path, dir, sizeof dir)) {
        set_err(err, err_cap, "the path is too long");
        return 0;
    }
    if (!join_path(dir, name, to, sizeof to)) {
        set_err(err, err_cap, "the path is too long");
        return 0;
    }
    if (!yamd_fileop_move(path, to, err, err_cap)) return 0;
    if (out && out_cap) snprintf(out, out_cap, "%s", to);
    return 1;
}

/* Chooses the first free sibling name "<stem> (copy).<ext>" (or "(copy N)")
 * for a duplicate. Folders keep their name as stem. */
static int duplicate_name(const char *path, int is_dir, char *out, size_t cap) {
    const char *base = base_of(path);
    const char *dot = NULL, *p;
    size_t dir_len = (size_t)(base - path), stem_len;
    int n;
    if (!is_dir) {
        for (p = base; *p; p++)
            if (*p == '.') dot = p;
    }
    if (dot && dot > base) stem_len = (size_t)(dot - base);
    else stem_len = strlen(base);
    for (n = 1; n <= 99; n++) {
        int written;
        if (n == 1)
            written = snprintf(out, cap, "%.*s%.*s (copy)%s", (int)dir_len, path,
                               (int)stem_len, base, dot ? dot : "");
        else
            written = snprintf(out, cap, "%.*s%.*s (copy %d)%s", (int)dir_len, path,
                               (int)stem_len, base, n, dot ? dot : "");
        if (written < 0 || (size_t)written >= cap) return 0;
        if (!path_exists(out)) return 1;
    }
    return 0;
}

int yamd_fileop_duplicate(const char *path, char *out, size_t out_cap, char *err,
                          size_t err_cap) {
    char to[1200];
    int is_dir;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        set_err(err, err_cap, "no file selected");
        return 0;
    }
    if (!path_exists(path)) {
        set_err(err, err_cap, "the entry no longer exists");
        return 0;
    }
    is_dir = path_is_dir(path);
    if (!duplicate_name(path, is_dir, to, sizeof to)) {
        set_err(err, err_cap, "no free copy name");
        return 0;
    }
    if (is_dir) {
        if (!copy_tree(path, to, 0, err, err_cap)) return 0;
    } else if (!copy_file_contents(path, to, err, err_cap)) {
        return 0;
    }
    if (out && out_cap) snprintf(out, out_cap, "%s", to);
    return 1;
}

int yamd_fileop_trash(const char *path, const char *trash_dir, char *out, size_t out_cap,
                      char *err, size_t err_cap) {
    char to[1200];
    const char *base;
    int n;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        set_err(err, err_cap, "no file selected");
        return 0;
    }
    if (!trash_dir || !trash_dir[0]) {
        set_err(err, err_cap, "trash is unavailable");
        return 0;
    }
    if (!path_exists(path)) {
        set_err(err, err_cap, "the entry no longer exists");
        return 0;
    }
    if (!mkdir_p(trash_dir)) {
        set_err(err, err_cap, "cannot create the trash folder");
        return 0;
    }
    base = base_of(path);
    for (n = 1; n <= 999; n++) {
        char numbered[260];
        int written;
        if (n == 1) snprintf(numbered, sizeof numbered, "%s", base);
        else snprintf(numbered, sizeof numbered, "%s.%d", base, n);
        written = join_path(trash_dir, numbered, to, sizeof to) ? 1 : 0;
        if (!written) {
            set_err(err, err_cap, "the path is too long");
            return 0;
        }
        if (path_exists(to)) continue;
        if (!yamd_fileop_move(path, to, err, err_cap)) return 0;
        if (out && out_cap) snprintf(out, out_cap, "%s", to);
        return 1;
    }
    set_err(err, err_cap, "the trash folder is full");
    return 0;
}

int yamd_fileop_trash_dir_from_config(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (is_sep(*p)) slash = p;
    if (!slash) {
        if (cap < 9) return 0;
        snprintf(out, cap, "./trash");
        return 1;
    }
    n = (size_t)(slash - config_path);
    if (n + 7 >= cap) return 0;
    if (n == 0) {
        if (cap < 8) return 0;
        snprintf(out, cap, "/trash");
        return 1;
    }
    memcpy(out, config_path, n);
    memcpy(out + n, "/trash", 7);
    return 1;
}
