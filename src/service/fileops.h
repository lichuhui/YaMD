/* File-tree operations (FR-FILE-012): create, rename, duplicate, move to the
 * trash and remove files and folders, straight on the local file system.
 * Every operation validates names (no separators, no "." or ".."), never
 * overwrites an existing entry, and reports a readable error. */
#ifndef YAMD_SERVICE_FILEOPS_H
#define YAMD_SERVICE_FILEOPS_H

#include <stddef.h>

/* The operations the file panels can ask for. The service implements the
 * file-system ones; COPY_PATH, REVEAL, NEW_WINDOW and UNDO are handled by the
 * app and share the same request numbering. */
typedef enum yamd_fsop_kind {
    YAMD_FSOP_NONE = 0,
    YAMD_FSOP_NEW_FILE,
    YAMD_FSOP_NEW_FOLDER,
    YAMD_FSOP_RENAME,
    YAMD_FSOP_DUPLICATE,
    YAMD_FSOP_TRASH,
    YAMD_FSOP_COPY_PATH,
    YAMD_FSOP_REVEAL,
    YAMD_FSOP_NEW_WINDOW,
    YAMD_FSOP_UNDO
} yamd_fsop_kind;

/* Creates `dir/name` as an empty file. Fails when it exists or the name is
 * invalid. On success writes the full path to `out`. */
int yamd_fileop_new_file(const char *dir, const char *name, char *out, size_t out_cap,
                         char *err, size_t err_cap);
/* Creates the folder `dir/name` (one level; `dir` must exist). */
int yamd_fileop_new_folder(const char *dir, const char *name, char *out, size_t out_cap,
                           char *err, size_t err_cap);
/* Renames `path` to `name` in the same folder; refuses to overwrite. */
int yamd_fileop_rename(const char *path, const char *name, char *out, size_t out_cap,
                       char *err, size_t err_cap);
/* Moves `from` to `to` (used by rename, undo and the trash); refuses to
 * overwrite an existing destination. */
int yamd_fileop_move(const char *from, const char *to, char *err, size_t err_cap);
/* Copies a file or a whole folder to the first free sibling name
 * "<stem> (copy).<ext>" / "<stem> (copy 2).<ext>" (folders: "<name> (copy)"). */
int yamd_fileop_duplicate(const char *path, char *out, size_t out_cap, char *err,
                          size_t err_cap);
/* Removes a file or a folder and everything in it (undo of create/duplicate). */
int yamd_fileop_remove(const char *path, char *err, size_t err_cap);
/* Moves `path` into `trash_dir` under a free name (name, name.2, ...); on
 * success writes the entry's new path to `out`. Undo moves it back. */
int yamd_fileop_trash(const char *path, const char *trash_dir, char *out, size_t out_cap,
                      char *err, size_t err_cap);
/* Derives the trash folder beside the config file (<config dir>/trash). */
int yamd_fileop_trash_dir_from_config(const char *config_path, char *out, size_t cap);

#endif /* YAMD_SERVICE_FILEOPS_H */
