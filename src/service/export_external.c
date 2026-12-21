#include "service/export_external.h"
#include "service/i18n.h"
#include "support/path.h"

#include "service/file.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  define EXT_PROCESS_ID() ((unsigned long)GetCurrentProcessId())
#else
#  include <unistd.h>
#  define EXT_PROCESS_ID() ((unsigned long)getpid())
#endif

static void ext_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

int yamd_external_temp_paths(const char *output_path, char *input_path, size_t input_cap,
                             char *temp_output, size_t temp_cap) {
    static unsigned long seq;
    unsigned long n;
    int a, b;
    if (!output_path || !output_path[0] || !input_path || !input_cap || !temp_output ||
        !temp_cap)
        return 0;
    n = ++seq;
    a = snprintf(input_path, input_cap, "%s.yamd-in-%lu-%lu", output_path, EXT_PROCESS_ID(), n);
    b = snprintf(temp_output, temp_cap, "%s.yamd-out-%lu-%lu", output_path, EXT_PROCESS_ID(), n);
    return a > 0 && (size_t)a < input_cap && b > 0 && (size_t)b < temp_cap;
}

static int ext_exists(const char *path) {
    FILE *f = yamd_path_fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

int yamd_external_export(const char *markdown, size_t len, const char *command,
                         const char *doc_dir, const char *output_path, const char *input_temp,
                         const char *output_temp, int timeout_ms,
                         yamd_process_cancel_fn cancelled, void *cancel_user,
                         yamd_external_run_fn runner, void *runner_user, char *err,
                         size_t err_cap) {
    char cmdline[4096], run_err[256];
    const char *dir = doc_dir && doc_dir[0] ? doc_dir : ".";
    const yamd_fs *fs;
    FILE *f;
    int ok;

    if (err && err_cap) err[0] = '\0';
    if (!command || !command[0]) {
        ext_error(err, err_cap, "No external command configured");
        return 0;
    }
    if (!output_path || !output_path[0] || !input_temp || !input_temp[0] || !output_temp ||
        !output_temp[0]) {
        ext_error(err, err_cap, "invalid path");
        return 0;
    }
    if (cancelled && cancelled(cancel_user)) {
        ext_error(err, err_cap, "cancelled");
        return 0;
    }
    if (!yamd_process_format_external(command, input_temp, output_temp, dir, cmdline,
                                      sizeof cmdline)) {
        ext_error(err, err_cap, "The external command line is too long");
        return 0;
    }

    f = yamd_path_fopen(input_temp, "wb");
    if (!f) {
        ext_error(err, err_cap, "cannot write the input file");
        return 0;
    }
    if (len && fwrite(markdown ? markdown : "", 1, len, f) != len) {
        fclose(f);
        yamd_path_remove(input_temp);
        ext_error(err, err_cap, "cannot write the input file");
        return 0;
    }
    if (fclose(f) != 0) {
        yamd_path_remove(input_temp);
        ext_error(err, err_cap, "cannot write the input file");
        return 0;
    }
    /* A stale file from an earlier failed run must never be mistaken for the
     * command's output. */
    yamd_path_remove(output_temp);

    run_err[0] = '\0';
    if (runner)
        ok = runner(runner_user, cmdline, input_temp, output_temp, dir, timeout_ms, cancelled,
                    cancel_user, run_err, sizeof run_err) == 0;
    else
        ok = yamd_process_run_line(cmdline, NULL, 0, run_err, sizeof run_err, timeout_ms,
                                   cancelled, cancel_user) == 0;
    if (!ok) {
        int was_cancelled = (cancelled && cancelled(cancel_user)) ||
                            strcmp(run_err, "the external command was cancelled") == 0;
        ext_error(err, err_cap, "%s",
                  was_cancelled ? "cancelled"
                                : (run_err[0] ? run_err : "the external command failed"));
        yamd_path_remove(input_temp);
        yamd_path_remove(output_temp);
        return 0;
    }
    if (cancelled && cancelled(cancel_user)) {
        yamd_path_remove(input_temp);
        yamd_path_remove(output_temp);
        ext_error(err, err_cap, "cancelled");
        return 0;
    }
    if (!ext_exists(output_temp)) {
        yamd_path_remove(input_temp);
        yamd_path_remove(output_temp);
        ext_error(err, err_cap, "the external command did not produce an output file");
        return 0;
    }
    fs = yamd_fs_active();
    if (!fs || !fs->replace ||
        fs->replace(fs->user, output_temp, output_path) != YAMD_FS_OK) {
        yamd_path_remove(input_temp);
        yamd_path_remove(output_temp);
        ext_error(err, err_cap, "cannot replace %s", output_path);
        return 0;
    }
    yamd_path_remove(input_temp);
    return 1;
}
