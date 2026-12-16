/* TC-WYS-019 fuzz runner: random keys and commands over the M4 editing model.
 *
 *   yamd_wys_fuzz [--iterations N] [--seed S] [--quiet]
 *
 * The CTest entry runs one million operations (docs/06 §6.5.5 loop 20). */
#include "wys_fuzz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    size_t iterations = 1000000u;
    uint64_t seed = 20261216ull;
    int quiet = 0;
    yamd_wys_fuzz_stats stats;
    char err[512];
    size_t i;
    int rc;

    for (i = 1; i < (size_t)argc; i++) {
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < (size_t)argc) {
            iterations = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else {
            fprintf(stderr, "usage: yamd_wys_fuzz [--iterations N] [--seed S] [--quiet]\n");
            return 2;
        }
    }
    err[0] = '\0';
    rc = yamd_wys_fuzz_run(iterations, seed, &stats, err, sizeof err, quiet);
    if (rc != 0) {
        fprintf(stderr, "wys_fuzz: seed %llu: %s\n", (unsigned long long)seed,
                err[0] ? err : "invariant failure");
        return 1;
    }
    return 0;
}
