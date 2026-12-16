/* TC-WYS-019 fuzz runner: random keys and commands over the M4 editing model.
 *
 *   yamd_wys_fuzz [--iterations N] [--seed S] [--quiet]
 *   yamd_wys_fuzz --seconds N [--iterations CHUNK] [--seed S] [--quiet]
 *
 * The CTest entry runs one million operations (docs/06 §6.5.5 loop 20). The
 * soak mode (AC-M4-5) keeps starting fresh chunks with derived seeds until the
 * wall-clock duration has elapsed, printing one progress line per chunk so a
 * long run can be watched and a failure replayed from its chunk seed. */
#include "wys_fuzz.h"

#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void add_stats(yamd_wys_fuzz_stats *total, const yamd_wys_fuzz_stats *one) {
    total->iterations += one->iterations;
    total->text_ops += one->text_ops;
    total->key_ops += one->key_ops;
    total->command_ops += one->command_ops;
    total->command_edits += one->command_edits;
    total->edit_steps += one->edit_steps;
    total->undo_cmds += one->undo_cmds;
    total->redo_cmds += one->redo_cmds;
    total->undo_steps += one->undo_steps;
    total->redo_steps += one->redo_steps;
    total->resets += one->resets;
    total->i1_checks += one->i1_checks;
    total->i3_checks += one->i3_checks;
    total->i5_checks += one->i5_checks;
    total->i8_checks += one->i8_checks;
}

int main(int argc, char **argv) {
    size_t iterations = 1000000u;
    size_t seconds = 0;
    uint64_t seed = 20261216ull;
    int quiet = 0;
    int iterations_set = 0;
    yamd_wys_fuzz_stats stats;
    char err[512];
    size_t i;
    int rc;

    for (i = 1; i < (size_t)argc; i++) {
        if (strcmp(argv[i], "--iterations") == 0 && i + 1 < (size_t)argc) {
            iterations = (size_t)strtoull(argv[++i], NULL, 10);
            iterations_set = 1;
        } else if (strcmp(argv[i], "--seconds") == 0 && i + 1 < (size_t)argc) {
            seconds = (size_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else {
            fprintf(stderr, "usage: yamd_wys_fuzz [--iterations N] [--seconds N] [--seed S] "
                            "[--quiet]\n");
            return 2;
        }
    }
    if (iterations == 0) {
        fprintf(stderr, "wys_fuzz: iterations must be >= 1\n");
        return 2;
    }
    err[0] = '\0';
    if (seconds == 0) {
        rc = yamd_wys_fuzz_run(iterations, seed, &stats, err, sizeof err, quiet);
        if (rc != 0) {
            fprintf(stderr, "wys_fuzz: seed %llu: %s\n", (unsigned long long)seed,
                    err[0] ? err : "invariant failure");
            return 1;
        }
        return 0;
    }

    if (!iterations_set) iterations = 20000u;
    {
        yamd_wys_fuzz_stats total;
        double start = yamd_clock_system();
        uint64_t chunk = 0;
        memset(&total, 0, sizeof total);
        for (;;) {
            double elapsed = yamd_clock_system() - start;
            uint64_t chunk_seed;
            yamd_wys_fuzz_stats one;
            if (elapsed >= (double)seconds) break;
            chunk_seed = seed + chunk * 0x9E3779B97F4A7C15ull;
            if (chunk_seed == 0) chunk_seed = 1;
            rc = yamd_wys_fuzz_run(iterations, chunk_seed, &one, err, sizeof err, 1);
            if (rc != 0) {
                fprintf(stderr, "wys_fuzz: soak chunk %llu (seed %llu, elapsed %.1f s): %s\n",
                        (unsigned long long)chunk, (unsigned long long)chunk_seed,
                        yamd_clock_system() - start,
                        err[0] ? err : "invariant failure");
                return 1;
            }
            add_stats(&total, &one);
            elapsed = yamd_clock_system() - start;
            if (!quiet) {
                printf("soak chunk %llu seed %llu elapsed %.1f/%.1f s ops %llu: text %llu key "
                       "%llu command %llu i1 %llu i3 %llu i5 %llu i8 %llu undo %llu/%llu redo "
                       "%llu/%llu\n",
                       (unsigned long long)chunk, (unsigned long long)chunk_seed, elapsed,
                       (double)seconds, (unsigned long long)total.iterations,
                       (unsigned long long)total.text_ops, (unsigned long long)total.key_ops,
                       (unsigned long long)total.command_ops,
                       (unsigned long long)total.i1_checks, (unsigned long long)total.i3_checks,
                       (unsigned long long)total.i5_checks, (unsigned long long)total.i8_checks,
                       (unsigned long long)total.undo_steps, (unsigned long long)total.undo_cmds,
                       (unsigned long long)total.redo_steps, (unsigned long long)total.redo_cmds);
                fflush(stdout);
            }
            chunk++;
        }
        printf("wys_fuzz soak complete: %.1f s, %llu chunks, %llu operations, seed %llu, no "
               "failure\n",
               yamd_clock_system() - start, (unsigned long long)chunk,
               (unsigned long long)total.iterations, (unsigned long long)seed);
        fflush(stdout);
    }
    return 0;
}
