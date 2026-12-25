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
#include "service/i18n.h"
#include "support/path.h"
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
#  include <pthread.h>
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
    r = yamd_path_mkdir(path);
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

int yamd_recovery_file_path(const char *dir, const char *original_path, char *out, size_t cap) {
    if (!dir || !dir[0] || !out || cap == 0) return 0;
    snapshot_path_for(dir, original_path, out, cap);
    return 1;
}

int yamd_recovery_serialize(const yamd_doc *doc, double now, unsigned char **out, size_t *len,
                            char *err, size_t err_cap) {
    unsigned char header[RECOVERY_HEADER];
    const char *path, *text;
    size_t path_len, text_len, total;
    unsigned char *buf;

    if (out) *out = NULL;
    if (len) *len = 0;
    if (!doc) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("no document"));
        return 0;
    }
    text = yamd_doc_text(doc);
    if (!text && doc->len) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("no document text"));
        return 0;
    }
    path = doc->path ? doc->path : "";
    path_len = strlen(path);
    text_len = doc->len;
    if (path_len > RECOVERY_MAX_PATH || text_len > RECOVERY_MAX_TEXT) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("document too large for a recovery snapshot"));
        return 0;
    }
    total = (size_t)RECOVERY_HEADER + path_len + text_len;
    buf = (unsigned char *)malloc(total ? total : 1);
    if (!buf) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("out of memory"));
        return 0;
    }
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
    memcpy(buf, header, sizeof header);
    if (path_len) memcpy(buf + RECOVERY_HEADER, path, path_len);
    if (text_len) memcpy(buf + RECOVERY_HEADER + path_len, text, text_len);
    if (out) *out = buf;
    if (len) *len = total;
    return 1;
}

/* Same-directory temp file, flush + sync, then replace: an interrupted write
 * leaves the previous snapshot intact and no half file under the final name. */
static int write_atomic_file(const char *file, const unsigned char *data, size_t len,
                             char *err, size_t err_cap) {
    char temp[1400];
    FILE *f;
    int ok;
    snprintf(temp, sizeof temp, "%s.tmp", file);
    f = yamd_path_fopen(temp, "wb");
    if (!f) {
        if (err) snprintf(err, err_cap, YAMD_T("cannot write %s: %s"), temp, strerror(errno));
        return 0;
    }
#if !defined(_WIN32)
    (void)chmod(temp, 0600);
#endif
    ok = len == 0 || fwrite(data, 1, len, f) == len;
    if (ok) ok = sync_file(f);
    if (fclose(f) != 0) ok = 0;
    /* Snapshots hold document text: user-only on every platform, also when the
     * recovery directory itself sits under a shared parent (NFR-SEC-006). */
    if (ok) ok = yamd_path_restrict_user_only(temp);
    if (!ok) {
        yamd_path_remove(temp);
        if (err) snprintf(err, err_cap, YAMD_T("cannot write %s"), temp);
        return 0;
    }
    if (yamd_path_replace(temp, file) != 0) {
        yamd_path_remove(temp);
        if (err) snprintf(err, err_cap, YAMD_T("cannot replace %s"), file);
        return 0;
    }
    return 1;
}

int yamd_recovery_write(const char *dir, const yamd_doc *doc, double now, char *err,
                        size_t err_cap) {
    unsigned char *data = NULL;
    size_t len = 0;
    char file[1200];
    int ok;

    if (!dir || !dir[0] || !doc) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("no recovery directory"));
        return 0;
    }
    if (!yamd_recovery_serialize(doc, now, &data, &len, err, err_cap)) return 0;
    if (!mkdir_p(dir)) {
        free(data);
        if (err) snprintf(err, err_cap, YAMD_T("cannot create recovery directory %s"), dir);
        return 0;
    }
    snapshot_path_for(dir, doc->path ? doc->path : "", file, sizeof file);
    ok = write_atomic_file(file, data, len, err, err_cap);
    free(data);
    return ok;
}

int yamd_recovery_remove(const char *dir, const char *original_path) {
    char file[1200];
    if (!dir || !dir[0]) return 1;
    snapshot_path_for(dir, original_path, file, sizeof file);
    yamd_path_remove(file);
    return 1;
}

static int read_snapshot_file(const char *file, yamd_recovery_snapshot *out) {
    unsigned char header[RECOVERY_HEADER];
    FILE *f;
    uint32_t version;
    uint64_t path_len, text_len;
    char *path = NULL, *text = NULL;

    memset(out, 0, sizeof *out);
    f = yamd_path_fopen(file, "rb");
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
static int scan_latest(const char *dir, int untitled_only, yamd_recovery_snapshot *out) {
    char pattern[1200], name[1024];
    void *h;
    int is_dir = 0, found = 0;
    yamd_recovery_snapshot best;
    memset(&best, 0, sizeof best);
    snprintf(pattern, sizeof pattern, "%s/*.snap", dir);
    h = yamd_path_find_first(pattern, name, sizeof name, &is_dir);
    if (!h) return 0;
    do {
        char file[1400];
        size_t n;
        yamd_recovery_snapshot one;
        if (is_dir) continue;
        n = strlen(name);
        if (n < 5 || strcmp(name + n - 5, ".snap") != 0) continue;
        snprintf(file, sizeof file, "%s/%s", dir, name);
        if (!read_snapshot_file(file, &one)) continue;
        if (untitled_only && one.path && one.path[0]) {
            yamd_recovery_snapshot_free(&one);
            continue;
        }
        if (!found || one.saved_at > best.saved_at) {
            if (found) yamd_recovery_snapshot_free(&best);
            best = one;
            found = 1;
        } else {
            yamd_recovery_snapshot_free(&one);
        }
    } while (yamd_path_find_next(h, name, sizeof name, &is_dir));
    yamd_path_find_close(h);
    if (!found) return 0;
    *out = best;
    return 1;
}
#else
static int scan_latest(const char *dir, int untitled_only, yamd_recovery_snapshot *out) {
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
        if (untitled_only && one.path && one.path[0]) {
            yamd_recovery_snapshot_free(&one);
            continue;
        }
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
    return scan_latest(dir, 0, out);
}

int yamd_recovery_find_untitled(const char *dir, yamd_recovery_snapshot *out) {
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!dir || !dir[0]) return 0;
    return scan_latest(dir, 1, out);
}

/* ---- background writer (NFR-PERF-034) ------------------------------------ */

typedef struct recovery_job {
    char *file;
    unsigned char *data;
    size_t len;
    int remove_it;
    struct recovery_job *next;
} recovery_job;

struct yamd_recovery_writer {
#if defined(_WIN32)
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE cv;
    HANDLE thread;
#else
    pthread_mutex_t lock;
    pthread_cond_t cv;
    pthread_t thread;
#endif
    recovery_job *head;
    recovery_job *tail;
    int stop;
    int busy;
    int last_ok;
    int error_pending;
    char last_err[256];
};

static void rw_lock(yamd_recovery_writer *w) {
#if defined(_WIN32)
    EnterCriticalSection(&w->lock);
#else
    pthread_mutex_lock(&w->lock);
#endif
}

static void rw_unlock(yamd_recovery_writer *w) {
#if defined(_WIN32)
    LeaveCriticalSection(&w->lock);
#else
    pthread_mutex_unlock(&w->lock);
#endif
}

static void rw_wait(yamd_recovery_writer *w) {
#if defined(_WIN32)
    (void)SleepConditionVariableCS(&w->cv, &w->lock, INFINITE);
#else
    (void)pthread_cond_wait(&w->cv, &w->lock);
#endif
}

static void rw_wake_all(yamd_recovery_writer *w) {
#if defined(_WIN32)
    WakeAllConditionVariable(&w->cv);
#else
    pthread_cond_broadcast(&w->cv);
#endif
}

static void rw_job_free(recovery_job *j) {
    if (!j) return;
    free(j->file);
    free(j->data);
    free(j);
}

#if defined(_WIN32)
static DWORD WINAPI recovery_writer_thread(void *user)
#else
static void *recovery_writer_thread(void *user)
#endif
{
    yamd_recovery_writer *w = (yamd_recovery_writer *)user;
    for (;;) {
        recovery_job *j;
        int ok;
        char err[256];

        rw_lock(w);
        while (!w->head && !w->stop) rw_wait(w);
        if (!w->head && w->stop) {
            rw_unlock(w);
            break;
        }
        j = w->head;
        w->head = j->next;
        if (!w->head) w->tail = NULL;
        w->busy = 1;
        rw_unlock(w);

        err[0] = '\0';
        if (j->remove_it) {
            ok = yamd_path_remove(j->file) == 0;
            if (!ok && errno == ENOENT) ok = 1;
            if (!ok) snprintf(err, sizeof err, YAMD_T("cannot remove %.200s"), j->file);
        } else {
            char dir[1200];
            const char *slash = NULL, *q;
            size_t n;
            for (q = j->file; *q; q++)
                if (*q == '/' || *q == '\\') slash = q;
            if (slash) {
                n = slash == j->file ? 1 : (size_t)(slash - j->file);
                if (n >= sizeof dir) n = sizeof dir - 1;
                memcpy(dir, j->file, n);
                dir[n] = '\0';
            } else {
                snprintf(dir, sizeof dir, ".");
            }
            if (!mkdir_p(dir)) {
                ok = 0;
                snprintf(err, sizeof err, YAMD_T("cannot create recovery directory %.200s"), dir);
            } else {
                ok = write_atomic_file(j->file, j->data, j->len, err, sizeof err);
            }
        }
        rw_job_free(j);

        rw_lock(w);
        w->busy = 0;
        w->last_ok = ok;
        if (!ok) {
            w->error_pending = 1;
            snprintf(w->last_err, sizeof w->last_err, "%s", err);
        }
        rw_wake_all(w);
        rw_unlock(w);
    }
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

yamd_recovery_writer *yamd_recovery_writer_new(void) {
    yamd_recovery_writer *w = (yamd_recovery_writer *)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->last_ok = 1;
#if defined(_WIN32)
    InitializeCriticalSection(&w->lock);
    InitializeConditionVariable(&w->cv);
    w->thread = CreateThread(NULL, 0, recovery_writer_thread, w, 0, NULL);
    if (!w->thread) {
        DeleteCriticalSection(&w->lock);
        free(w);
        return NULL;
    }
#else
    if (pthread_mutex_init(&w->lock, NULL) != 0) {
        free(w);
        return NULL;
    }
    if (pthread_cond_init(&w->cv, NULL) != 0) {
        pthread_mutex_destroy(&w->lock);
        free(w);
        return NULL;
    }
    if (pthread_create(&w->thread, NULL, recovery_writer_thread, w) != 0) {
        pthread_cond_destroy(&w->cv);
        pthread_mutex_destroy(&w->lock);
        free(w);
        return NULL;
    }
#endif
    return w;
}

void yamd_recovery_writer_free(yamd_recovery_writer *w) {
    recovery_job *j;
    if (!w) return;
    rw_lock(w);
    j = w->head;
    while (j) {
        recovery_job *next = j->next;
        rw_job_free(j);
        j = next;
    }
    w->head = w->tail = NULL;
    w->stop = 1;
    rw_wake_all(w);
    rw_unlock(w);
#if defined(_WIN32)
    WaitForSingleObject(w->thread, INFINITE);
    CloseHandle(w->thread);
    DeleteCriticalSection(&w->lock);
#else
    (void)pthread_join(w->thread, NULL);
    pthread_cond_destroy(&w->cv);
    pthread_mutex_destroy(&w->lock);
#endif
    free(w);
}

int yamd_recovery_writer_submit(yamd_recovery_writer *w, const char *file_path,
                                unsigned char *data, size_t len, char *err, size_t err_cap) {
    recovery_job *j;
    char *copy;
    if (!w || !file_path || !file_path[0]) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid recovery writer arguments"));
        return 0;
    }
    j = (recovery_job *)calloc(1, sizeof *j);
    copy = (char *)malloc(strlen(file_path) + 1);
    if (!j || !copy) {
        free(j);
        free(copy);
        if (err) snprintf(err, err_cap, "%s", YAMD_T("out of memory"));
        return 0;
    }
    memcpy(copy, file_path, strlen(file_path) + 1);
    j->file = copy;
    j->data = data;
    j->len = len;
    rw_lock(w);
    if (w->tail) w->tail->next = j;
    else w->head = j;
    w->tail = j;
    rw_wake_all(w);
    rw_unlock(w);
    return 1;
}

int yamd_recovery_writer_flush(yamd_recovery_writer *w) {
    int ok;
    if (!w) return 0;
    rw_lock(w);
    while (w->head || w->busy) rw_wait(w);
    ok = w->last_ok;
    rw_unlock(w);
    return ok;
}

/* Waits for queued writes, then removes the snapshot (save, reload, close). */
int yamd_recovery_writer_remove(yamd_recovery_writer *w, const char *file_path, char *err,
                                size_t err_cap) {
    if (!file_path || !file_path[0]) return 1;
    if (w) (void)yamd_recovery_writer_flush(w);
    if (yamd_path_remove(file_path) == 0 || errno == ENOENT) return 1;
    if (err) snprintf(err, err_cap, YAMD_T("cannot remove %.200s"), file_path);
    return 0;
}

int yamd_recovery_writer_take_error(yamd_recovery_writer *w, char *out, size_t cap) {
    int had;
    if (!w) return 0;
    rw_lock(w);
    had = w->error_pending;
    if (had) {
        if (out && cap) snprintf(out, cap, "%s", w->last_err);
        w->error_pending = 0;
    }
    rw_unlock(w);
    return had;
}
