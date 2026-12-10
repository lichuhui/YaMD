/* A process stand-in: records the command line it was given and answers with
 * a preset output, so the upload and export paths can be tested without
 * running anything (docs/06 §6.3.2 "进程替身").
 */
#ifndef YAMD_TESTS_FIXTURE_PROCESS_H
#define YAMD_TESTS_FIXTURE_PROCESS_H

#include <stddef.h>

/* Replaces process launching; returns the previous recorder. */
void yamd_fixture_process_install(void);
void yamd_fixture_process_uninstall(void);

/* Sets what the next run of `command` answers: its standard output and exit
 * code. */
void yamd_fixture_process_answer(const char *command, const char *stdout_text, int exit_code);

/* The last command line, and how many times a command was started. */
const char *yamd_fixture_process_last_command(void);
int yamd_fixture_process_run_count(void);

/* Runs `command` through the stand-in; the test uses this to prove the
 * stand-in is wired into the product's own call site. */
int yamd_fixture_process_run(const char *command, const char *input_path,
                             char *out, size_t out_cap);

#endif /* YAMD_TESTS_FIXTURE_PROCESS_H */
