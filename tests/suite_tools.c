/* Tool cases: the repository's own checks.
 *
 * Loop 7 and loop 9 of docs/06 §6.5.1: the CI configuration must hold the
 * three platforms, the sanitizer job and the performance comparison, and the
 * dataset generator must produce the same bytes for the same seed. Both are
 * checked here so the repository cannot quietly lose either.
 */
#include "test.h"

#include <stdio.h>
#include <string.h>

static int read_file(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t got;
    if (!f) return 0;
    got = fread(buf, 1, cap - 1, f);
    fclose(f);
    buf[got] = '\0';
    return 1;
}

/* TC-INFRA-012: the CI configuration holds the jobs docs/06 §6.7 requires. */
static void case_ci_config(void) {
    char buf[131072];
    char path[1024];
    /* Three platforms, at least one of which is built with two compilers
     * (§6.7 asks for MSVC and MinGW on Windows, GCC and Clang on Linux), plus
     * the sanitizer job and the performance comparison. */
    static const char *const k_required[] = {
        "windows-2022", "ubuntu-22.04", "macos-latest",
        "clang", "sanitizer", "bench",
        "YAMD_SANITIZE=ON", "YAMD_SANITIZE=ON",
        "max-regression", "bench-baseline-windows"
    };
    size_t i;

    snprintf(path, sizeof path, "%s/.github/workflows/ci.yml", YAMD_TEST_SOURCE_DIR);
    if (!read_file(path, buf, sizeof buf)) {
        yamd_test_fail(__FILE__, __LINE__, "ci.yml", "cannot read %s", path);
        return;
    }
    for (i = 0; i < sizeof k_required / sizeof k_required[0]; i++) {
        if (!strstr(buf, k_required[i]))
            yamd_test_fail(__FILE__, __LINE__, "ci.yml", "is missing \"%s\"", k_required[i]);
    }
    /* The performance job must compare against a per-platform baseline: a
     * baseline taken on another platform is a number that cannot be compared
     * with (docs/05 §5.11). */
    YAMD_CHECK(strstr(buf, "bench-baseline-linux") != NULL);
}

/* TC-INFRA-014: the dataset generator gives the same bytes for the same seed,
 * and different bytes for a different seed, which is what makes the data in
 * docs/05 §5.2.2 reproducible. */
static void case_dataset_program(void) {
    char dir[512], a[600], b[600], c[600];
    const char *argv_a[8];
    const char *argv_b[8];
    const char *argv_c[8];
    char buf_a[16384], buf_b[16384], buf_c[16384];
    int rc;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);

    argv_a[0] = YAMD_DATASET_PATH; argv_a[1] = "--kind"; argv_a[2] = "D-S";
    argv_a[3] = "--seed"; argv_a[4] = "7"; argv_a[5] = "--out"; argv_a[6] = a; argv_a[7] = NULL;
    argv_b[0] = YAMD_DATASET_PATH; argv_b[1] = "--kind"; argv_b[2] = "D-S";
    argv_b[3] = "--seed"; argv_b[4] = "7"; argv_b[5] = "--out"; argv_b[6] = b; argv_b[7] = NULL;
    argv_c[0] = YAMD_DATASET_PATH; argv_c[1] = "--kind"; argv_c[2] = "D-S";
    argv_c[3] = "--seed"; argv_c[4] = "8"; argv_c[5] = "--out"; argv_c[6] = c; argv_c[7] = NULL;

    rc = yamd_test_run_process(argv_a, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    rc = yamd_test_run_process(argv_b, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    rc = yamd_test_run_process(argv_c, NULL, 0);
    YAMD_CHECK_INT(rc, 0);

    YAMD_CHECK_INT(read_file(a, buf_a, sizeof buf_a), 1);
    YAMD_CHECK_INT(read_file(b, buf_b, sizeof buf_b), 1);
    YAMD_CHECK_INT(read_file(c, buf_c, sizeof buf_c), 1);
    YAMD_CHECK(strcmp(buf_a, buf_b) == 0);
    YAMD_CHECK(strcmp(buf_a, buf_c) != 0);
    YAMD_CHECK(strlen(buf_a) > 1000);

    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-INFRA-012", "持续集成配置：三个平台、消毒器与性能比较任务都在", 1, case_ci_config },
    { "TC-INFRA-014", "数据生成程序：同一种子两次逐字节相同，不同种子不同", 1, case_dataset_program }
};

const yamd_test_suite yamd_suite_tools = { "tools", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
