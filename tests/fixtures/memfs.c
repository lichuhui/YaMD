#include "fixture_memfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MEMFS_MAX_FILES 64

typedef struct mem_file {
    char *path;
    char *data;
    size_t len;
    int64_t mtime;
} mem_file;

typedef struct mem_state {
    mem_file files[MEMFS_MAX_FILES];
    int file_count;
    yamd_memfs_fault fault;
    int temp_files;
    int writes;
    int replaces;
    int64_t clock;      /* bumped on every write so a test's external edit moves mtime */
} mem_state;

static mem_state *g_state;

static mem_file *find(mem_state *st, const char *path) {
    int i;
    for (i = 0; i < st->file_count; i++)
        if (strcmp(st->files[i].path, path) == 0) return &st->files[i];
    return NULL;
}

static char *copy_bytes(const void *data, size_t len) {
    char *out = (char *)malloc(len + 1);
    if (!out) return NULL;
    if (len) memcpy(out, data, len);
    out[len] = '\0';
    return out;
}

static yamd_fs_result mem_read(void *user, const char *path, char **out, size_t *len) {
    mem_state *st = (mem_state *)user;
    mem_file *f;
    *out = NULL;
    *len = 0;
    f = find(st, path);
    if (!f) return YAMD_FS_NOT_FOUND;
    *out = copy_bytes(f->data, f->len);
    if (!*out) return YAMD_FS_IO;
    *len = f->len;
    return YAMD_FS_OK;
}

static mem_file *mem_put_file(mem_state *st, const char *path, const char *data, size_t len) {
    mem_file *f = find(st, path);
    if (!f) {
        if (st->file_count >= MEMFS_MAX_FILES) return NULL;
        f = &st->files[st->file_count++];
        f->path = copy_bytes(path, strlen(path));
        f->data = NULL;
        f->len = 0;
    }
    free(f->data);
    f->data = copy_bytes(data, len);
    f->len = len;
    f->mtime = ++st->clock;
    return f->data ? f : NULL;
}

static yamd_fs_result mem_write_temp(void *user, const char *path, const char *data, size_t len,
                                     char *temp_path, size_t cap) {
    mem_state *st = (mem_state *)user;
    st->writes++;
    snprintf(temp_path, cap, "%s.yamd-tmp", path);
    if (st->fault == YAMD_MEMFS_FAULT_WRITE) {
        /* "next" means one operation: a later save must succeed. */
        st->fault = YAMD_MEMFS_FAULT_NONE;
        return YAMD_FS_NO_SPACE;
    }
    if (st->fault == YAMD_MEMFS_FAULT_ACCESS) {
        st->fault = YAMD_MEMFS_FAULT_NONE;
        return YAMD_FS_ACCESS;
    }
    if (st->fault == YAMD_MEMFS_FAULT_PARTIAL) {
        /* A write that ran out of space half way: the temporary file exists
         * with a truncated prefix of the payload and the save must remove it.
         * The next operation succeeds. */
        size_t half = len / 2;
        st->fault = YAMD_MEMFS_FAULT_NONE;
        st->temp_files++;
        if (!mem_put_file(st, temp_path, data, half)) return YAMD_FS_IO;
        return YAMD_FS_NO_SPACE;
    }
    /* The temporary file is kept in the same table under its own name, which
     * lets a test see that a failed save cleaned it up. */
    if (find(st, temp_path)) {
        mem_file *f = find(st, temp_path);
        free(f->data);
        f->data = copy_bytes(data, len);
        f->len = len;
        f->mtime = ++st->clock;
        return f->data ? YAMD_FS_OK : YAMD_FS_IO;
    }
    st->temp_files++;
    if (!mem_put_file(st, temp_path, data, len)) return YAMD_FS_IO;
    return YAMD_FS_OK;
}

static yamd_fs_result mem_replace(void *user, const char *temp_path, const char *path) {
    mem_state *st = (mem_state *)user;
    mem_file *t, *target;
    st->replaces++;
    if (st->fault == YAMD_MEMFS_FAULT_REPLACE) {
        st->fault = YAMD_MEMFS_FAULT_NONE;
        return YAMD_FS_IO;
    }
    t = find(st, temp_path);
    if (!t) return YAMD_FS_NOT_FOUND;
    target = find(st, path);
    if (!target) {
        if (st->file_count >= MEMFS_MAX_FILES) return YAMD_FS_IO;
        target = &st->files[st->file_count++];
        target->path = copy_bytes(path, strlen(path));
        target->data = NULL;
    }
    free(target->data);
    target->data = t->data;
    target->len = t->len;
    target->mtime = ++st->clock;
    t->data = NULL;
    t->len = 0;
    /* The temporary file is gone after a replace, as on a real disk. */
    free(t->path);
    t->path = NULL;
    if (st->temp_files > 0) st->temp_files--;
    {
        int i;
        for (i = 0; i < st->file_count; i++) {
            if (st->files[i].path == NULL) {
                memmove(&st->files[i], &st->files[i + 1], sizeof(mem_file) * (size_t)(st->file_count - i - 1));
                st->file_count--;
                break;
            }
        }
    }
    return YAMD_FS_OK;
}

static void mem_discard(void *user, const char *temp_path) {
    mem_state *st = (mem_state *)user;
    int i;
    for (i = 0; i < st->file_count; i++) {
        if (st->files[i].path && strcmp(st->files[i].path, temp_path) == 0) {
            free(st->files[i].path);
            free(st->files[i].data);
            memmove(&st->files[i], &st->files[i + 1], sizeof(mem_file) * (size_t)(st->file_count - i - 1));
            st->file_count--;
            st->temp_files--;
            return;
        }
    }
}

static yamd_fs_result mem_stat(void *user, const char *path, uint64_t *size, int64_t *mtime) {
    mem_state *st = (mem_state *)user;
    mem_file *f = find(st, path);
    if (!f) return YAMD_FS_NOT_FOUND;
    if (size) *size = (uint64_t)f->len;
    if (mtime) *mtime = f->mtime;
    return YAMD_FS_OK;
}

const yamd_fs *yamd_memfs_install(void) {
    yamd_fs *fs;
    yamd_memfs_reset();
    g_state = (mem_state *)calloc(1, sizeof *g_state);
    if (!g_state) return NULL;
    fs = (yamd_fs *)calloc(1, sizeof *fs);
    if (!fs) return NULL;
    fs->user = g_state;
    fs->read_file = mem_read;
    fs->write_temp = mem_write_temp;
    fs->replace = mem_replace;
    fs->discard = mem_discard;
    fs->stat_file = mem_stat;
    yamd_fs_set(fs);
    return fs;
}

void yamd_memfs_reset(void) {
    int i;
    const yamd_fs *current = yamd_fs_set(NULL);   /* back to the disk, keep the pointer we own */
    if (g_state) {
        for (i = 0; i < g_state->file_count; i++) {
            free(g_state->files[i].path);
            free(g_state->files[i].data);
        }
        free(g_state);
        g_state = NULL;
    }
    if (current && current != yamd_fs_disk()) free((void *)current);
}

int yamd_memfs_put(const char *path, const void *data, size_t len) {
    mem_file *f;
    if (!g_state) return 0;
    f = find(g_state, path);
    if (!f) {
        if (g_state->file_count >= MEMFS_MAX_FILES) return 0;
        f = &g_state->files[g_state->file_count++];
        f->path = copy_bytes(path, strlen(path));
        f->data = NULL;
        f->len = 0;
    }
    free(f->data);
    f->data = copy_bytes(data, len);
    f->len = len;
    f->mtime = ++g_state->clock;
    return f->data != NULL;
}

const char *yamd_memfs_get(const char *path, size_t *len) {
    mem_file *f;
    if (!g_state) return NULL;
    f = find(g_state, path);
    if (!f) return NULL;
    if (len) *len = f->len;
    return f->data;
}

int yamd_memfs_exists(const char *path) {
    return g_state && find(g_state, path) != NULL;
}

void yamd_memfs_fail_next(yamd_memfs_fault stage) {
    if (g_state) g_state->fault = stage;
}

int yamd_memfs_temp_count(void) {
    return g_state ? g_state->temp_files : 0;
}

int yamd_memfs_writes(void) { return g_state ? g_state->writes : 0; }
int yamd_memfs_replaces(void) { return g_state ? g_state->replaces : 0; }
