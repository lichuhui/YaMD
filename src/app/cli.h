/* The command line, parsed before any window exists (docs/06 §6.5.1 loop 1,
 * loop 6). Kept out of main() so the tests can call it directly and compare the
 * parsed result, and so `--version` works with no window at all.
 */
#ifndef YAMD_APP_CLI_H
#define YAMD_APP_CLI_H

#include <stddef.h>

typedef enum yamd_cli_action {
    YAMD_CLI_RUN = 0,    /* open the window */
    YAMD_CLI_VERSION,    /* print the version and stop */
    YAMD_CLI_HELP,       /* print the usage and stop */
    YAMD_CLI_BAD_ARG     /* print the error and stop */
} yamd_cli_action;

typedef struct yamd_cli {
    yamd_cli_action action;
    const char *path;    /* the file to open, or NULL */
    int trace;           /* --trace: write the frame trace to stdout */
    int new_file;        /* --new: start a fresh untitled document (no session restore) */
    int reopen;          /* --reopen-file: with a file, ignore recovery and read it from disk */
    int new_window;      /* --new-window: an independent fresh window (no session read/write) */
    const char *error;   /* for YAMD_CLI_BAD_ARG */
} yamd_cli;

/* Parses argv. Never allocates; the pointers borrow from argv. */
yamd_cli yamd_cli_parse(int argc, char **argv);

/* The usage text, for --help. */
const char *yamd_cli_usage(void);

#endif /* YAMD_APP_CLI_H */
