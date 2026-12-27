/* The test framework's implementation: registration, isolated cases and
 * reporting that names the case and the first difference (docs/06 §6.2.5). */
#include "test.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/clock.h"

#if defined(_WIN32)
#  include <direct.h>
#  include <io.h>
#  include <process.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif
#if defined(__APPLE__)
#  include <mach-o/dyld.h>
#endif

/* ---- per-case state ---- */

static const yamd_test_case *g_case;
static int g_checks;
static int g_failures;
static int g_case_failures;
static const char *g_filter;
static int g_timings;
static int g_max_level;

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

/* Each case runs with its own YAMD_CONFIG pointing into a fresh temporary
 * directory. Code that derives the recovery directory or reads user settings
 * from the default config path therefore stays inside this case's sandbox: an
 * unsaved draft left by one case can never reappear in the next, and no test
 * touches the real user configuration directory. Cases that set their own
 * settings_path (or clear it) still override this. */
static int test_setenv(const char *name, const char *value) {
#if defined(_WIN32)
    return _putenv_s(name, value ? value : "") == 0;
#else
    if (!value) return unsetenv(name) == 0;
    return setenv(name, value, 1) == 0;
#endif
}

static void run_case_sandboxed(const yamd_test_case *c) {
    char dir[512], cfg[600], old[1024], old_lang[128];
    const char *old_p = getenv("YAMD_CONFIG");
    const char *old_lang_p = getenv("YAMD_LANG");
    int have_dir;

    if (old_p) do { char *dst_p = old; size_t mn = strlen(old_p); if (mn >= sizeof old) mn = sizeof old - 1; memcpy(dst_p, old_p, mn); dst_p[mn] = '\0'; } while (0);
    if (old_lang_p) do { char *dst_p = old_lang; size_t mn = strlen(old_lang_p); if (mn >= sizeof old_lang) mn = sizeof old_lang - 1; memcpy(dst_p, old_lang_p, mn); dst_p[mn] = '\0'; } while (0);
    have_dir = yamd_test_temp_dir(dir, sizeof dir) == 0;
    if (have_dir) {
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
        (void)test_setenv("YAMD_CONFIG", cfg);
    }
    /* Cases run in English by default so assertions do not depend on the
     * machine's UI language; a case that tests system-language defaults sets
     * YAMD_LANG itself and restores it. */
    (void)test_setenv("YAMD_LANG", "en");
    c->fn();
    (void)test_setenv("YAMD_LANG", old_lang_p ? old_lang : NULL);
    if (have_dir) {
        (void)test_setenv("YAMD_CONFIG", old_p ? old : NULL);
        yamd_test_temp_cleanup(dir);
    }
}

static int case_selected(const char *id, int level) {
    /* A case marked "-SELFTEST" is written to fail on purpose and is started
     * only by the case that checks the framework's reporting (TC-INFRA-001).
     * A normal run must leave it out, or every run would look red. */
    if (g_max_level > 0 && level > g_max_level) return 0;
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
        } else if (strcmp(argv[i], "--timings") == 0) {
            g_timings = 1;
        } else if (strcmp(argv[i], "--max-level") == 0 && i + 1 < argc) {
            g_max_level = atoi(argv[++i]);
            if (g_max_level < 0) {
                printf("unknown argument: %s\n", argv[i - 1]);
                return 2;
            }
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
            if (!case_selected(c->id, c->level)) continue;
            if (!suite_run) {
                printf("[%s]\n", suites[i]->name);
                suite_run = 1;
            }
            double t0 = yamd_clock_system();
            g_case = c;
            g_case_failures = 0;
            g_checks = 0;
            printf("  %s L%d %s\n", c->id, c->level, c->name);
            fflush(stdout);
            run_case_sandboxed(c);
            if (g_timings)
                printf("TIMING\t%.3f\t%s\n", (yamd_clock_system() - t0) * 1000.0, c->id);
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
    size_t got = 0;
    if (!out || cap == 0) return 0;
#if defined(_WIN32)
    got = (size_t)GetModuleFileNameA(NULL, out, (DWORD)cap);
#elif defined(__APPLE__)
    /* macOS has no /proc/self/exe; the dyld API is the documented way to ask
     * a process for its own executable. */
    {
        uint32_t size = (uint32_t)cap;
        if (_NSGetExecutablePath(out, &size) != 0) {
            out[0] = '\0';
            return 0;
        }
        got = strlen(out);
    }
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

#if defined(_WIN32)
/* Recursive removal through Win32 directly. Spawning `cmd /c rmdir` per case
 * started hundreds of shells per full run and dominated wall-clock time. */
static int remove_tree_win(const char *path) {
    char pattern[1024];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int failed = 0;
    if (!path) return 1;
    if (snprintf(pattern, sizeof pattern, "%s\\*", path) >= (int)sizeof pattern) return 1;
    h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char child[1024];
            DWORD attr;
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
            if (snprintf(child, sizeof child, "%s\\%s", path, fd.cFileName) >= (int)sizeof child) {
                failed++;
                continue;
            }
            attr = GetFileAttributesA(child);
            if (attr == INVALID_FILE_ATTRIBUTES) {
                failed++;
                continue;
            }
            if (attr & FILE_ATTRIBUTE_READONLY)
                (void)SetFileAttributesA(child, attr & ~(DWORD)FILE_ATTRIBUTE_READONLY);
            if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                failed += remove_tree_win(child);
            } else if (!DeleteFileA(child)) {
                failed++;
            }
        } while (FindNextFileA(h, &fd));
        (void)FindClose(h);
    }
    if (!RemoveDirectoryA(path)) failed++;
    return failed;
}
#else
/* Removes a directory and everything below it. Returns the number of entries
 * that could not be removed.
 *
 * This used to be `system("rm -rf ...")`, which had three problems: glibc marks
 * `system` warn_unused_result, so casting the result to void did not silence
 * -Werror=unused-result on GCC; the path went through a shell, so a directory
 * name with a quote in it would have run something else; and the call needed a
 * shell to exist at all. Every result below is checked, which is both what the
 * attribute asks for and what the return value is for. */
static int remove_tree(const char *path) {
    DIR *d = opendir(path);
    struct dirent *entry;
    int failed = 0;
    if (d) {
        while ((entry = readdir(d)) != NULL) {
            char child[1024];
            struct stat st;
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            if (snprintf(child, sizeof child, "%s/%s", path, entry->d_name) >= (int)sizeof child) {
                failed++;
                continue;
            }
            if (lstat(child, &st) != 0) {
                failed++;
                continue;
            }
            if (S_ISDIR(st.st_mode)) failed += remove_tree(child);
            else if (unlink(child) != 0) failed++;
        }
        if (closedir(d) != 0) failed++;
    }
    if (rmdir(path) != 0) failed++;
    return failed;
}
#endif

void yamd_test_temp_cleanup(const char *dir) {
#if defined(_WIN32)
    int failed = remove_tree_win(dir);
    if (failed != 0) fprintf(stderr, "note: %d entries of %s could not be removed\n", failed, dir ? dir : "(null)");
#else
    int failed = remove_tree(dir);
    if (failed != 0) fprintf(stderr, "note: %d entries of %s could not be removed\n", failed, dir);
#endif
}
