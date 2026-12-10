#include "service/file.h"
#include "core/text_util.h"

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

int yamd_file_open(yamd_doc *doc, const char *path, char *err, size_t err_cap) {
    char *data = NULL;
    size_t len = 0, offset = 0;
    int bom = 0;
    yamd_fs_result r;

    if (!path || !path[0]) {
        if (err) snprintf(err, err_cap, "no path given");
        return 0;
    }
    /* The caller supplies an initialised document (see core/doc.h); opening
     * replaces its contents, so a re-open does not keep the previous file. */
    r = g_active->read_file(g_active->user, path, &data, &len);
    if (r != YAMD_FS_OK) {
        if (err) snprintf(err, err_cap, "cannot read %s: %s", path, result_text(r));
        return 0;
    }
    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&
        (unsigned char)data[2] == 0xBF) {
        bom = 1;
        offset = 3;
    }
    if (!yamd_doc_set_text(doc, data + offset, len - offset)) {
        free(data);
        if (err) snprintf(err, err_cap, "%s is not valid UTF-8", path);
        return 0;
    }
    free(data);
    doc->bom = bom;
    doc->eol = yamd_text_detect_eol(yamd_doc_text(doc), doc->len);
    /* Opening puts the caret at the end: the M0 flow is "open a file, type,
     * save" and docs/06 TC-INFRA-007 expects the typed character at the end.
     * M4's editor puts the caret where the user clicks instead. */
    doc->caret = doc->len;
    doc->anchor = doc->len;
    if (!yamd_doc_set_path(doc, path)) {
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    doc->modified = 0;
    return 1;
}

int yamd_file_save(yamd_doc *doc, char *err, size_t err_cap) {
    char temp[1024];
    yamd_fs_result r;
    size_t write_len;

    if (!doc->path) {
        if (err) snprintf(err, err_cap, "the document has no path");
        return 0;
    }
    /* The BOM is restored on the way out so an untouched file round trips byte for byte. */
    write_len = doc->len;
    {
        char *payload;
        size_t offset = 0;
        payload = (char *)malloc(write_len + 3);
        if (!payload) {
            if (err) snprintf(err, err_cap, "out of memory");
            return 0;
        }
        if (doc->bom) {
#if defined(_WIN32)
            /* char is signed there, so the BOM is written through an unsigned view. */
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
        if (write_len) memcpy(payload + offset, yamd_doc_text(doc), write_len);
        r = g_active->write_temp(g_active->user, doc->path, payload, write_len + offset, temp, sizeof temp);
        free(payload);
    }
    if (r != YAMD_FS_OK) {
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
