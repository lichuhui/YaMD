/* YaMD test framework: registration, assertions and reporting.
 *
 * Every case is registered by name and runs on its own; one failing case never
 * stops the others (docs/06 §6.2.5, §6.3.2). A failure message carries the
 * input, the expected result and the actual result, so a red run is
 * diagnosable without a debugger.
 */
#ifndef YAMD_TEST_H
#define YAMD_TEST_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* One registered case. */
typedef void (*yamd_test_fn)(void);

typedef struct yamd_test_case {
    const char *id;        /* the case id, e.g. "TC-INFRA-001" */
    const char *name;      /* one line in Chinese: object, scene, expected result */
    int level;             /* 1..6, docs/06 §6.3.1 */
    yamd_test_fn fn;
} yamd_test_case;

typedef struct yamd_test_suite {
    const char *name;
    const yamd_test_case *cases;
    int count;
} yamd_test_suite;

/* Records a failure against the current case; never aborts the case. */
void yamd_test_fail(const char *file, int line, const char *expr, const char *fmt, ...);
/* Records a note that is printed only when the case fails. */
void yamd_test_note(const char *fmt, ...);

/* Counts a check, so the summary says how many assertions ran. */
void yamd_test_count_check(void);

#define YAMD_CHECK(cond)                                                              \
    do {                                                                              \
        yamd_test_count_check();                                                      \
        if (!(cond)) yamd_test_fail(__FILE__, __LINE__, #cond, "expects true");        \
    } while (0)

#define YAMD_CHECK_FALSE(cond)                                                        \
    do {                                                                              \
        yamd_test_count_check();                                                      \
        if (cond) yamd_test_fail(__FILE__, __LINE__, #cond, "expects false");          \
    } while (0)

#define YAMD_CHECK_INT(expr, expected)                                                \
    do {                                                                              \
        long long a_ = (long long)(expr);                                             \
        long long e_ = (long long)(expected);                                         \
        yamd_test_count_check();                                                      \
        if (a_ != e_) yamd_test_fail(__FILE__, __LINE__, #expr, "expected %lld, got %lld", e_, a_); \
    } while (0)

#define YAMD_CHECK_STR(expr, expected)                                                \
    do {                                                                              \
        const char *a_ = (expr);                                                      \
        const char *e_ = (expected);                                                  \
        yamd_test_count_check();                                                      \
        if (a_ == NULL || e_ == NULL || strcmp(a_, e_) != 0)                          \
            yamd_test_fail(__FILE__, __LINE__, #expr, "expected \"%s\", got \"%s\"",   \
                           e_ ? e_ : "(null)", a_ ? a_ : "(null)");                    \
    } while (0)

#define YAMD_CHECK_MEM(actual, expected, size)                                        \
    do {                                                                              \
        const void *a_ = (actual);                                                    \
        const void *e_ = (expected);                                                  \
        size_t n_ = (size_t)(size);                                                   \
        yamd_test_count_check();                                                      \
        if (memcmp(a_, e_, n_) != 0)                                                  \
            yamd_test_fail(__FILE__, __LINE__, #actual,                                \
                           "first difference at %s", yamd_test_mem_diff(a_, e_, n_));   \
    } while (0)

#define YAMD_CHECK_NEAR(expr, expected, eps)                                          \
    do {                                                                              \
        double a_ = (double)(expr);                                                   \
        double e_ = (double)(expected);                                               \
        double d_ = a_ > e_ ? a_ - e_ : e_ - a_;                                      \
        yamd_test_count_check();                                                      \
        if (!(d_ <= (double)(eps)))                                                   \
            yamd_test_fail(__FILE__, __LINE__, #expr, "expected %g +- %g, got %g",     \
                           e_, (double)(eps), a_);                                     \
    } while (0)

/* Describes the first differing byte of two buffers, e.g. "offset 17: 0x2a != 0x20". */
const char *yamd_test_mem_diff(const void *a, const void *b, size_t n);

/* ---- running ---- */

/* Runs every case in every suite; returns the number of failed cases.
 * Accepts --filter <substring of a case id> and --list. */
int yamd_test_run_all(const yamd_test_suite *const *suites, int suite_count, int argc, char **argv);

/* The numbers of checks and failures so far, for a case that inspects the framework. */
int yamd_test_check_count(void);
int yamd_test_failure_count(void);

/* The suites, defined by test_main.c. */
extern const yamd_test_suite yamd_test_suites[];
extern const int yamd_test_suite_count;

/* ---- shared helpers ---- */

/* Runs argv[0] with the given arguments as a child process, capturing stdout.
 * Returns the exit code, or -1 when the process could not be started. */
int yamd_test_run_process(const char *const *argv, char *out, size_t out_cap);

/* Writes this test executable's own path, so a case can run itself. */
int yamd_test_self_path(char *out, size_t cap);

/* Creates a unique temporary directory and writes its path to out (UTF-8). */
int yamd_test_temp_dir(char *out, size_t cap);
void yamd_test_temp_cleanup(const char *dir);

#endif /* YAMD_TEST_H */
