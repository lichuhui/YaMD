#include "service/file.h"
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

static const yamd_fs g_disk = {
    NULL, disk_read_file, disk_write_temp, disk_replace, disk_discard
};
static yamd_fs g_disk_mutable = {
    NULL, disk_read_file, disk_write_temp, disk_replace, disk_discard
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

/* Shared tail of opening: the document is already UTF-8. */
static int finish_open(yamd_doc *doc, const char *path, char *err, size_t err_cap) {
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
    r = g_active->read_file(g_active->user, path, &data, &len);
    if (r != YAMD_FS_OK) {
        if (err) snprintf(err, err_cap, "cannot read %s: %s", path, result_text(r));
        return 0;
    }
    {
        int ok = open_data(doc, path, data, len, encoding, err, err_cap);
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
    r = g_active->read_file(g_active->user, path, &data, &len);
    if (r != YAMD_FS_OK) {
        if (err) snprintf(err, err_cap, "cannot read %s: %s", path, result_text(r));
        return 0;
    }
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        int ok = open_utf8_data(doc, path, data, len, err, err_cap);
        free(data);
        return ok;
    }
    if (yamd_utf8_valid(data, len)) {
        int ok = open_utf8_body(doc, path, data, len, 1, err, err_cap);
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
            free(data);
            return ok;
        }
    }
    free(data);
    if (err) snprintf(err, err_cap, "%s is not UTF-8, GB18030, Big5 or Shift_JIS", path);
    return 0;
}

int yamd_file_save(yamd_doc *doc, char *err, size_t err_cap) {
    char temp[1024];
    char *encoded = NULL;
    size_t encoded_len = 0;
    yamd_fs_result r;

    temp[0] = '\0';
    if (!doc->path) {
        if (err) snprintf(err, err_cap, "the document has no path");
        return 0;
    }
    if (!yamd_encoding_encode(doc->encoding, yamd_doc_text(doc), doc->len, &encoded, &encoded_len)) {
        if (err)
            snprintf(err, err_cap, "cannot encode %s as %s: a character has no mapping",
                     doc->path, yamd_encoding_name(doc->encoding));
        return 0;
    }
    {
        char *payload;
        size_t offset = 0;
        size_t payload_len = encoded_len + (doc->bom ? 3u : 0u);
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
        r = g_active->write_temp(g_active->user, doc->path, payload, payload_len, temp, sizeof temp);
        free(payload);
    }
    if (r != YAMD_FS_OK) {
        /* A failed write can leave a half-written temporary file behind (a
         * full disk, a driver error, a read-only directory); removing it here
         * keeps the directory clean and the original file is never touched
         * (NFR-STAB-009, TC-FILE-004/005). */
        if (temp[0] && g_active->discard) g_active->discard(g_active->user, temp);
        if (err) snprintf(err, err_cap, "cannot write %s: %s", doc->path, result_text(r));
        return 0;
    }
    r = g_active->replace(g_active->user, temp, doc->path);
    if (r != YAMD_FS_OK) {
        g_active->discard(g_active->user, temp);
        if (err) snprintf(err, err_cap, "cannot replace %s: %s", doc->path, result_text(r));
        return 0;
    }
    doc->modified = 0;
    return 1;
}

const char *yamd_file_base_name(const char *path) {
    const char *base = path, *p;
    if (!path) return "";
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}
