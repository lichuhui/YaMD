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
    /* Reads the file's size and modification stamp without reading its bytes.
     * `mtime` is an opaque platform value; only equality is meaningful. A NULL
     * entry means the stand-in cannot stat, and external-change detection
     * falls back to reading the file. */
    yamd_fs_result (*stat_file)(void *user, const char *path, uint64_t *size, int64_t *mtime);
} yamd_fs;

/* The real disk. */
const yamd_fs *yamd_fs_disk(void);
yamd_fs *yamd_fs_disk_mutable(void);

/* Installs a replacement, returning the previous one. NULL restores the disk. */
const yamd_fs *yamd_fs_set(const yamd_fs *fs);

/* The active file system (the installed replacement, or the disk). Services
 * that write their own files use this so tests can inject a stand-in. */
const yamd_fs *yamd_fs_active(void);

/* Reads a file into the document. A UTF-8 BOM is stripped and recorded; UTF-8
 * is tried first, then GB18030, Big5 and Shift_JIS (the order is the best a
 * detector without the user's choice can do). The newline style is recorded. */
int yamd_file_open(yamd_doc *doc, const char *path, char *err, size_t err_cap);

/* Reads a file with a known encoding; used when the caller chooses one. */
int yamd_file_open_encoding(yamd_doc *doc, const char *path, yamd_encoding encoding,
                            char *err, size_t err_cap);

/* Writes the document: same directory temporary file, then replace. Returns
 * false and writes a message to `err` on failure, leaving the original intact.
 *
 * Before writing, the file on disk is compared with the document's file
 * identity: if another program changed it since the document was opened or last
 * saved, the save is refused ("changed on disk") so the external version is
 * never silently overwritten (NFR-STAB-011). The application asks the user
 * what to do and then calls yamd_file_save_overwrite or yamd_file_reload. */
int yamd_file_save(yamd_doc *doc, char *err, size_t err_cap);

/* Saves unconditionally, replacing whatever is on disk, and records the new
 * file identity. Used after the user chose "keep my edits and overwrite". */
int yamd_file_save_overwrite(yamd_doc *doc, char *err, size_t err_cap);

/* Reloads the file from disk into the document, keeping the path and clamping
 * the caret/selection into the new text. The document's modified flag is
 * cleared and its undo history is dropped; the file identity is recorded
 * again. Returns false and leaves the document as it was on a read error. */
int yamd_file_reload(yamd_doc *doc, char *err, size_t err_cap);

/* Compares the file on disk with the document's file identity. `*changed` is
 * set to 1 when the file's bytes differ from what was recorded, 0 when the
 * quick size/mtime check matches or the content digest confirms they are the
 * same. Returns 0 on success and -1 when the file cannot be examined (a missing
 * file counts as "not changed": saving recreates it). */
int yamd_file_check_external(const yamd_doc *doc, int *changed);

/* Saves the current document text to another path (encoding, BOM and newline
 * bytes preserved as they are) without changing the document's path, its
 * modified flag or its file identity. Used by the conflict dialog's "save a
 * copy" choice: the original file on disk is not touched. */
int yamd_file_save_copy(yamd_doc *doc, const char *copy_path, char *err, size_t err_cap);

/* Save As: writes the document to `path` atomically, then makes that path the
 * document's path: the modified flag clears, the file identity is recorded and
 * the read-only flag reflects the new file. The old file on disk is left as it
 * was. Returns false and leaves the document unchanged on failure. */
int yamd_file_save_as(yamd_doc *doc, const char *path, char *err, size_t err_cap);

/* Chooses the first free sibling name like "<stem> (copy).md", "<stem> (copy
 * 2).md" next to `path`. Returns 1 when a name was written, 0 when the path is
 * unusable or the buffer is too small. */
int yamd_file_copy_path(const char *path, char *out, size_t out_cap);

/* 64-bit FNV-1a digest of a byte range, the content summary of the identity. */
uint64_t yamd_file_digest(const char *data, size_t len);

/* ---- background save (NFR-PERF-033) ----
 *
 * Saving a document at least YAMD_BG_SAVE_MIN_BYTES long runs the blocking
 * part (temporary file, flush/fsync, atomic replace) on one worker thread; the
 * UI thread only checks the external file, encodes the payload into a buffer
 * and submits it. The worker returns a result the app collects next frame to
 * clear the modified flag and record the new file identity. */
#define YAMD_BG_SAVE_MIN_BYTES (64u * 1024u)

typedef struct yamd_save_result {
    char path[1024];
    int ok;
    char err[256];
    uint64_t size;      /* bytes written (the payload length) */
    uint64_t digest;    /* FNV-1a digest of the payload written */
    int64_t mtime;      /* file stamp after the replace */
    int have_mtime;
} yamd_save_result;

/* Encodes the document for saving into a malloc'd buffer (encoding, BOM,
 * newline bytes exactly as the buffer holds them); no disk access. */
int yamd_file_prepare_payload(yamd_doc *doc, char **out, size_t *out_len, char *err,
                              size_t err_cap);

/* Applies a completed background save to `doc`: records the file identity of
 * what was written and, when `clear_modified` is set, clears the modified
 * flag. */
void yamd_file_apply_save_result(yamd_doc *doc, const yamd_save_result *res,
                                 int clear_modified);

typedef struct yamd_save_writer yamd_save_writer;
yamd_save_writer *yamd_save_writer_new(void);
void yamd_save_writer_free(yamd_save_writer *w);
/* Queues writing `payload` (malloc'd, ownership passes to the writer on
 * success) to `path` with the same temp+fsync+replace sequence. Returns 1 on
 * success, 0 with `err` filled (caller keeps payload). */
int yamd_save_writer_submit(yamd_save_writer *w, const char *path, char *payload,
                            size_t len, char *err, size_t err_cap);
/* Non-blocking: takes one finished job into `out` and returns 1, or 0 when
 * nothing has finished yet. */
int yamd_save_writer_poll(yamd_save_writer *w, yamd_save_result *out);
/* Waits until every queued write finished (results stay for poll). Returns 1
 * when the last write succeeded. */
int yamd_save_writer_flush(yamd_save_writer *w);

/* ---- recovery snapshots (docs/04 §4.7.3, docs/03 §3.9.9) ----
 *
 * Every document with unsaved modifications gets a snapshot in the per-user
 * recovery directory; the user's own file is never touched. All three
 * platforms use the same container: a fixed little-endian header naming the
 * original path, encoding/BOM/newline metadata, caret, snapshot time and the
 * UTF-8 buffer length, followed by the path bytes and the buffer. Writes are
 * atomic (same-directory temporary file, then replace) and POSIX files are
 * created user-only (0600, directory 0700).
 */
typedef struct yamd_recovery_snapshot {
    char *path;          /* malloc'd original file path ("" for an untitled document) */
    char *text;          /* malloc'd UTF-8 buffer */
    size_t text_len;
    yamd_encoding encoding;
    int bom;
    yamd_eol eol;
    size_t caret, anchor;
    double saved_at;
} yamd_recovery_snapshot;

/* The recovery directory belonging to a config path: the config file's
 * directory with "/recovery" appended. A path with no separator uses
 * "./recovery"; an empty/NULL path fails. */
int yamd_recovery_dir_from_config(const char *config_path, char *out, size_t cap);

/* The same for the default config.jsonc location (honours YAMD_CONFIG). */
int yamd_recovery_dir_default(char *out, size_t cap);

/* Writes (or replaces) the snapshot for `doc` in `dir`. An untitled document
 * uses the empty path as its key, so its draft can be recovered too. Returns 1
 * on success; on failure returns 0 with a message in `err`. */
int yamd_recovery_write(const char *dir, const yamd_doc *doc, double now, char *err,
                        size_t err_cap);

/* Removes the snapshot for a document with original path `original_path`
 * (NULL or "" for untitled). Removing a snapshot that is not there succeeds. */
int yamd_recovery_remove(const char *dir, const char *original_path);

/* The snapshot file path for a document with original path `original_path`.
 * Returns 1 when `dir` is set and the path fits. */
int yamd_recovery_file_path(const char *dir, const char *original_path, char *out, size_t cap);

/* Serializes a snapshot (header + original path + UTF-8 text) into a malloc'd
 * buffer the caller frees. Runs on the UI thread before the background writer
 * (NFR-PERF-034): one copy of the buffer, no disk access. Returns 1 on success,
 * 0 with a message in `err`. */
int yamd_recovery_serialize(const yamd_doc *doc, double now, unsigned char **out, size_t *len,
                            char *err, size_t err_cap);

/* Background snapshot writer (NFR-PERF-034): a single worker thread drains a
 * queue of snapshot writes (temp file + flush + replace) and removals, so the
 * UI frame only pays for serialization. */
typedef struct yamd_recovery_writer yamd_recovery_writer;
yamd_recovery_writer *yamd_recovery_writer_new(void);
void yamd_recovery_writer_free(yamd_recovery_writer *w);
/* Queues a write of `data` (malloc'd; ownership passes to the writer on
 * success) to `file_path`; any missing parent directories are created by the
 * worker. Returns 1 on success, 0 with `err` on failure (caller keeps data). */
int yamd_recovery_writer_submit(yamd_recovery_writer *w, const char *file_path,
                                unsigned char *data, size_t len, char *err, size_t err_cap);
/* Waits until every queued write is done; returns 1 when all succeeded. */
int yamd_recovery_writer_flush(yamd_recovery_writer *w);
/* Waits for queued writes, then removes `file_path` (a missing file is fine). */
int yamd_recovery_writer_remove(yamd_recovery_writer *w, const char *file_path, char *err,
                                size_t err_cap);
/* Takes the last background failure message, if any. Returns 1 when one was
 * waiting. */
int yamd_recovery_writer_take_error(yamd_recovery_writer *w, char *out, size_t cap);

/* Looks for a snapshot to recover at startup. With a non-empty
 * `preferred_path`, only the snapshot for that path qualifies; NULL (or "")
 * scans the directory and returns the most recently written snapshot, for
 * drafts and for starting with no file argument. On success fills `out` with
 * malloc'd strings (free with yamd_recovery_snapshot_free) and returns 1;
 * returns 0 when there is none or the file is unreadable/corrupt. */
int yamd_recovery_find(const char *dir, const char *preferred_path, yamd_recovery_snapshot *out);
/* Like yamd_recovery_find(dir, NULL), but only accepts an untitled draft (a
 * snapshot whose stored original path is empty). Used at startup after a
 * session restored named tabs, so an unsaved untitled tab is recovered too. */
int yamd_recovery_find_untitled(const char *dir, yamd_recovery_snapshot *out);
void yamd_recovery_snapshot_free(yamd_recovery_snapshot *snap);

/* The file's base name, for the window title. */
const char *yamd_file_base_name(const char *path);

/* Is the named file read-only on disk (Windows read-only attribute, POSIX no
 * write permission bit)? A missing path is not read-only. Used when opening a
 * file to enter read-only mode automatically (FR-FILE-010). */
int yamd_file_path_readonly(const char *path);

#endif /* YAMD_SERVICE_FILE_H */
