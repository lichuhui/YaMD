#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#  define _POSIX_C_SOURCE 200809L
#endif

#include "support/log.h"
#include "support/path.h"
#include "core/version.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#  include <unistd.h>
#endif

/* In-memory ring buffer of recent run log lines (FR-SYS-006). BSS only, so it
 * adds no bytes to the executable image and allocates nothing on the heap. */
#define LOG_RING_CAP 65536u
#define CRASH_NOTE_SLOTS 8u
#define CRASH_NOTE_CAP 256u

static char g_ring[LOG_RING_CAP];
static size_t g_ring_pos;  /* next write offset */
static size_t g_ring_used; /* valid byte count, <= LOG_RING_CAP */

static char g_crash_notes[CRASH_NOTE_SLOTS][CRASH_NOTE_CAP];
static size_t g_crash_head;          /* next slot to overwrite */
static unsigned long long g_crash_total; /* total notes recorded */

static FILE *g_out;
static int g_own_file;
static unsigned long long g_seq;

#if defined(_WIN32)
static CRITICAL_SECTION g_log_lock;
static INIT_ONCE g_log_lock_once = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK log_lock_init_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    InitializeCriticalSection(&g_log_lock);
    return TRUE;
}
static void log_lock(void) {
    InitOnceExecuteOnce(&g_log_lock_once, log_lock_init_once, NULL, NULL);
    EnterCriticalSection(&g_log_lock);
}
static void log_unlock(void) { LeaveCriticalSection(&g_log_lock); }
#else
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
static void log_lock(void) { pthread_mutex_lock(&g_log_lock); }
static void log_unlock(void) { pthread_mutex_unlock(&g_log_lock); }
#endif

/* ---------- text redaction (NFR-SEC-005 / FR-SYS-006) ---------- */

static int ascii_lower(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (int)(c + (unsigned char)('a' - 'A'));
    }
    return (int)c;
}

static int key_matches(const char *s, const char *key) {
    size_t i = 0;
    while (key[i] != '\0') {
        if (s[i] == '\0' ||
            ascii_lower((unsigned char)s[i]) != ascii_lower((unsigned char)key[i])) {
            return 0;
        }
        i++;
    }
    return 1;
}

static int ascii_eq_ci_n(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        if (a[i] == '\0' || ascii_lower((unsigned char)a[i]) != ascii_lower((unsigned char)b[i])) {
            return 0;
        }
    }
    return 1;
}

static int is_value_stop(char c) {
    return c == '\0' || c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
           c == '&' || c == '"' || c == '\'' || c == '#';
}

static void out_put_ch(char *dst, size_t cap, size_t *n, char c) {
    if (*n + 1 < cap) {
        dst[*n] = c;
        (*n)++;
    }
}

static void out_put_n(char *dst, size_t cap, size_t *n, const char *src, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) out_put_ch(dst, cap, n, src[i]);
}

static void redact_value_run(const char **pp, char *out, size_t cap, size_t *n) {
    const char *p = *pp;
    const char *start;
    if (*p == '"' || *p == '\'') {
        out_put_ch(out, cap, n, *p);
        p++;
    }
    start = p;
    while (!is_value_stop(*p)) p++;
    if (p > start) out_put_n(out, cap, n, "***", 3);
    *pp = p;
}

/* Replaces values following token=, password=, secret= and Authorization:
 * (ASCII case-insensitive) with ***. Keys are preserved verbatim. */
static void redact_text(const char *in, char *out, size_t cap) {
    const char *p = in ? in : "";
    size_t n = 0;
    if (cap == 0) return;
    while (*p != '\0') {
        if (key_matches(p, "password=")) {
            out_put_n(out, cap, &n, p, 9);
            p += 9;
            redact_value_run(&p, out, cap, &n);
        } else if (key_matches(p, "secret=")) {
            out_put_n(out, cap, &n, p, 7);
            p += 7;
            redact_value_run(&p, out, cap, &n);
        } else if (key_matches(p, "token=")) {
            out_put_n(out, cap, &n, p, 6);
            p += 6;
            redact_value_run(&p, out, cap, &n);
        } else if (key_matches(p, "Authorization:")) {
            const char *tok_start;
            int is_scheme = 0;
            out_put_n(out, cap, &n, p, 14);
            p += 14;
            while (*p == ' ' || *p == '\t') {
                out_put_ch(out, cap, &n, *p);
                p++;
            }
            tok_start = p;
            while (!is_value_stop(*p)) p++;
            if (p > tok_start) {
                size_t tok_len = (size_t)(p - tok_start);
                if ((tok_len == 6 && ascii_eq_ci_n(tok_start, "Bearer", 6)) ||
                    (tok_len == 5 && ascii_eq_ci_n(tok_start, "Basic", 5))) {
                    is_scheme = 1;
                }
                out_put_n(out, cap, &n, "***", 3);
            }
            if (is_scheme) {
                while (*p == ' ' || *p == '\t') {
                    out_put_ch(out, cap, &n, *p);
                    p++;
                }
                redact_value_run(&p, out, cap, &n);
            }
        } else {
            out_put_ch(out, cap, &n, *p);
            p++;
        }
    }
    out[n] = '\0';
}

/* ---------- ring buffer (caller holds g_log_lock) ---------- */

static void ring_append(const char *data, size_t len) {
    size_t first;
    if (!data || len == 0) return;
    if (len >= LOG_RING_CAP) {
        data += len - LOG_RING_CAP;
        len = LOG_RING_CAP;
    }
    first = LOG_RING_CAP - g_ring_pos;
    if (first > len) first = len;
    memcpy(g_ring + g_ring_pos, data, first);
    if (len > first) memcpy(g_ring, data + first, len - first);
    g_ring_pos = (g_ring_pos + len) % LOG_RING_CAP;
    if (g_ring_used + len < LOG_RING_CAP) g_ring_used += len;
    else g_ring_used = LOG_RING_CAP;
}

static void ring_append_line(const char *tag, const char *body) {
    char prefix[48];
    int k = snprintf(prefix, sizeof prefix, "#%llu ", (unsigned long long)(++g_seq));
    if (k > 0) {
        size_t plen = (size_t)k < sizeof prefix ? (size_t)k : sizeof prefix - 1;
        ring_append(prefix, plen);
    }
    if (tag) {
        ring_append(tag, strlen(tag));
        ring_append(": ", 2);
    }
    ring_append(body, strlen(body));
    ring_append("\n", 1);
}

static char ring_byte_at(size_t start, size_t offset) {
    return g_ring[(start + offset) % LOG_RING_CAP];
}

static int ring_contains_str(size_t start, size_t len, const char *needle) {
    size_t nlen = strlen(needle);
    size_t i, j;
    if (nlen == 0 || nlen > len) return 0;
    for (i = 0; i + nlen <= len; i++) {
        for (j = 0; j < nlen; j++) {
            if (ring_byte_at(start, i + j) != needle[j]) break;
        }
        if (j == nlen) return 1;
    }
    return 0;
}

static const char *level_name(yamd_log_level level) {
    switch (level) {
    case YAMD_LOG_DEBUG: return "debug";
    case YAMD_LOG_INFO: return "info";
    case YAMD_LOG_WARN: return "warn";
    default: return "error";
    }
}

int yamd_log_open(const char *path) {
    FILE *f;
    log_lock();
    if (g_out && g_own_file) fclose(g_out);
    g_out = NULL;
    g_own_file = 0;
    if (!path) {
        g_out = stderr;
        log_unlock();
        return 1;
    }
    f = yamd_path_fopen(path, "a");
    if (!f) {
        g_out = stderr;
        log_unlock();
        return 0;
    }
    g_out = f;
    g_own_file = 1;
    log_unlock();
    return 1;
}

void yamd_log_close(void) {
    log_lock();
    if (g_out && g_own_file) fclose(g_out);
    g_out = NULL;
    g_own_file = 0;
    log_unlock();
}

void yamd_log_write(yamd_log_level level, const char *fmt, ...) {
    char msg[2048];
    char clean[8192];
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(msg, sizeof msg, fmt ? fmt : "(null)", ap);
    va_end(ap);
    msg[sizeof msg - 1] = '\0';
    redact_text(msg, clean, sizeof clean);

    log_lock();
    if (!g_out) g_out = stderr;
    fprintf(g_out, "%s: %s\n", level_name(level), clean);
    fflush(g_out);
    ring_append_line(level_name(level), clean);
    log_unlock();
}

void yamd_log_crash_note(const char *command_name, const char *detail) {
    char raw[2048];
    char clean[8192];
    (void)snprintf(raw, sizeof raw, "crash: version=%s command=%s detail=%s",
                   yamd_version_line(), command_name ? command_name : "(none)",
                   detail ? detail : "(none)");
    raw[sizeof raw - 1] = '\0';
    redact_text(raw, clean, sizeof clean);

    log_lock();
    if (!g_out) g_out = stderr;
    fprintf(g_out, "%s\n", clean);
    fflush(g_out);
    ring_append_line(NULL, clean);
    {
        size_t clen = strlen(clean);
        if (clen >= CRASH_NOTE_CAP) clen = CRASH_NOTE_CAP - 1u;
        memcpy(g_crash_notes[g_crash_head], clean, clen);
        g_crash_notes[g_crash_head][clen] = '\0';
    }
    g_crash_head = (g_crash_head + 1u) % CRASH_NOTE_SLOTS;
    g_crash_total++;
    log_unlock();
}

/* ---------- export ---------- */

static void set_err(char *err, size_t err_cap, const char *msg) {
    if (err && err_cap > 0) (void)snprintf(err, err_cap, "%s", msg ? msg : "");
}

static const char *platform_name(void) {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#else
    return "POSIX";
#endif
}

static void format_timestamp(char *buf, size_t cap) {
    time_t now = time(NULL);
    struct tm tmv;
    int ok = 0;
#if defined(_WIN32)
    if (localtime_s(&tmv, &now) == 0) ok = 1;
#else
    if (localtime_r(&now, &tmv) != NULL) ok = 1;
#endif
    if (ok && strftime(buf, cap, "%Y-%m-%d %H:%M:%S", &tmv) > 0) return;
    (void)snprintf(buf, cap, "%s", "(unknown)");
}

/* Caller holds g_log_lock. Returns 1 on success, 0 on write failure to f. */
static int write_export_payload(FILE *f) {
    char ts[64];
    size_t start, out_len;
    int ok = 1;

    format_timestamp(ts, sizeof ts);
    fputs("--- YaMD debug log ---\n", f);
    fprintf(f, "version: %s\n", yamd_version_line());
    fprintf(f, "platform: %s (%d-bit)\n", platform_name(), (int)(sizeof(void *) * 8u));
    fprintf(f, "time: %s\n", ts);
    fputs("--- Run log ---\n", f);

    start = (g_ring_pos + LOG_RING_CAP - g_ring_used) % LOG_RING_CAP;
    out_len = g_ring_used;
    if (out_len == LOG_RING_CAP) {
        /* The oldest byte may sit mid-line after wrap: skip through the first
         * newline so every exported line is complete (and UTF-8 aligned). */
        size_t i;
        int found = 0;
        for (i = 0; i < out_len; i++) {
            if (ring_byte_at(start, i) == '\n') {
                size_t skip = i + 1;
                start = (start + skip) % LOG_RING_CAP;
                out_len -= skip;
                found = 1;
                break;
            }
        }
        if (!found) out_len = 0;
    }

    if (out_len > 0) {
        size_t first = LOG_RING_CAP - start;
        if (first > out_len) first = out_len;
        if (fwrite(g_ring + start, 1, first, f) != first) ok = 0;
        if (out_len > first && fwrite(g_ring, 1, out_len - first, f) != out_len - first) ok = 0;
    }

    if (g_crash_total > 0 || ring_contains_str(start, out_len, "crash:")) {
        fputs("--- Crash notes ---\n", f);
        if (g_crash_total > 0) {
            size_t valid = g_crash_total < (unsigned long long)CRASH_NOTE_SLOTS
                               ? (size_t)g_crash_total : (size_t)CRASH_NOTE_SLOTS;
            size_t first_idx = (g_crash_head + CRASH_NOTE_SLOTS - valid) % CRASH_NOTE_SLOTS;
            size_t i;
            for (i = 0; i < valid; i++) {
                const char *note = g_crash_notes[(first_idx + i) % CRASH_NOTE_SLOTS];
                fputs(note, f);
                fputc('\n', f);
            }
        } else {
            fputs("(crash lines are included in the run log section above)\n", f);
        }
    }

    if (ferror(f) || fflush(f) != 0) ok = 0;
    return ok;
}

int yamd_log_export(const char *out_path, char *err, size_t err_cap) {
    char tmp_path[1200];
    unsigned long pid;
    FILE *f;
    int write_ok;
    int n;

    set_err(err, err_cap, "");
    if (!out_path || out_path[0] == '\0') {
        set_err(err, err_cap, "log export: empty output path");
        return 0;
    }

#if defined(_WIN32)
    pid = (unsigned long)GetCurrentProcessId();
#else
    pid = (unsigned long)getpid();
#endif
    n = snprintf(tmp_path, sizeof tmp_path, "%s.tmp.%lu", out_path, pid);
    if (n < 0 || (size_t)n >= sizeof tmp_path) {
        set_err(err, err_cap, "log export: output path too long");
        return 0;
    }

    f = yamd_path_fopen(tmp_path, "wb");
    if (!f) {
        set_err(err, err_cap, "log export: cannot open temp file");
        return 0;
    }

    log_lock();
    write_ok = write_export_payload(f);
    log_unlock();

    if (fclose(f) != 0) write_ok = 0;
    if (!write_ok) {
        (void)yamd_path_remove(tmp_path);
        set_err(err, err_cap, "log export: write failed");
        return 0;
    }

    if (yamd_path_replace(tmp_path, out_path) != 0) {
        (void)yamd_path_remove(tmp_path);
        set_err(err, err_cap, "log export: atomic replace failed");
        return 0;
    }

    set_err(err, err_cap, "");
    return 1;
}
