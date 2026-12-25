#include "service/session.h"
#include "service/i18n.h"
#include "support/path.h"
#include "service/settings.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#else
#  include <pthread.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#define SESSION_V1_HEADER 24u
#define SESSION_V2_HEADER 64u
#define SESSION_TAB_HEADER 32u
#define SESSION_MAX_PATH (1024u * 1024u)
#define SESSION_MAX_DIM 100000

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

static int mkdir_one(const char *path) {
#if defined(_WIN32)
    int r = yamd_path_mkdir(path);
#else
    int r = mkdir(path, 0700);
#endif
    return r == 0 || errno == EEXIST;
}

/* Creates every missing component of a directory path. */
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

/* Creates the directory that holds `file`. A path with no separator lives in
 * the current directory, which already exists. */
static int mkdir_parent(const char *file) {
    char dir[1024];
    size_t len;
    const char *slash = NULL, *p;
    if (!file) return 0;
    for (p = file; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) return 1;
    len = (size_t)(slash - file);
    if (len == 0) return 1;
    if (len >= sizeof dir) return 0;
    memcpy(dir, file, len);
    dir[len] = '\0';
    return mkdir_p(dir);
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

int yamd_session_path_from_config(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        if (cap < 10) return 0;
        snprintf(out, cap, "./session");
        return 1;
    }
    n = (size_t)(slash - config_path);
    if (n + 9 >= cap) return 0;
    if (n == 0) {
        if (cap < 9) return 0;
        snprintf(out, cap, "/session");
        return 1;
    }
    memcpy(out, config_path, n);
    memcpy(out + n, "/session", 9);
    return 1;
}

int yamd_session_path_default(char *out, size_t cap) {
    char config[1024];
    if (!yamd_settings_default_path(config, sizeof config)) return 0;
    return yamd_session_path_from_config(config, out, cap);
}

void yamd_session_free(yamd_session *session) {
    int i;
    if (!session) return;
    if (session->tabs) {
        for (i = 0; i < session->tab_count; i++) free(session->tabs[i].path);
        free(session->tabs);
    }
    memset(session, 0, sizeof *session);
}

/* Encodes the version-2 container into a malloc'd buffer. Zeroed window
 * fields are written as "no saved window"; out-of-range sidebar values fall
 * back to defaults so a caller that filled only tabs still writes a valid
 * file. */
static int session_encode(const yamd_session *session, unsigned char **out_buf,
                          size_t *out_len, char *err, size_t err_cap) {
    unsigned char *buf;
    size_t size = SESSION_V2_HEADER, at = 0;
    yamd_session_window win;
    yamd_session_sidebar side;
    int i;

    if (!session || session->tab_count < 0 || session->tab_count > YAMD_SESSION_MAX_TABS) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid session arguments"));
        return 0;
    }
    memset(&win, 0, sizeof win);
    if (session->window.valid) {
        if (session->window.width <= 0 || session->window.height <= 0 ||
            session->window.width > SESSION_MAX_DIM || session->window.height > SESSION_MAX_DIM) {
            if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid session window size"));
            return 0;
        }
        win = session->window;
        win.valid = 1;
        win.maximized = win.maximized ? 1 : 0;
        win.has_position = win.has_position ? 1 : 0;
    }
    side.visible = session->sidebar.visible ? 1 : 0;
    side.panel = session->sidebar.panel >= 0 && session->sidebar.panel <= 3
                     ? session->sidebar.panel
                     : 0;
    side.ratio = session->sidebar.ratio;
    if (!isfinite(side.ratio) || !(side.ratio > 0.0f) || !(side.ratio < 1.0f))
        side.ratio = 0.25f;
    side.outline_flat = session->sidebar.outline_flat ? 1 : 0;
    for (i = 0; i < session->tab_count; i++) {
        const char *p = session->tabs[i].path;
        size_t len = p ? strlen(p) : 0;
        if (!p || len == 0 || len > SESSION_MAX_PATH) {
            if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid session tab path"));
            return 0;
        }
        if (len + SESSION_TAB_HEADER > (size_t)-1 - size) {
            if (err) snprintf(err, err_cap, "%s", YAMD_T("session too large"));
            return 0;
        }
        size += SESSION_TAB_HEADER + len;
    }
    buf = (unsigned char *)calloc(1, size);
    if (!buf) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("out of memory"));
        return 0;
    }
    memcpy(buf, "YAMDSES1", 8);
    put_u32(buf + 8, 2u);
    put_u32(buf + 12, (uint32_t)session->tab_count);
    put_u32(buf + 16, (uint32_t)(session->tab_count > 0
                                     ? (session->active >= 0 && session->active < session->tab_count
                                            ? session->active
                                            : 0)
                                     : 0));
    put_u32(buf + 20, (uint32_t)(win.valid ? 1 : 0));
    put_u32(buf + 24, (uint32_t)win.x);
    put_u32(buf + 28, (uint32_t)win.y);
    put_u32(buf + 32, (uint32_t)win.width);
    put_u32(buf + 36, (uint32_t)win.height);
    put_u32(buf + 40, (uint32_t)(win.maximized ? 1 : 0));
    put_u32(buf + 44, (uint32_t)(win.has_position ? 1 : 0));
    put_u32(buf + 48, (uint32_t)side.visible);
    put_u32(buf + 52, (uint32_t)side.panel);
    {
        uint32_t bits = 0;
        memcpy(&bits, &side.ratio, sizeof bits);
        put_u32(buf + 56, bits);
    }
    put_u32(buf + 60, (uint32_t)side.outline_flat);
    at = SESSION_V2_HEADER;
    for (i = 0; i < session->tab_count; i++) {
        const char *p = session->tabs[i].path;
        size_t len = strlen(p);
        uint64_t view_bits = 0;
        uint32_t editor_bits = 0;
        double view = session->tabs[i].view_scroll;
        float editor = session->tabs[i].editor_scroll;
        if (!isfinite(view)) view = 0.0;
        if (!isfinite(editor)) editor = 0.0f;
        memcpy(&view_bits, &view, sizeof view_bits);
        memcpy(&editor_bits, &editor, sizeof editor_bits);
        put_u32(buf + at, (uint32_t)len);
        put_u32(buf + at + 4, 0u);
        put_u64(buf + at + 8, view_bits);
        put_u32(buf + at + 16, editor_bits);
        put_u32(buf + at + 20, 0u);
        put_u64(buf + at + 24, 0u);
        memcpy(buf + at + SESSION_TAB_HEADER, p, len);
        at += SESSION_TAB_HEADER + len;
    }
    *out_buf = buf;
    *out_len = size;
    return 1;
}

static int session_write_bytes(const char *path, const unsigned char *buf, size_t size,
                               char *err, size_t err_cap) {
    char temp[1300];
    FILE *f;
    int ok;

    if (!mkdir_parent(path)) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("cannot create the session directory"));
        return 0;
    }
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("session path too long"));
        return 0;
    }
    f = yamd_path_fopen(temp, "wb");
    if (!f) {
        if (err) snprintf(err, err_cap, YAMD_T("cannot write %s"), temp);
        return 0;
    }
#if !defined(_WIN32)
    (void)chmod(temp, 0600);
#endif
    ok = (size == 0 || fwrite(buf, 1, size, f) == size) && sync_file(f);
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        yamd_path_remove(temp);
        if (err) snprintf(err, err_cap, YAMD_T("cannot write %s"), temp);
        return 0;
    }
    if (yamd_path_replace(temp, path) != 0) {
        yamd_path_remove(temp);
        if (err) snprintf(err, err_cap, YAMD_T("cannot replace %s"), path);
        return 0;
    }
    return 1;
}

int yamd_session_write(const char *path, const yamd_session *session, char *err,
                       size_t err_cap) {
    unsigned char *buf = NULL;
    size_t size = 0;
    int ok;

    if (!path || !path[0]) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid session arguments"));
        return 0;
    }
    if (!session_encode(session, &buf, &size, err, err_cap)) return 0;
    ok = session_write_bytes(path, buf, size, err, err_cap);
    free(buf);
    return ok;
}

int yamd_session_read(const char *path, yamd_session *session) {
    unsigned char header[SESSION_V2_HEADER];
    unsigned char tabh[SESSION_TAB_HEADER];
    FILE *f;
    uint32_t version, count, active, i;
    size_t header_size;
    yamd_session out;

    if (!session) return 0;
    memset(session, 0, sizeof *session);
    if (!path || !path[0]) return 0;
    memset(&out, 0, sizeof out);
    out.sidebar.visible = 1;
    out.sidebar.ratio = 0.25f;
    out.sidebar.panel = 0;
    out.sidebar.outline_flat = 0;
    memset(header, 0, sizeof header);
    f = yamd_path_fopen(path, "rb");
    if (!f) return 0;
    if (fread(header, 1, SESSION_V1_HEADER, f) != SESSION_V1_HEADER) {
        fclose(f);
        return 0;
    }
    if (memcmp(header, "YAMDSES1", 8) != 0) {
        fclose(f);
        return 0;
    }
    version = get_u32(header + 8);
    count = get_u32(header + 12);
    active = get_u32(header + 16);
    if (version == 1u) {
        header_size = SESSION_V1_HEADER;
    } else if (version == 2u) {
        uint32_t win_valid, has_pos, maxed, svis, spanel, ratio_bits, sflat;
        float ratio;
        if (fread(header + SESSION_V1_HEADER, 1, SESSION_V2_HEADER - SESSION_V1_HEADER, f) !=
            SESSION_V2_HEADER - SESSION_V1_HEADER) {
            fclose(f);
            return 0;
        }
        header_size = SESSION_V2_HEADER;
        win_valid = get_u32(header + 20);
        maxed = get_u32(header + 40);
        has_pos = get_u32(header + 44);
        svis = get_u32(header + 48);
        spanel = get_u32(header + 52);
        ratio_bits = get_u32(header + 56);
        sflat = get_u32(header + 60);
        memcpy(&ratio, &ratio_bits, sizeof ratio);
        if (win_valid > 1u || maxed > 1u || has_pos > 1u || svis > 1u || spanel > 3u ||
            sflat > 1u || !isfinite(ratio) || !(ratio > 0.0f) || !(ratio < 1.0f)) {
            fclose(f);
            return 0;
        }
        if (win_valid) {
            uint32_t w = get_u32(header + 32), h = get_u32(header + 36);
            if (w == 0u || h == 0u || w > SESSION_MAX_DIM || h > SESSION_MAX_DIM) {
                fclose(f);
                return 0;
            }
            out.window.valid = 1;
            out.window.x = (int32_t)get_u32(header + 24);
            out.window.y = (int32_t)get_u32(header + 28);
            out.window.width = (int)w;
            out.window.height = (int)h;
            out.window.maximized = (int)maxed;
            out.window.has_position = (int)has_pos;
        }
        out.sidebar.visible = (int)svis;
        out.sidebar.panel = (int)spanel;
        out.sidebar.ratio = ratio;
        out.sidebar.outline_flat = (int)sflat;
    } else {
        fclose(f);
        return 0;
    }
    (void)header_size;
    if (count > YAMD_SESSION_MAX_TABS) {
        fclose(f);
        return 0;
    }
    if (count > 0) {
        out.tabs = (yamd_session_tab *)calloc(count, sizeof *out.tabs);
        if (!out.tabs) {
            fclose(f);
            return 0;
        }
        out.tab_count = (int)count;
    }
    for (i = 0; i < count; i++) {
        uint32_t path_len;
        char *p;
        uint64_t view_bits;
        uint32_t editor_bits;
        double view;
        float editor;
        size_t j;

        if (fread(tabh, 1, sizeof tabh, f) != sizeof tabh) break;
        path_len = get_u32(tabh);
        if (path_len == 0 || path_len > SESSION_MAX_PATH) break;
        p = (char *)malloc((size_t)path_len + 1);
        if (!p) break;
        if (fread(p, 1, path_len, f) != path_len) {
            free(p);
            break;
        }
        for (j = 0; j < path_len; j++) {
            if (p[j] == '\0') break;
        }
        if (j != path_len) {
            free(p);
            break;
        }
        p[path_len] = '\0';
        out.tabs[i].path = p;
        view_bits = get_u64(tabh + 8);
        editor_bits = get_u32(tabh + 16);
        memcpy(&view, &view_bits, sizeof view);
        memcpy(&editor, &editor_bits, sizeof editor);
        out.tabs[i].view_scroll = isfinite(view) ? view : 0.0;
        out.tabs[i].editor_scroll = isfinite(editor) ? editor : 0.0f;
    }
    fclose(f);
    if (i != count) {
        yamd_session_free(&out);
        return 0;
    }
    out.active = count > 0 ? (int)(active < count ? active : 0) : 0;
    *session = out;
    return 1;
}

/* ---- background writer ---------------------------------------------------- */

struct yamd_session_writer {
#if defined(_WIN32)
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE cv;
    HANDLE thread;
#else
    pthread_mutex_t lock;
    pthread_cond_t cv;
    pthread_t thread;
#endif
    int stop;
    int writing;
    int pending;
    char *pending_path;
    unsigned char *pending_data;
    size_t pending_len;
    int pending_remove;
    int last_ok;
    int error_pending;
    char last_err[256];
};

static void writer_lock(yamd_session_writer *w) {
#if defined(_WIN32)
    EnterCriticalSection(&w->lock);
#else
    pthread_mutex_lock(&w->lock);
#endif
}

static void writer_unlock(yamd_session_writer *w) {
#if defined(_WIN32)
    LeaveCriticalSection(&w->lock);
#else
    pthread_mutex_unlock(&w->lock);
#endif
}

/* Called with the lock held. */
static void writer_wait(yamd_session_writer *w) {
#if defined(_WIN32)
    (void)SleepConditionVariableCS(&w->cv, &w->lock, INFINITE);
#else
    (void)pthread_cond_wait(&w->cv, &w->lock);
#endif
}

static void writer_wake(yamd_session_writer *w) {
#if defined(_WIN32)
    WakeConditionVariable(&w->cv);
#else
    pthread_cond_signal(&w->cv);
#endif
}

static void writer_wake_all(yamd_session_writer *w) {
#if defined(_WIN32)
    WakeAllConditionVariable(&w->cv);
#else
    pthread_cond_broadcast(&w->cv);
#endif
}

#if defined(_WIN32)
static DWORD WINAPI session_writer_thread(void *user)
#else
static void *session_writer_thread(void *user)
#endif
{
    yamd_session_writer *w = (yamd_session_writer *)user;

    writer_lock(w);
    for (;;) {
        char *path;
        unsigned char *data;
        size_t len;
        int remove_it;
        int ok;
        char err[256];

        while (!w->pending && !w->stop) writer_wait(w);
        if (!w->pending && w->stop) break;
        path = w->pending_path;
        data = w->pending_data;
        len = w->pending_len;
        remove_it = w->pending_remove;
        w->pending_path = NULL;
        w->pending_data = NULL;
        w->pending_len = 0;
        w->pending_remove = 0;
        w->pending = 0;
        w->writing = 1;
        writer_unlock(w);

        err[0] = '\0';
        if (remove_it) {
            ok = yamd_path_remove(path) == 0;
            if (!ok && errno == ENOENT) ok = 1;
            if (!ok) snprintf(err, sizeof err, YAMD_T("cannot remove %.200s"), path);
        } else {
            ok = session_write_bytes(path, data, len, err, sizeof err);
        }
        free(path);
        free(data);

        writer_lock(w);
        w->writing = 0;
        w->last_ok = ok;
        if (!ok) {
            w->error_pending = 1;
            snprintf(w->last_err, sizeof w->last_err, "%s", err);
        }
        writer_wake_all(w);
    }
    writer_unlock(w);
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

yamd_session_writer *yamd_session_writer_new(void) {
    yamd_session_writer *w = (yamd_session_writer *)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->last_ok = 1;
#if defined(_WIN32)
    InitializeCriticalSection(&w->lock);
    InitializeConditionVariable(&w->cv);
    w->thread = CreateThread(NULL, 0, session_writer_thread, w, 0, NULL);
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
    if (pthread_create(&w->thread, NULL, session_writer_thread, w) != 0) {
        pthread_cond_destroy(&w->cv);
        pthread_mutex_destroy(&w->lock);
        free(w);
        return NULL;
    }
#endif
    return w;
}

void yamd_session_writer_free(yamd_session_writer *w) {
    if (!w) return;
    writer_lock(w);
    if (w->pending) {
        free(w->pending_path);
        free(w->pending_data);
        w->pending_path = NULL;
        w->pending_data = NULL;
        w->pending_len = 0;
        w->pending = 0;
    }
    w->stop = 1;
    writer_wake_all(w);
    writer_unlock(w);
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

int yamd_session_writer_submit(yamd_session_writer *w, const char *path,
                               const yamd_session *session, char *err, size_t err_cap) {
    unsigned char *data = NULL;
    size_t len = 0;
    char *path_copy;
    size_t plen;

    if (!w || !path || !path[0]) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("invalid session writer arguments"));
        return 0;
    }
    plen = strlen(path);
    path_copy = (char *)malloc(plen + 1);
    if (!path_copy) {
        if (err) snprintf(err, err_cap, "%s", YAMD_T("out of memory"));
        return 0;
    }
    memcpy(path_copy, path, plen + 1);
    if (session && !session_encode(session, &data, &len, err, err_cap)) {
        free(path_copy);
        return 0;
    }
    writer_lock(w);
    if (w->pending) {
        free(w->pending_path);
        free(w->pending_data);
    }
    w->pending_path = path_copy;
    w->pending_data = data;
    w->pending_len = len;
    w->pending_remove = session ? 0 : 1;
    w->pending = 1;
    writer_wake(w);
    writer_unlock(w);
    return 1;
}

int yamd_session_writer_flush(yamd_session_writer *w) {
    int ok;
    if (!w) return 0;
    writer_lock(w);
    while (w->pending || w->writing) writer_wait(w);
    ok = w->last_ok;
    writer_unlock(w);
    return ok;
}

int yamd_session_writer_take_error(yamd_session_writer *w, char *out, size_t cap) {
    int had;
    if (!w) return 0;
    writer_lock(w);
    had = w->error_pending;
    if (had) {
        if (out && cap) snprintf(out, cap, "%s", w->last_err);
        w->error_pending = 0;
    }
    writer_unlock(w);
    return had;
}
