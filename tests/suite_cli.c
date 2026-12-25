/* Command-line cases: loop 1 and loop 6 of docs/06 §6.5.1. The parsing is a
 * pure function, so these run with no window; the program's own behaviour is
 * covered by the CTest case yamd_version. */
#include "test.h"

#include "app/cli.h"
#include "core/version.h"

#include <string.h>

static void case_version(void) {
    const char *argv[] = { "yamd", "--version", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_VERSION);
    YAMD_CHECK(strstr(yamd_version_line(), "YaMD ") == yamd_version_line());
    YAMD_CHECK(strstr(yamd_version_line(), YAMD_VERSION_STRING) != NULL);
}

static void case_version_short(void) {
    const char *argv[] = { "yamd", "-v", NULL };
    YAMD_CHECK_INT(yamd_cli_parse(2, (char **)argv).action, YAMD_CLI_VERSION);
}

static void case_help(void) {
    const char *argv[] = { "yamd", "--help", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_HELP);
    YAMD_CHECK(strstr(yamd_cli_usage(), "usage:") != NULL);
}

static void case_file_argument(void) {
    const char *argv[] = { "yamd", "notes.md", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK_STR(cli.path, "notes.md");
}

static void case_trace_flag(void) {
    const char *argv[] = { "yamd", "--trace", "notes.md", NULL };
    yamd_cli cli = yamd_cli_parse(3, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK_INT(cli.trace, 1);
    YAMD_CHECK_STR(cli.path, "notes.md");
}

static void case_unknown_argument(void) {
    const char *argv[] = { "yamd", "--nonsense", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_BAD_ARG);
    YAMD_CHECK_STR(cli.error, "--nonsense");
}

static void case_too_many_files(void) {
    const char *argv[] = { "yamd", "a.md", "b.md", NULL };
    yamd_cli cli = yamd_cli_parse(3, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_BAD_ARG);
    YAMD_CHECK(cli.error != NULL);
}

static void case_no_arguments(void) {
    const char *argv[] = { "yamd", NULL };
    yamd_cli cli = yamd_cli_parse(1, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK(cli.path == NULL);
    YAMD_CHECK_INT(cli.trace, 0);
}

static void case_new_flag(void) {
    /* FR-FILE-020 */
    const char *argv[] = { "yamd", "--new", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK_INT(cli.new_file, 1);
    YAMD_CHECK(cli.path == NULL);
    /* --new with a file is contradictory: the new document has no path. */
    {
        const char *bad[] = { "yamd", "--new", "a.md", NULL };
        yamd_cli b = yamd_cli_parse(3, (char **)bad);
        YAMD_CHECK_INT(b.action, YAMD_CLI_BAD_ARG);
        YAMD_CHECK(strstr(b.error, "--new") != NULL);
    }
}

static void case_reopen_flag(void) {
    /* FR-FILE-020 */
    const char *argv[] = { "yamd", "--reopen-file", "notes.md", NULL };
    yamd_cli cli = yamd_cli_parse(3, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK_INT(cli.reopen, 1);
    YAMD_CHECK_STR(cli.path, "notes.md");
    YAMD_CHECK_INT(cli.new_file, 0);
    /* Without a file there is nothing to reopen. */
    {
        const char *bad[] = { "yamd", "--reopen-file", NULL };
        yamd_cli b = yamd_cli_parse(2, (char **)bad);
        YAMD_CHECK_INT(b.action, YAMD_CLI_BAD_ARG);
        YAMD_CHECK(strstr(b.error, "--reopen-file") != NULL);
    }
    /* Flags can follow the file as well. */
    {
        const char *after[] = { "yamd", "--trace", "notes.md", "--reopen-file", NULL };
        yamd_cli c = yamd_cli_parse(4, (char **)after);
        YAMD_CHECK_INT(c.action, YAMD_CLI_RUN);
        YAMD_CHECK_INT(c.trace, 1);
        YAMD_CHECK_INT(c.reopen, 1);
        YAMD_CHECK_STR(c.path, "notes.md");
    }
}

static void case_new_window_flag(void) {
    /* FR-FILE-016 */
    const char *argv[] = { "yamd", "--new-window", NULL };
    yamd_cli cli = yamd_cli_parse(2, (char **)argv);
    YAMD_CHECK_INT(cli.action, YAMD_CLI_RUN);
    YAMD_CHECK_INT(cli.new_window, 1);
    YAMD_CHECK(cli.path == NULL);
    YAMD_CHECK_INT(cli.new_file, 0);
    YAMD_CHECK_INT(cli.reopen, 0);
    YAMD_CHECK(strstr(yamd_cli_usage(), "--new-window") != NULL);
    /* The new window may open one file (Open in new window), but cannot be
     * combined with the other start modes: it owns no session. */
    {
        const char *with_file[] = { "yamd", "--new-window", "a.md", NULL };
        yamd_cli w = yamd_cli_parse(3, (char **)with_file);
        YAMD_CHECK_INT(w.action, YAMD_CLI_RUN);
        YAMD_CHECK_INT(w.new_window, 1);
        YAMD_CHECK_STR(w.path, "a.md");
    }
    {
        const char *bad[] = { "yamd", "--new-window", "--new", NULL };
        yamd_cli b = yamd_cli_parse(3, (char **)bad);
        YAMD_CHECK_INT(b.action, YAMD_CLI_BAD_ARG);
        YAMD_CHECK(strstr(b.error, "--new-window") != NULL);
    }
    {
        const char *bad[] = { "yamd", "--new-window", "--reopen-file", "a.md", NULL };
        yamd_cli b = yamd_cli_parse(4, (char **)bad);
        YAMD_CHECK_INT(b.action, YAMD_CLI_BAD_ARG);
        YAMD_CHECK(strstr(b.error, "--new-window") != NULL);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-CLI-001", "版本参数：程序带 --version 启动时输出版本号", 5, case_version },
    { "TC-CLI-002", "版本参数：-v 与 --version 等价", 1, case_version_short },
    { "TC-CLI-003", "帮助参数：--help 输出用法", 1, case_help },
    { "TC-CLI-004", "文件参数：以路径启动时记录该路径", 1, case_file_argument },
    { "TC-CLI-005", "追踪开关：--trace 与文件参数同时给出", 1, case_trace_flag },
    { "TC-CLI-006", "未知参数：报告为参数错误并指出是哪一个", 1, case_unknown_argument },
    { "TC-CLI-007", "多个文件：报告为参数错误", 1, case_too_many_files },
    { "TC-CLI-008", "无参数：打开空白文档", 1, case_no_arguments },
    { "TC-CLI-009", "新文档参数：--new 单独有效，与文件路径同用报错", 1, case_new_flag },
    { "TC-CLI-010", "重开参数：--reopen-file 带文件有效、缺文件报错、可在路径之后", 1, case_reopen_flag },
    { "TC-CLI-011", "新窗口参数：--new-window 单独有效，与文件或其他启动模式同用报错", 1, case_new_window_flag }
};

const yamd_test_suite yamd_suite_cli = { "cli", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
