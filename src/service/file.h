/* File services: read, encode, and save by atomic replacement
 * (docs/04 §4.7.2, docs/05 NFR-STAB-009, NFR-COMPAT-008). Recovery snapshots
 * and external-change checks arrive in M5.
 *
 * All access goes through a small file-system interface so that tests can
 * replace the disk with a memory stand-in and inject write failures
 * (docs/06 §6.3.2 "内存文件系统", TC-INFRA-004).
 */
#ifndef YAMD_SERVICE_FILE_H
#define YAMD_SERVICE_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "core/doc.h"

typedef enum yamd_fs_result {
    YAMD_FS_OK = 0,
    YAMD_FS_NOT_FOUND,
    YAMD_FS_ACCESS,
    YAMD_FS_NO_SPACE,
    YAMD_FS_IO
} yamd_fs_result;

/* The system's own file system, as an interface. Tests swap in their own. */
typedef struct yamd_fs {
    void *user;
    /* Reads the whole file. `*out` is allocated with malloc and owned by the caller. */
    yamd_fs_result (*read_file)(void *user, const char *path, char **out, size_t *len);
    /* Writes `len` bytes to a temporary file next to `path`. */
    yamd_fs_result (*write_temp)(void *user, const char *path, const char *data, size_t len, char *temp_path, size_t cap);
    /* Replaces `path` with `temp_path` in one step, or fails leaving `path` alone. */
    yamd_fs_result (*replace)(void *user, const char *temp_path, const char *path);
    /* Removes a temporary file after a failure. */
    void (*discard)(void *user, const char *temp_path);
} yamd_fs;

/* The real disk. */
const yamd_fs *yamd_fs_disk(void);
yamd_fs *yamd_fs_disk_mutable(void);

/* Installs a replacement, returning the previous one. NULL restores the disk. */
const yamd_fs *yamd_fs_set(const yamd_fs *fs);

/* Reads a file into the document. A UTF-8 BOM is stripped and recorded; UTF-8
 * is tried first, then GB18030, Big5 and Shift_JIS (the order is the best a
 * detector without the user's choice can do). The newline style is recorded. */
int yamd_file_open(yamd_doc *doc, const char *path, char *err, size_t err_cap);

/* Reads a file with a known encoding; used when the caller chooses one. */
int yamd_file_open_encoding(yamd_doc *doc, const char *path, yamd_encoding encoding,
                            char *err, size_t err_cap);

/* Writes the document: same directory temporary file, then replace. Returns
 * false and writes a message to `err` on failure, leaving the original intact. */
int yamd_file_save(yamd_doc *doc, char *err, size_t err_cap);

/* The file's base name, for the window title. */
const char *yamd_file_base_name(const char *path);

#endif /* YAMD_SERVICE_FILE_H */
