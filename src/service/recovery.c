/* Recovery snapshots (docs/04 §4.7.3, docs/03 §3.9.9): a small atomic
 * container per document with unsaved edits, kept in <config dir>/recovery and
 * found again on the next start after a crash.
 *
 * Container layout (little-endian, fixed sizes so it reads the same on every
 * platform):
 *   0   char magic[8] = "YAMDREC1"
 *   8   uint32 version = 1
 *   12  uint32 encoding (yamd_encoding)
 *   16  uint32 bom
 *   20  uint32 eol (yamd_eol)
 *   24  uint64 caret
 *   32  uint64 anchor
 *   40  uint64 saved_at (IEEE-754 double bits)
 *   48  uint64 path_len
 *   56  uint64 text_len
 *   64  path bytes, then text bytes
 */
#include "service/file.h"
#include "service/settings.h"
#include "core/utf8.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#define RECOVERY_HEADER 64u
#define RECOVERY_MAX_PATH (1024u * 1024u)
#define RECOVERY_MAX_TEXT (1024u * 1024u * 1024u)

static void put_u32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu);
    p[3] = (unsigned char)((v >> 24) & 0xffu);
}

static uint32_t get_u32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void put_u64(unsigned char *p, uint64_t v) {
    int i;
    for (i = 0; i < 8; i++) p[i] = (unsigned char)((v >> (8 * i)) & 0xffu);
}

static uint64_t get_u64(const unsigned char *p) {
    uint64_t v = 0;
    int i;
    for (i = 7; i >= 0; i--) v = (v << 8) | (uint64_t)p[i];
    return v;
}

static uint64_t key_hash(const char *path) {
    const char *s = path ? path : "";
    uint64_t h = 1469598103934665603ull;
    size_t i;
    for (i = 0; s[i]; i++) {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ull;
    }
    return h;
}

static void snapshot_path_for(const char *dir, const char *original_path, char *out, size_t cap) {
    uint64_t h = key_hash(original_path);
    snprintf(out, cap, "%s/%016llx.snap", dir, (unsigned long long)h);
}

static int mkdir_one(const char *path) {
    int r;
#if defined(_WIN32)
    r = _mkdir(path);
#else
    r = mkdir(path, 0700);
#endif
    return r == 0 || errno == EEXIST;
}

static int mkdir_p(const char *path) {
    char buf[1024];
    size_t len, i;
    if (!path || !path[0] || strlen(path) >= sizeof buf) return 0;
    snprintf(buf, sizeof buf, "%s", path);
    len = strlen(buf);
    while (len > 1 && (buf[len - 1] == '/' || buf[len - 1] == '\\')) buf[--len] = '\0';
    i = 1;
    if (len >= 3 && ((buf[0] >= 'A' && buf[0] <= 'Z') || (buf[0] >= 'a' && buf[0] <= 'z')) &&
        buf[1] == ':' && (buf[2] == '/' || buf[2] == '\\'))
        i = 3;
    for (; i <= len; i++) {
        if (i < len && buf[i] != '/' && buf[i] != '\\') continue;
        {
            char sep = buf[i];
            buf[i] = '\0';
            if (buf[0] && !mkdir_one(buf)) return 0;
            buf[i] = sep;
        }
    }
    return 1;
}

static int sync_file(FILE *f) {
    if (fflush(f) != 0) return 0;
#if defined(_WIN32)
    if (_commit(_fileno(f)) != 0) return 0;
#else
    if (fsync(fileno(f)) != 0) return 0;
#endif
    return 1;
}

int yamd_recovery_dir_from_config(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        if (cap < 12) return 0;
        snprintf(out, cap, "./recovery");
        return 1;
    }
    n = (size_t)(slash - config_path);
    if (n + 10 >= cap) return 0;
    memcpy(out, config_path, n);
    if (n == 0) {
        if (cap < 12) return 0;
        out[0] = '\0';
        snprintf(out, cap, "/recovery");
        return 1;
    }
    memcpy(out + n, "/recovery", 10);
    return 1;
}

int yamd_recovery_dir_default(char *out, size_t cap) {
    char config[1024];
    if (!yamd_settings_default_path(config, sizeof config)) return 0;
    return yamd_recovery_dir_from_config(config, out, cap);
}

int yamd_recovery_write(const char *dir, const yamd_doc *doc, double now, char *err,
                        size_t err_cap) {
    unsigned char header[RECOVERY_HEADER];
    char file[1200], temp[1300];
    const char *path;
    size_t path_len, text_len;
    const char *text;
    FILE *f;
    int ok = 0;

    if (!dir || !dir[0] || !doc) {
        if (err) snprintf(err, err_cap, "no recovery directory");
        return 0;
    }
    text = yamd_doc_text(doc);
    if (!text && doc->len) {
        if (err) snprintf(err, err_cap, "no document text");
        return 0;
    }
    path = doc->path ? doc->path : "";
    path_len = strlen(path);
    text_len = doc->len;
    if (path_len > RECOVERY_MAX_PATH || text_len > RECOVERY_MAX_TEXT) {
        if (err) snprintf(err, err_cap, "document too large for a recovery snapshot");
        return 0;
    }
    if (!mkdir_p(dir)) {
        if (err) snprintf(err, err_cap, "cannot create recovery directory %s", dir);
        return 0;
    }
    snapshot_path_for(dir, path, file, sizeof file);
    snprintf(temp, sizeof temp, "%s.tmp", file);
    memset(header, 0, sizeof header);
    memcpy(header, "YAMDREC1", 8);
    put_u32(header + 8, 1u);
    put_u32(header + 12, (uint32_t)doc->encoding);
    put_u32(header + 16, doc->bom ? 1u : 0u);
    put_u32(header + 20, (uint32_t)doc->eol);
    put_u64(header + 24, (uint64_t)doc->caret);
    put_u64(header + 32, (uint64_t)doc->anchor);
    {
        uint64_t bits = 0;
        memcpy(&bits, &now, sizeof bits);
        put_u64(header + 40, bits);
    }
    put_u64(header + 48, (uint64_t)path_len);
    put_u64(header + 56, (uint64_t)text_len);

    f = fopen(temp, "wb");
    if (!f) {
        if (err) snprintf(err, err_cap, "cannot write %s: %s", temp, strerror(errno));
        return 0;
    }
#if !defined(_WIN32)
    (void)chmod(temp, 0600);
#endif
    ok = fwrite(header, 1, sizeof header, f) == sizeof header;
    if (ok && path_len) ok = fwrite(path, 1, path_len, f) == path_len;
    if (ok && text_len) ok = fwrite(text, 1, text_len, f) == text_len;
    if (ok) ok = sync_file(f);
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot write %s", temp);
        return 0;
    }
#if defined(_WIN32)
    if (!MoveFileExA(temp, file, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot replace %s", file);
        return 0;
    }
#else
    if (rename(temp, file) != 0) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot replace %s", file);
        return 0;
    }
#endif
    return 1;
}

int yamd_recovery_remove(const char *dir, const char *original_path) {
    char file[1200];
    if (!dir || !dir[0]) return 1;
    snapshot_path_for(dir, original_path, file, sizeof file);
    remove(file);
    return 1;
}

static int read_snapshot_file(const char *file, yamd_recovery_snapshot *out) {
    unsigned char header[RECOVERY_HEADER];
    FILE *f;
    uint32_t version;
    uint64_t path_len, text_len;
    char *path = NULL, *text = NULL;

    memset(out, 0, sizeof *out);
    f = fopen(file, "rb");
    if (!f) return 0;
    if (fread(header, 1, sizeof header, f) != sizeof header) {
        fclose(f);
        return 0;
    }
    if (memcmp(header, "YAMDREC1", 8) != 0) {
        fclose(f);
        return 0;
    }
    version = get_u32(header + 8);
    path_len = get_u64(header + 48);
    text_len = get_u64(header + 56);
    if (version != 1u || path_len > RECOVERY_MAX_PATH || text_len > RECOVERY_MAX_TEXT) {
        fclose(f);
        return 0;
    }
    path = (char *)malloc((size_t)path_len + 1);
    text = (char *)malloc((size_t)text_len + 1);
    if (!path || !text) {
        free(path);
        free(text);
        fclose(f);
        return 0;
    }
    if ((path_len && fread(path, 1, (size_t)path_len, f) != (size_t)path_len) ||
        (text_len && fread(text, 1, (size_t)text_len, f) != (size_t)text_len)) {
        free(path);
        free(text);
        fclose(f);
        return 0;
    }
    fclose(f);
    path[path_len] = '\0';
    text[text_len] = '\0';
    if (!yamd_utf8_valid(text, (size_t)text_len)) {
        free(path);
        free(text);
        return 0;
    }
    out->path = path;
    out->text = text;
    out->text_len = (size_t)text_len;
    out->encoding = (yamd_encoding)get_u32(header + 12);
    out->bom = get_u32(header + 16) != 0;
    out->eol = (yamd_eol)get_u32(header + 20);
    out->caret = (size_t)get_u64(header + 24);
    out->anchor = (size_t)get_u64(header + 32);
    {
        uint64_t bits = get_u64(header + 40);
        memcpy(&out->saved_at, &bits, sizeof out->saved_at);
    }
    return 1;
}

void yamd_recovery_snapshot_free(yamd_recovery_snapshot *snap) {
    if (!snap) return;
    free(snap->path);
    free(snap->text);
    memset(snap, 0, sizeof *snap);
}

#if defined(_WIN32)
static int scan_latest(const char *dir, yamd_recovery_snapshot *out) {
    char pattern[1200];
    WIN32_FIND_DATAA data;
    HANDLE h;
    int found = 0;
    yamd_recovery_snapshot best;
    memset(&best, 0, sizeof best);
    snprintf(pattern, sizeof pattern, "%s/*.snap", dir);
    h = FindFirstFileA(pattern, &data);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        char file[1400];
        size_t n;
        yamd_recovery_snapshot one;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        n = strlen(data.cFileName);
        if (n < 5 || strcmp(data.cFileName + n - 5, ".snap") != 0) continue;
        snprintf(file, sizeof file, "%s/%s", dir, data.cFileName);
        if (!read_snapshot_file(file, &one)) continue;
        if (!found || one.saved_at > best.saved_at) {
            if (found) yamd_recovery_snapshot_free(&best);
            best = one;
            found = 1;
        } else {
            yamd_recovery_snapshot_free(&one);
        }
    } while (FindNextFileA(h, &data));
    FindClose(h);
    if (!found) return 0;
    *out = best;
    return 1;
}
#else
static int scan_latest(const char *dir, yamd_recovery_snapshot *out) {
    DIR *d = opendir(dir);
    struct dirent *entry;
    int found = 0;
    yamd_recovery_snapshot best;
    memset(&best, 0, sizeof best);
    if (!d) return 0;
    while ((entry = readdir(d)) != NULL) {
        char file[1400];
        size_t n = strlen(entry->d_name);
        yamd_recovery_snapshot one;
        if (n < 5 || strcmp(entry->d_name + n - 5, ".snap") != 0) continue;
        snprintf(file, sizeof file, "%s/%s", dir, entry->d_name);
        if (!read_snapshot_file(file, &one)) continue;
        if (!found || one.saved_at > best.saved_at) {
            if (found) yamd_recovery_snapshot_free(&best);
            best = one;
            found = 1;
        } else {
            yamd_recovery_snapshot_free(&one);
        }
    }
    closedir(d);
    if (!found) return 0;
    *out = best;
    return 1;
}
#endif

int yamd_recovery_find(const char *dir, const char *preferred_path, yamd_recovery_snapshot *out) {
    char file[1200];
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!dir || !dir[0]) return 0;
    if (preferred_path && preferred_path[0]) {
        snapshot_path_for(dir, preferred_path, file, sizeof file);
        return read_snapshot_file(file, out);
    }
    return scan_latest(dir, out);
}
