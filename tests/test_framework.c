/* The test framework's implementation: registration, isolated cases and
 * reporting that names the case and the first difference (docs/06 §6.2.5). */
#include "test.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <process.h>
#  include <windows.h>
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

/* ---- per-case state ---- */

static const yamd_test_case *g_case;
static int g_checks;
static int g_failures;
static int g_case_failures;
static const char *g_filter;

int yamd_test_check_count(void) { return g_checks; }
int yamd_test_failure_count(void) { return g_case_failures; }

void yamd_test_count_check(void) { g_checks++; }

void yamd_test_fail(const char *file, int line, const char *expr, const char *fmt, ...) {
    va_list ap;
    g_case_failures++;
    printf("    FAIL %s (%s:%d)\n      %s: ", g_case ? g_case->id : "?", file, line, expr);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

void yamd_test_note(const char *fmt, ...) {
    va_list ap;
    if (g_case_failures == 0) return;   /* notes are for diagnosing a failure */
    printf("      note: ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

const char *yamd_test_mem_diff(const void *a, const void *b, size_t n) {
    static char buf[128];
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    size_t i;
    for (i = 0; i < n; i++) {
        if (pa[i] != pb[i]) {
            snprintf(buf, sizeof buf, "offset %zu: 0x%02x != 0x%02x", i, pa[i], pb[i]);
            return buf;
        }
    }
    snprintf(buf, sizeof buf, "no difference in %zu bytes", n);
    return buf;
}

/* ---- running ---- */

static int case_selected(const char *id) {
    /* A case marked "-SELFTEST" is written to fail on purpose and is started
     * only by the case that checks the framework's reporting (TC-INFRA-001).
     * A normal run must leave it out, or every run would look red. */
    if (strstr(id, "-SELFTEST") != NULL) {
        return g_filter != NULL && strcmp(g_filter, id) == 0;
    }
    if (!g_filter) return 1;
    return strstr(id, g_filter) != NULL;
}

int yamd_test_run_all(const yamd_test_suite *const *suites, int suite_count, int argc, char **argv) {
    int i, j, failed_cases = 0, run_cases = 0, total_checks = 0;
    int list_only = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
            g_filter = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            list_only = 1;
        } else {
            printf("unknown argument: %s\n", argv[i]);
            return 2;
        }
    }

    if (list_only) {
        for (i = 0; i < suite_count; i++)
            for (j = 0; j < suites[i]->count; j++)
                printf("%s\tL%d\t%s\n", suites[i]->cases[j].id, suites[i]->cases[j].level,
                       suites[i]->cases[j].name);
        return 0;
    }

    for (i = 0; i < suite_count; i++) {
        int suite_run = 0;
        for (j = 0; j < suites[i]->count; j++) {
            const yamd_test_case *c = &suites[i]->cases[j];
            if (!case_selected(c->id)) continue;
            if (!suite_run) {
                printf("[%s]\n", suites[i]->name);
                suite_run = 1;
            }
            g_case = c;
            g_case_failures = 0;
            g_checks = 0;
            printf("  %s L%d %s\n", c->id, c->level, c->name);
            fflush(stdout);
            c->fn();
            run_cases++;
            total_checks += g_checks;
            if (g_case_failures) {
                failed_cases++;
                printf("    -> FAILED (%d of %d checks)\n", g_case_failures, g_checks ? g_checks : 1);
            }
        }
        g_case = NULL;
    }

    if (run_cases == 0) {
        printf("no test case matched\n");
        return 2;
    }

    g_failures = failed_cases;
    printf("\n%d cases, %d checks, %d failed\n", run_cases, total_checks, g_failures);
    fflush(stdout);
    return g_failures;
}

/* ---- child processes ---- */

int yamd_test_self_path(char *out, size_t cap) {
    size_t got;
#if defined(_WIN32)
    got = (size_t)GetModuleFileNameA(NULL, out, (DWORD)cap);
#else
    got = (size_t)readlink("/proc/self/exe", out, cap - 1);
    if (got > 0 && got < cap) out[got] = '\0';
#endif
    if (got == 0 || got >= cap) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

int yamd_test_run_process(const char *const *argv, char *out, size_t out_cap) {
    char cmd[2048];
    size_t used = 0;
    FILE *pipe;
    size_t got = 0;
    int i;

    if (out && out_cap) out[0] = '\0';
    for (i = 0; argv[i]; i++) {
        const char *a = argv[i];
        int quote = strchr(a, ' ') != NULL;
        if (used + strlen(a) + 8 >= sizeof cmd) return -1;
        if (used) cmd[used++] = ' ';
        if (quote) cmd[used++] = '"';
        while (*a) cmd[used++] = *a++;
        if (quote) cmd[used++] = '"';
    }
    cmd[used] = '\0';

#if defined(_WIN32)
    pipe = _popen(cmd, "rb");
#else
    pipe = popen(cmd, "r");
#endif
    if (!pipe) return -1;
    while (out && got + 1 < out_cap) {
        size_t n = fread(out + got, 1, out_cap - 1 - got, pipe);
        if (n == 0) break;
        got += n;
    }
    if (out) out[got] = '\0';
#if defined(_WIN32)
    return _pclose(pipe);
#else
    {
        int status = pclose(pipe);
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }
#endif
}

/* ---- temporary directories ---- */

static unsigned g_temp_seq;

int yamd_test_temp_dir(char *out, size_t cap) {
    const char *base;
#if defined(_WIN32)
    base = getenv("TEMP");
    if (!base) base = ".";
    for (;;) {
        snprintf(out, cap, "%s\\yamd-test-%u-%u", base, (unsigned)_getpid(), g_temp_seq++);
        if (_mkdir(out) == 0) return 0;
        if (g_temp_seq > 100) break;
    }
#else
    base = getenv("TMPDIR");
    if (!base) base = "/tmp";
    for (;;) {
        snprintf(out, cap, "%s/yamd-test-%u-%u", base, (unsigned)getpid(), g_temp_seq++);
        if (mkdir(out, 0700) == 0) return 0;
        if (g_temp_seq > 100) break;
    }
#endif
    return -1;
}

void yamd_test_temp_cleanup(const char *dir) {
#if defined(_WIN32)
    char cmd[1024];
    snprintf(cmd, sizeof cmd, "rmdir /s /q \"%s\"", dir);
    (void)system(cmd);
#else
    char cmd[1024];
    snprintf(cmd, sizeof cmd, "rm -rf \"%s\"", dir);
    (void)system(cmd);
#endif
}
