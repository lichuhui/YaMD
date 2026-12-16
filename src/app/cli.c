#include "app/cli.h"

#include <string.h>

const char *yamd_cli_usage(void) {
    return "usage: yamd [options] [file]\n"
           "\n"
           "options:\n"
           "  --version      print the version and exit\n"
           "  --help         print this help and exit\n"
           "  --trace        write one trace line per frame to stdout\n"
           "  --new          start a new untitled document (ignore the saved session)\n"
           "  --new-window   start an independent window (fresh document, no session read or write)\n"
           "  --reopen-file  reopen the given file from disk (ignore recovery snapshots)\n";
}

yamd_cli yamd_cli_parse(int argc, char **argv) {
    yamd_cli cli;
    int i;
    cli.action = YAMD_CLI_RUN;
    cli.path = NULL;
    cli.trace = 0;
    cli.new_file = 0;
    cli.reopen = 0;
    cli.new_window = 0;
    cli.error = NULL;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            cli.action = YAMD_CLI_VERSION;
            return cli;
        }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            cli.action = YAMD_CLI_HELP;
            return cli;
        }
        if (strcmp(a, "--trace") == 0) {
            cli.trace = 1;
            continue;
        }
        if (strcmp(a, "--new") == 0) {
            cli.new_file = 1;
            continue;
        }
        if (strcmp(a, "--reopen-file") == 0) {
            cli.reopen = 1;
            continue;
        }
        if (strcmp(a, "--new-window") == 0) {
            cli.new_window = 1;
            continue;
        }
        if (a[0] == '-') {
            cli.action = YAMD_CLI_BAD_ARG;
            cli.error = a;
            return cli;
        }
        if (cli.path) {
            cli.action = YAMD_CLI_BAD_ARG;
            cli.error = "more than one file given";
            return cli;
        }
        cli.path = a;
    }
    if (cli.new_window && (cli.path || cli.new_file || cli.reopen)) {
        cli.action = YAMD_CLI_BAD_ARG;
        cli.error = "--new-window takes no other arguments";
        cli.new_window = 0;
        cli.new_file = 0;
        cli.reopen = 0;
        cli.path = NULL;
    } else if (cli.new_file && cli.path) {
        cli.action = YAMD_CLI_BAD_ARG;
        cli.error = "--new takes no file";
        cli.new_file = 0;
    } else if (cli.reopen && !cli.path) {
        cli.action = YAMD_CLI_BAD_ARG;
        cli.error = "--reopen-file requires a file";
        cli.reopen = 0;
    }
    return cli;
}
