/* UTF-8 path file operations (FR-IO-001 and the whole app's file layer).
 *
 * Paths inside YaMD are UTF-8 (the editor, the file picker and the command
 * line all speak UTF-8). On Windows the C runtime's fopen/remove/rename and
 * the narrow Win32 APIs use the system ANSI code page instead, so a valid
 * UTF-8 path with Chinese characters fails with "file not found" even though
 * the file is on disk. These wrappers convert to UTF-16 and call the wide
 * APIs; POSIX forwards to the standard calls. Return conventions follow the C
 * library (0/-1 for remove, rename, mkdir, rmdir; FILE* for open). */
#ifndef YAMD_SUPPORT_PATH_H
#define YAMD_SUPPORT_PATH_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

FILE *yamd_path_fopen(const char *path, const char *mode);
int yamd_path_remove(const char *path);
/* Atomic replace of `to` with `from` (temporary file rename). */
int yamd_path_replace(const char *from, const char *to);
/* Rename that refuses to overwrite an existing destination. */
int yamd_path_move(const char *from, const char *to);
int yamd_path_mkdir(const char *path);
int yamd_path_rmdir(const char *path);
/* Exclusive creation of an empty file: 0 on success, -1 with errno EEXIST when
 * the entry already exists. */
int yamd_path_create_new(const char *path);
int yamd_path_exists(const char *path);
int yamd_path_is_dir(const char *path);
int yamd_path_readonly(const char *path);

typedef struct yamd_path_stat_info {
    uint64_t size;
    int64_t mtime; /* Windows: FILETIME 100ns ticks; POSIX: nanoseconds since 1970 */
    int is_dir;
} yamd_path_stat_info;

/* 0 on success; -1 with errno set (ENOENT, EACCES, EIO) on failure. */
int yamd_path_stat(const char *path, yamd_path_stat_info *out);

/* Copies `src`'s permission bits (POSIX mode) or DACL (Windows) onto `dst`.
 * Missing `src` is not an error (new file keeps its default permissions).
 * Returns 1 on success, 0 on failure. */
int yamd_path_copy_permissions(const char *src, const char *dst);
/* Makes `path` readable/writable only by the current user (POSIX 0600,
 * Windows protected DACL with the current user SID only). Returns 1 on
 * success, 0 on failure. */
int yamd_path_restrict_user_only(const char *path);

#if defined(_WIN32)
/* Directory pattern iteration (`dir\*` or `dir\*.md`) returning UTF-8 names.
 * Returns an opaque handle on the first match, NULL when none matched. */
void *yamd_path_find_first(const char *pattern, char *name, size_t name_cap, int *is_dir);
int yamd_path_find_next(void *handle, char *name, size_t name_cap, int *is_dir);
/* Attributes of the entry the handle currently points at. mtime/ctime are
 * seconds since the Unix epoch (may be NULL). */
void yamd_path_find_info(void *handle, int *is_dir, int *hidden, uint64_t *size,
                         double *mtime, double *ctime);
void yamd_path_find_close(void *handle);
#endif

/* UTF-8 path query helpers (FR-MD-026). Returned char* strings are malloc'ed
 * and freed by the caller. */
int yamd_path_resolve_full_utf8(const char *base_dir, const char *path_utf8, char **out_abs);
int yamd_path_same_file_utf8(const char *a, const char *b);
char *yamd_path_relative_to_utf8(const char *base_dir_abs, const char *target_abs);
char *yamd_path_dirname_utf8(const char *file_path);

#ifdef __cplusplus
}
#endif

#endif
