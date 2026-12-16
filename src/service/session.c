#include "service/session.h"
#include "service/settings.h"

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <windows.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#endif

#define SESSION_HEADER 24u
#define SESSION_TAB_HEADER 32u
#define SESSION_MAX_PATH (1024u * 1024u)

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
    int r = _mkdir(path);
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

int yamd_session_write(const char *path, const yamd_session *session, char *err,
                       size_t err_cap) {
    unsigned char *buf = NULL;
    size_t size = SESSION_HEADER, at = 0;
    char temp[1300];
    FILE *f;
    int i, ok = 1;

    if (!path || !path[0] || !session || session->tab_count < 0 ||
        session->tab_count > YAMD_SESSION_MAX_TABS) {
        if (err) snprintf(err, err_cap, "invalid session arguments");
        return 0;
    }
    for (i = 0; i < session->tab_count; i++) {
        const char *p = session->tabs[i].path;
        size_t len = p ? strlen(p) : 0;
        if (!p || len == 0 || len > SESSION_MAX_PATH) {
            if (err) snprintf(err, err_cap, "invalid session tab path");
            return 0;
        }
        if (len + SESSION_TAB_HEADER > (size_t)-1 - size) {
            if (err) snprintf(err, err_cap, "session too large");
            return 0;
        }
        size += SESSION_TAB_HEADER + len;
    }
    buf = (unsigned char *)calloc(1, size);
    if (!buf) {
        if (err) snprintf(err, err_cap, "out of memory");
        return 0;
    }
    memcpy(buf, "YAMDSES1", 8);
    put_u32(buf + 8, 1u);
    put_u32(buf + 12, (uint32_t)session->tab_count);
    put_u32(buf + 16, (uint32_t)(session->tab_count > 0
                                     ? (session->active >= 0 && session->active < session->tab_count
                                            ? session->active
                                            : 0)
                                     : 0));
    at = SESSION_HEADER;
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
    if (!mkdir_parent(path)) {
        free(buf);
        if (err) snprintf(err, err_cap, "cannot create the session directory");
        return 0;
    }
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) {
        free(buf);
        if (err) snprintf(err, err_cap, "session path too long");
        return 0;
    }
    f = fopen(temp, "wb");
    if (!f) {
        free(buf);
        if (err) snprintf(err, err_cap, "cannot write %s", temp);
        return 0;
    }
#if !defined(_WIN32)
    (void)chmod(temp, 0600);
#endif
    ok = fwrite(buf, 1, size, f) == size && sync_file(f);
    if (fclose(f) != 0) ok = 0;
    free(buf);
    if (!ok) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot write %s", temp);
        return 0;
    }
#if defined(_WIN32)
    if (!MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot replace %s", path);
        return 0;
    }
#else
    if (rename(temp, path) != 0) {
        remove(temp);
        if (err) snprintf(err, err_cap, "cannot replace %s", path);
        return 0;
    }
#endif
    return 1;
}

int yamd_session_read(const char *path, yamd_session *session) {
    unsigned char header[SESSION_HEADER];
    unsigned char tabh[SESSION_TAB_HEADER];
    FILE *f;
    uint32_t version, count, active, i;
    yamd_session out;

    if (!session) return 0;
    memset(session, 0, sizeof *session);
    if (!path || !path[0]) return 0;
    memset(&out, 0, sizeof out);
    f = fopen(path, "rb");
    if (!f) return 0;
    if (fread(header, 1, sizeof header, f) != sizeof header) {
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
    if (version != 1u || count > YAMD_SESSION_MAX_TABS) {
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
