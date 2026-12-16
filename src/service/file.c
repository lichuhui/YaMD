#include "service/file.h"
#include "core/grapheme.h"
#include "core/text_util.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#else
#  include <errno.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

/* ---- the disk implementation ---- */

#if !defined(_WIN32)
/* Maps errno to YaMD's result. Windows reports failures through the Win32 API
 * rather than errno, so this is only built where it is used: as a static
 * function nothing calls it there, which -Wunused-function rightly reports. */
static yamd_fs_result disk_errno_result(int e) {
    switch (e) {
    case ENOENT: return YAMD_FS_NOT_FOUND;
    case EACCES: case EPERM: case EROFS: return YAMD_FS_ACCESS;
    case ENOSPC: return YAMD_FS_NO_SPACE;
    default: return YAMD_FS_IO;
    }
}
#endif

static yamd_fs_result disk_read_file(void *user, const char *path, char **out, size_t *len) {
    FILE *f;
    long size;
    char *data;
    size_t got;
    (void)user;

    *out = NULL;
    *len = 0;
    f = fopen(path, "rb");
    if (!f) {
#if defined(_WIN32)
        return YAMD_FS_NOT_FOUND;
#else
        return disk_errno_result(errno);
#endif
    }
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return YAMD_FS_IO; }
    size = ftell(f);
    if (size < 0) { fclose(f); return YAMD_FS_IO; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return YAMD_FS_IO; }
    data = (char *)malloc((size_t)size + 1);
    if (!data) { fclose(f); return YAMD_FS_IO; }
    got = fread(data, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { free(data); return YAMD_FS_IO; }
    data[size] = '\0';
    *out = data;
    *len = (size_t)size;
    return YAMD_FS_OK;
}

static yamd_fs_result disk_write_temp(void *user, const char *path, const char *data, size_t len,
                                      char *temp_path, size_t cap) {
    FILE *f;
    size_t written;
    (void)user;
    snprintf(temp_path, cap, "%s.yamd-tmp", path);
    f = fopen(temp_path, "wb");
    if (!f) {
#if defined(_WIN32)
        return YAMD_FS_ACCESS;
#else
        return disk_errno_result(errno);
#endif
    }
    written = len ? fwrite(data, 1, len, f) : 0;
    if (written != len) {
        fclose(f);
        remove(temp_path);
        return YAMD_FS_NO_SPACE;
    }
    /* Flush to the disk before the rename: a crash between the two must not
     * leave a half-written file where the original was (NFR-STAB-009). */
    if (fflush(f) != 0) { fclose(f); remove(temp_path); return YAMD_FS_IO; }
#if defined(_WIN32)
    if (_commit(_fileno(f)) != 0) { fclose(f); remove(temp_path); return YAMD_FS_IO; }
#else
    if (fsync(fileno(f)) != 0) { fclose(f); remove(temp_path); return YAMD_FS_IO; }
#endif
    if (fclose(f) != 0) { remove(temp_path); return YAMD_FS_IO; }
    return YAMD_FS_OK;
}

static yamd_fs_result disk_replace(void *user, const char *temp_path, const char *path) {
    (void)user;
#if defined(_WIN32)
    if (MoveFileExA(temp_path, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return YAMD_FS_OK;
    return YAMD_FS_ACCESS;
#else
    if (rename(temp_path, path) == 0) return YAMD_FS_OK;
    return disk_errno_result(errno);
#endif
}

static void disk_discard(void *user, const char *temp_path) {
    (void)user;
    if (temp_path && temp_path[0]) remove(temp_path);
}

static yamd_fs_result disk_stat_file(void *user, const char *path, uint64_t *size, int64_t *mtime) {
    (void)user;
#if defined(_WIN32)
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) {
        DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) return YAMD_FS_NOT_FOUND;
        if (code == ERROR_ACCESS_DENIED) return YAMD_FS_ACCESS;
        return YAMD_FS_IO;
    }
    if (size) *size = ((uint64_t)data.nFileSizeHigh << 32) | (uint64_t)data.nFileSizeLow;
    /* FILETIME is 100-nanosecond ticks since 1601; opaque, only compared for equality. */
    if (mtime)
        *mtime = ((int64_t)data.ftLastWriteTime.dwHighDateTime << 32) |
                 (int64_t)data.ftLastWriteTime.dwLowDateTime;
    return YAMD_FS_OK;
#else
    struct stat st;
    if (stat(path, &st) != 0) return disk_errno_result(errno);
    if (size) *size = (uint64_t)st.st_size;
    if (mtime) {
#if defined(__APPLE__)
        *mtime = (int64_t)st.st_mtimespec.tv_sec * 1000000000LL + (int64_t)st.st_mtimespec.tv_nsec;
#else
        *mtime = (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
#endif
    }
    return YAMD_FS_OK;
#endif
}

static const yamd_fs g_disk = {
    NULL, disk_read_file, disk_write_temp, disk_replace, disk_discard, disk_stat_file
};
static yamd_fs g_disk_mutable = {
    NULL, disk_read_file, disk_write_temp, disk_replace, disk_discard, disk_stat_file
};

const yamd_fs *yamd_fs_disk(void) { return &g_disk; }
yamd_fs *yamd_fs_disk_mutable(void) { return &g_disk_mutable; }

static const yamd_fs *g_active = &g_disk;

const yamd_fs *yamd_fs_set(const yamd_fs *fs) {
    const yamd_fs *prev = g_active;
    g_active = fs ? fs : &g_disk;
    return prev;
}

/* ---- open and save ---- */

static const char *result_text(yamd_fs_result r) {
    switch (r) {
    case YAMD_FS_OK: return "ok";
    case YAMD_FS_NOT_FOUND: return "file not found";
    case YAMD_FS_ACCESS: return "access denied";
    case YAMD_FS_NO_SPACE: return "no space left on device";
    default: return "I/O error";
    }
}

/* ---- file identity and external-change detection (docs/04 §4.7.4) ---- */

uint64_t yamd_file_digest(const char *data, size_t len) {
    uint64_t h = 1469598103934665603ull;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= (unsigned char)data[i];
        h *= 1099511628211ull;
    }
    return h;
}

static int query_stat(const char *path, int64_t *mtime) {
    uint64_t size = 0;
    int64_t stamp = 0;
    *mtime = 0;
    if (!g_active->stat_file) return 0;
    if (g_active->stat_file(g_active->user, path, &size, &stamp) != YAMD_FS_OK) return 0;
    *mtime = stamp;
    return 1;
}

static void identity_record(yamd_file_identity *id, const char *data, size_t len, int64_t mtime,
                            int have_mtime) {
    id->valid = 1;
    id->size = (uint64_t)len;
    id->mtime = have_mtime ? mtime : 0;
    id->digest = yamd_file_digest(data, len);
}

/* Records the identity of the file just read. Called after a successful read
 * before the raw buffer is freed. */
static void record_open_identity(yamd_doc *doc, const char *path, const char *data, size_t len,
                                 int64_t mtime, int have_mtime) {
    (void)path;
    identity_record(&doc->identity, data, len, mtime, have_mtime);
}

int yamd_file_check_external(const yamd_doc *doc, int *changed) {
    uint64_t size = 0;
    int64_t mtime = 0;
    yamd_fs_result r;

    if (changed) *changed = 0;
    if (!doc || !doc->path || !doc->identity.valid) return 0;
    /* The quick check: size and modification stamp. Only when one of them moved
     * is the file read and digested, so the periodic poll costs a stat when
     * nothing changed (docs/04 §4.7.4). */
    if (g_active->stat_file) {
        r = g_active->stat_file(g_active->user, doc->path, &size, &mtime);
        if (r == YAMD_FS_NOT_FOUND) return 0;   /* gone: saving recreates it */
        if (r != YAMD_FS_OK) return -1;
        if (size == doc->identity.size && mtime == doc->identity.mtime) return 0;
    }
    {
        char *data = NULL;
        size_t len = 0;
        int differs;
        r = g_active->read_file(g_active->user, doc->path, &data, &len);
        if (r == YAMD_FS_NOT_FOUND) return 0;
        if (r != YAMD_FS_OK) return -1;
        differs = !((uint64_t)len == doc->identity.size &&
                    yamd_file_digest(data, len) == doc->identity.digest);
        free(data);
        if (changed) *changed = differs;
    }
    return 0;
}

/* Shared tail of opening: the document is already UTF-8. */
static int finish_open(yamd_doc *doc, const char *path, char *err, size_t err_cap) {
    int read_only;
    /* `path` may be doc->path itself (yamd_file_reload): read its attributes
     * before set_path frees the old string (found by ASan). */
    read_only = yamd_file_path_readonly(path);
    doc->eol = yamd_text_detect_eol(yamd_doc_text(doc), doc->len);
    /* Opening reads from the top. M0 put the caret at the end so that "open a
     * file, type, save" appended - a scaffold for a canvas with no way to place
     * a caret, and now a visible defect: the rendered view scrolls to the caret,
     * so a 10 MB file would open on its last screen and the reader would have
     * to scroll back up to start reading. A caller that wants the end says so
     * (yamd_doc_to_end, TC-INFRA-007). */
    doc->caret = 0;
    doc->anchor = 0;
    if (!yamd_doc_set_path(doc, path)) {
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    doc->modified = 0;
    doc->file_readonly = read_only;
    return 1;
}

/* `validated` says the caller has already established that the bytes are UTF-8.
 * A byte order mark is three bytes of the same encoding, so it stays true for
 * the text after it. yamd_file_open checks the buffer once to decide whether the
 * file is UTF-8 at all; without this flag the document would check the same
 * 10 MB again, and the second scan is 30 ms of the open (TC-LAY-014). */
static int open_utf8_body(yamd_doc *doc, const char *path, const char *data, size_t len,
                          int validated, char *err, size_t err_cap) {
    size_t offset = 0;
    int bom = 0;
    int ok;
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        bom = 1;
        offset = 3;
    }
    ok = validated ? yamd_doc_set_text_validated(doc, data + offset, len - offset)
                   : yamd_doc_set_text(doc, data + offset, len - offset);
    if (!ok) {
        if (err) snprintf(err, err_cap, "%s is not valid UTF-8", path);
        return 0;
    }
    doc->encoding = YAMD_ENC_UTF8;
    doc->bom = bom;
    return finish_open(doc, path, err, err_cap);
}

static int open_utf8_data(yamd_doc *doc, const char *path, const char *data, size_t len,
                          char *err, size_t err_cap) {
    return open_utf8_body(doc, path, data, len, 0, err, err_cap);
}

static int open_encoded_data(yamd_doc *doc, const char *path, const char *data, size_t len,
                             yamd_encoding encoding, char *err, size_t err_cap) {
    char *utf8 = NULL;
    size_t utf8_len = 0;
    if (!yamd_encoding_decode(encoding, data, len, &utf8, &utf8_len)) {
        if (err) snprintf(err, err_cap, "%s is not valid %s", path, yamd_encoding_name(encoding));
        return 0;
    }
    if (!yamd_doc_set_text(doc, utf8, utf8_len)) {
        free(utf8);
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    free(utf8);
    doc->encoding = encoding;
    doc->bom = 0;
    return finish_open(doc, path, err, err_cap);
}

static int open_data(yamd_doc *doc, const char *path, const char *data, size_t len,
                     yamd_encoding encoding, char *err, size_t err_cap) {
    if (encoding == YAMD_ENC_UTF8) return open_utf8_data(doc, path, data, len, err, err_cap);
    return open_encoded_data(doc, path, data, len, encoding, err, err_cap);
}

int yamd_file_open_encoding(yamd_doc *doc, const char *path, yamd_encoding encoding,
                            char *err, size_t err_cap) {
    char *data = NULL;
    size_t len = 0;
    yamd_fs_result r;

    if (!path || !path[0]) {
        if (err) snprintf(err, err_cap, "no path given");
        return 0;
    }
    doc->identity.valid = 0;
    r = g_active->read_file(g_active->user, path, &data, &len);
    if (r != YAMD_FS_OK) {
        if (err) snprintf(err, err_cap, "cannot read %s: %s", path, result_text(r));
        return 0;
    }
    {
        int64_t mtime = 0;
        int have_mtime = query_stat(path, &mtime);
        int ok = open_data(doc, path, data, len, encoding, err, err_cap);
        if (ok) record_open_identity(doc, path, data, len, mtime, have_mtime);
        free(data);
        return ok;
    }
}

int yamd_file_open(yamd_doc *doc, const char *path, char *err, size_t err_cap) {
    static const yamd_encoding k_fallbacks[] = {
        YAMD_ENC_GB18030, YAMD_ENC_BIG5, YAMD_ENC_SHIFT_JIS
    };
    char *data = NULL;
    size_t len = 0;
    yamd_fs_result r;
    size_t i;

    if (!path || !path[0]) {
        if (err) snprintf(err, err_cap, "no path given");
        return 0;
    }
    doc->identity.valid = 0;
    r = g_active->read_file(g_active->user, path, &data, &len);
    if (r != YAMD_FS_OK) {
        if (err) snprintf(err, err_cap, "cannot read %s: %s", path, result_text(r));
        return 0;
    }
    {
        int64_t mtime = 0;
        int have_mtime = query_stat(path, &mtime);
        if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
            (unsigned char)data[2] == 0xBF) {
            int ok = open_utf8_data(doc, path, data, len, err, err_cap);
            if (ok) record_open_identity(doc, path, data, len, mtime, have_mtime);
            free(data);
            return ok;
        }
        if (yamd_utf8_valid(data, len)) {
            int ok = open_utf8_body(doc, path, data, len, 1, err, err_cap);
            if (ok) record_open_identity(doc, path, data, len, mtime, have_mtime);
            free(data);
            return ok;
        }
        for (i = 0; i < sizeof k_fallbacks / sizeof k_fallbacks[0]; i++) {
            char *utf8 = NULL;
            size_t utf8_len = 0;
            if (yamd_encoding_decode(k_fallbacks[i], data, len, &utf8, &utf8_len)) {
                int ok;
                free(utf8);
                ok = open_encoded_data(doc, path, data, len, k_fallbacks[i], err, err_cap);
                if (ok) record_open_identity(doc, path, data, len, mtime, have_mtime);
                free(data);
                return ok;
            }
        }
    }
    free(data);
    if (err) snprintf(err, err_cap, "%s is not UTF-8, GB18030, Big5 or Shift_JIS", path);
    return 0;
}

/* Encodes the document as it must appear on disk: its encoding, its BOM and
 * its newline bytes exactly as the buffer holds them. The caller frees `*out`. */
static int build_payload(yamd_doc *doc, char **out, size_t *out_len, char *err, size_t err_cap) {
    char *encoded = NULL;
    size_t encoded_len = 0;
    char *payload;
    size_t offset = 0;
    size_t payload_len;

    *out = NULL;
    *out_len = 0;
    if (!yamd_encoding_encode(doc->encoding, yamd_doc_text(doc), doc->len, &encoded, &encoded_len)) {
        if (err)
            snprintf(err, err_cap, "cannot encode %s as %s: a character has no mapping",
                     doc->path ? doc->path : "", yamd_encoding_name(doc->encoding));
        return 0;
    }
    payload_len = encoded_len + (doc->bom ? 3u : 0u);
    payload = (char *)malloc(payload_len ? payload_len : 1);
    if (!payload) {
        free(encoded);
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    if (doc->bom) {
#if defined(_WIN32)
        unsigned char *bytes = (unsigned char *)payload;
        bytes[0] = 0xEFu;
        bytes[1] = 0xBBu;
        bytes[2] = 0xBFu;
#else
        payload[0] = (char)0xEFu;
        payload[1] = (char)0xBBu;
        payload[2] = (char)0xBFu;
#endif
        offset = 3;
    }
    if (encoded_len) memcpy(payload + offset, encoded, encoded_len);
    free(encoded);
    *out = payload;
    *out_len = payload_len;
    return 1;
}

/* Temporary file next to `target`, then replace. The original is untouched on
 * any failure; a half-written temporary file is removed on a write failure. */
static int write_atomic(const char *target, const char *payload, size_t payload_len, char *err,
                        size_t err_cap) {
    char temp[1024];
    yamd_fs_result r;

    temp[0] = '\0';
    r = g_active->write_temp(g_active->user, target, payload, payload_len, temp, sizeof temp);
    if (r != YAMD_FS_OK) {
        /* A failed write can leave a half-written temporary file behind (a
         * full disk, a driver error, a read-only directory); removing it here
         * keeps the directory clean and the original file is never touched
         * (NFR-STAB-009, TC-FILE-004/005). */
        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);
        if (err) snprintf(err, err_cap, "cannot write %s: %s", target, result_text(r));
        return 0;
    }
    r = g_active->replace(g_active->user, temp, target);
    if (r != YAMD_FS_OK) {
        g_active->discard(g_active->user, temp);
        if (err) snprintf(err, err_cap, "cannot replace %s: %s", target, result_text(r));
        return 0;
    }
    return 1;
}

static int save_document(yamd_doc *doc, int overwrite_external, char *err, size_t err_cap) {
    char *payload = NULL;
    size_t payload_len = 0;
    int changed = 0;

    if (!doc->path) {
        if (err) snprintf(err, err_cap, "the document has no path");
        return 0;
    }
    if (!overwrite_external) {
        int rc = yamd_file_check_external(doc, &changed);
        if (rc != 0) {
            if (err) snprintf(err, err_cap, "cannot check %s: %s", doc->path, result_text(YAMD_FS_IO));
            return 0;
        }
        if (changed) {
            if (err) snprintf(err, err_cap, "%s changed on disk; not overwritten", doc->path);
            return 0;
        }
    }
    if (!build_payload(doc, &payload, &payload_len, err, err_cap)) return 0;
    if (!write_atomic(doc->path, payload, payload_len, err, err_cap)) {
        free(payload);
        return 0;
    }
    {
        int64_t mtime = 0;
        int have_mtime = query_stat(doc->path, &mtime);
        identity_record(&doc->identity, payload, payload_len, mtime, have_mtime);
    }
    free(payload);
    doc->modified = 0;
    return 1;
}

int yamd_file_save(yamd_doc *doc, char *err, size_t err_cap) {
    return save_document(doc, 0, err, err_cap);
}

int yamd_file_save_overwrite(yamd_doc *doc, char *err, size_t err_cap) {
    return save_document(doc, 1, err, err_cap);
}

int yamd_file_save_copy(yamd_doc *doc, const char *copy_path, char *err, size_t err_cap) {
    char *payload = NULL;
    size_t payload_len = 0;
    int ok;

    if (!doc) return 0;
    if (!copy_path || !copy_path[0]) {
        if (err) snprintf(err, err_cap, "no copy path given");
        return 0;
    }
    if (!build_payload(doc, &payload, &payload_len, err, err_cap)) return 0;
    ok = write_atomic(copy_path, payload, payload_len, err, err_cap);
    free(payload);
    return ok;
}

int yamd_file_save_as(yamd_doc *doc, const char *path, char *err, size_t err_cap) {
    char *copy = NULL;
    char *payload = NULL;
    size_t payload_len = 0;
    int ok = 0;

    if (!doc || !path || !path[0]) {
        if (err) snprintf(err, err_cap, "no path given");
        return 0;
    }
    copy = (char *)malloc(strlen(path) + 1);
    if (!copy) {
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    memcpy(copy, path, strlen(path) + 1);
    if (!build_payload(doc, &payload, &payload_len, err, err_cap)) {
        free(copy);
        return 0;
    }
    if (write_atomic(copy, payload, payload_len, err, err_cap)) {
        int64_t mtime = 0;
        int have_mtime = query_stat(copy, &mtime);
        int read_only = yamd_file_path_readonly(copy);
        if (yamd_doc_set_path(doc, copy)) {
            identity_record(&doc->identity, payload, payload_len, mtime, have_mtime);
            doc->modified = 0;
            doc->file_readonly = read_only;
            doc->readonly_user = 0;
            ok = 1;
        } else if (err) {
            snprintf(err, err_cap, "out of memory");
        }
    }
    free(payload);
    free(copy);
    return ok;
}

int yamd_file_reload(yamd_doc *doc, char *err, size_t err_cap) {
    size_t caret, anchor, len;
    yamd_encoding encoding;
    int ok;

    if (!doc || !doc->path) {
        if (err) snprintf(err, err_cap, "the document has no path");
        return 0;
    }
    caret = doc->caret;
    anchor = doc->anchor;
    encoding = doc->encoding;
    if (encoding == YAMD_ENC_UTF8) ok = yamd_file_open(doc, doc->path, err, err_cap);
    else ok = yamd_file_open_encoding(doc, doc->path, encoding, err, err_cap);
    if (!ok) return 0;
    len = doc->len;
    if (caret > len) caret = len;
    if (anchor > len) anchor = len;
    {
        const char *text = yamd_doc_text(doc);
        while (caret > 0 && !yamd_grapheme_is_boundary(text, len, caret)) caret--;
        while (anchor > 0 && !yamd_grapheme_is_boundary(text, len, anchor)) anchor--;
    }
    doc->caret = caret;
    doc->anchor = anchor;
    doc->modified = 0;
    return 1;
}

static int path_exists(const char *path) {
    if (g_active->stat_file)
        return g_active->stat_file(g_active->user, path, NULL, NULL) == YAMD_FS_OK;
    {
        char *data = NULL;
        size_t len = 0;
        yamd_fs_result r = g_active->read_file(g_active->user, path, &data, &len);
        free(data);
        return r == YAMD_FS_OK;
    }
}

int yamd_file_copy_path(const char *path, char *out, size_t out_cap) {
    const char *base, *p, *dot = NULL;
    size_t dir_len, stem_len;
    int n;

    if (!path || !path[0] || !out || out_cap == 0) return 0;
    base = path;
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    dir_len = (size_t)(base - path);
    for (p = base; *p; p++) {
        if (*p == '.') dot = p;
    }
    if (dot && dot > base) stem_len = (size_t)(dot - base);
    else stem_len = strlen(base);
    for (n = 1; n <= 99; n++) {
        int written;
        if (n == 1)
            written = snprintf(out, out_cap, "%.*s%.*s (copy)%s", (int)dir_len, path,
                               (int)stem_len, base, dot ? dot : "");
        else
            written = snprintf(out, out_cap, "%.*s%.*s (copy %d)%s", (int)dir_len, path,
                               (int)stem_len, base, n, dot ? dot : "");
        if (written < 0 || (size_t)written >= out_cap) return 0;
        if (!path_exists(out)) return 1;
    }
    return 0;
}

int yamd_file_path_readonly(const char *path) {
    if (!path || !path[0]) return 0;
#if defined(_WIN32)
    {
        DWORD attrs = GetFileAttributesA(path);
        if (attrs == INVALID_FILE_ATTRIBUTES) return 0;
        return (attrs & FILE_ATTRIBUTE_READONLY) != 0;
    }
#else
    {
        struct stat st;
        if (stat(path, &st) != 0) return 0;
        return (st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0;
    }
#endif
}

const char *yamd_file_base_name(const char *path) {
    const char *base = path, *p;
    if (!path) return "";
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}
