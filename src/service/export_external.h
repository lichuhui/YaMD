/* External command export (FR-IO-007, docs/04 §4.11.3): runs a user-configured
 * command template with an input Markdown snapshot, an output file and the
 * document folder. The command writes its result to the output placeholder;
 * only a successful exit (code 0) with the output file present replaces the
 * chosen target atomically, so cancellation or failure leaves the original
 * target untouched (NFR-STAB-013). */
#ifndef YAMD_SERVICE_EXPORT_EXTERNAL_H
#define YAMD_SERVICE_EXPORT_EXTERNAL_H

#include <stddef.h>

#include "service/process.h"

/* Longest stored command template including the terminator. */
#define YAMD_EXTERNAL_COMMAND_MAX 1023
/* A command still running after this many milliseconds is terminated. */
#define YAMD_EXTERNAL_TIMEOUT_MS 120000

/* Test seam replacing the process runner: receives the formatted command
 * line plus the input/output/dir paths the placeholders expanded to; returns
 * 0 on success (and writes the output file), non-zero with `err` set. */
typedef int (*yamd_external_run_fn)(void *user, const char *cmdline, const char *input_path,
                                    const char *output_path, const char *dir, int timeout_ms,
                                    yamd_process_cancel_fn cancelled, void *cancel_user,
                                    char *err, size_t err_cap);

/* Builds unique temporary paths beside `output_path`: the Markdown input file
 * and the output file the command writes before it is moved into place.
 * Returns 1 on success, 0 when a path does not fit. */
int yamd_external_temp_paths(const char *output_path, char *input_path, size_t input_cap,
                             char *temp_output, size_t temp_cap);

/* Runs one external command export. `command` is the template with `{input}`,
 * `{output}` and `{dir}` placeholders; `input_temp` and `output_temp` are the
 * temporary files from yamd_external_temp_paths (already shown in the
 * confirmed command line). `runner` replaces the real process when non-NULL.
 * Returns 1 after the target is replaced, 0 with `err` set (`"cancelled"`
 * when cancellation stopped the run). */
int yamd_external_export(const char *markdown, size_t len, const char *command,
                         const char *doc_dir, const char *output_path, const char *input_temp,
                         const char *output_temp, int timeout_ms,
                         yamd_process_cancel_fn cancelled, void *cancel_user,
                         yamd_external_run_fn runner, void *runner_user, char *err,
                         size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_EXTERNAL_H */
