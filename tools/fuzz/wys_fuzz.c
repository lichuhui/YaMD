/* TC-WYS-019 fuzz runner: random keys and commands over the M4 editing model.
 *
 *   yamd_wys_fuzz [--iterations N] [--seed S] [--quiet]
 *   yamd_wys_fuzz --seconds N [--iterations CHUNK] [--seed S] [--quiet]
 *   yamd_wys_fuzz --seconds BATCH --state FILE [--target TOTAL] [--iterations CHUNK]
 *
 * The CTest entry runs one million operations (docs/06 §6.5.5 loop 20). The
 * soak mode (AC-M4-5) keeps starting fresh chunks with derived seeds until the
 * wall-clock duration has elapsed, printing one progress line per chunk so a
 * long run can be watched and a failure replayed from its chunk seed.
 *
 * With `--state FILE` the soak is resumable in batches: the state file records
 * the base seed, the next chunk index, the cumulative elapsed seconds and the
 * accumulated statistics after every finished chunk. Each invocation runs for
 * `--seconds` of wall time (a batch), continues the global chunk numbering and
 * seed chain from the state, and stops once the cumulative elapsed time
 * reaches `--target` (default 86400). Shutting the machine down between
 * batches loses nothing but the unfinished chunk (which reruns from the same
 * seed) and the 24-hour soak can be completed as any number of shorter runs.
 */
#include "wys_fuzz.h"

#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#endif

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

/* ---- resumable soak state (AC-M4-5 batches) ------------------------------ */

typedef struct soak_state {
    uint64_t seed;
    uint64_t next_chunk;
    double elapsed;
    yamd_wys_fuzz_stats total;
} soak_state;

static void soak_state_init(soak_state *s, uint64_t seed) {
    memset(s, 0, sizeof *s);
    s->seed = seed;
}

/* Reads `path` into `s`. Returns 1 when loaded, 0 when the file does not exist
 * (a fresh state is left in `s`), -1 when the file is malformed or from an
 * unknown format version. */
static int soak_state_load(const char *path, uint64_t default_seed, soak_state *s) {
    FILE *f;
    char key[64];
    int version = 0;
    int have_seed = 0, have_chunk = 0;

    soak_state_init(s, default_seed);
    f = fopen(path, "r");
    if (!f) return 0;
    while (fscanf(f, "%63s", key) == 1) {
        unsigned long long v = 0;
#define SOAK_U64(field)                                                              \
        do {                                                                         \
            if (fscanf(f, "%llu", &v) != 1) {                                        \
                fclose(f);                                                           \
                return -1;                                                           \
            }                                                                        \
            (field) = (size_t)v;                                                     \
        } while (0)
        if (strcmp(key, "version") == 0) {
            if (fscanf(f, "%d", &version) != 1 || version != 1) {
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "seed") == 0) {
            if (fscanf(f, "%llu", &v) != 1) {
                fclose(f);
                return -1;
            }
            s->seed = (uint64_t)v;
            have_seed = 1;
        } else if (strcmp(key, "next_chunk") == 0) {
            if (fscanf(f, "%llu", &v) != 1) {
                fclose(f);
                return -1;
            }
            s->next_chunk = (uint64_t)v;
            have_chunk = 1;
        } else if (strcmp(key, "elapsed") == 0) {
            if (fscanf(f, "%lf", &s->elapsed) != 1 || !(s->elapsed >= 0.0)) {
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "iterations") == 0) SOAK_U64(s->total.iterations);
        else if (strcmp(key, "text_ops") == 0) SOAK_U64(s->total.text_ops);
        else if (strcmp(key, "key_ops") == 0) SOAK_U64(s->total.key_ops);
        else if (strcmp(key, "command_ops") == 0) SOAK_U64(s->total.command_ops);
        else if (strcmp(key, "command_edits") == 0) SOAK_U64(s->total.command_edits);
        else if (strcmp(key, "edit_steps") == 0) SOAK_U64(s->total.edit_steps);
        else if (strcmp(key, "undo_cmds") == 0) SOAK_U64(s->total.undo_cmds);
        else if (strcmp(key, "redo_cmds") == 0) SOAK_U64(s->total.redo_cmds);
        else if (strcmp(key, "undo_steps") == 0) SOAK_U64(s->total.undo_steps);
        else if (strcmp(key, "redo_steps") == 0) SOAK_U64(s->total.redo_steps);
        else if (strcmp(key, "resets") == 0) SOAK_U64(s->total.resets);
        else if (strcmp(key, "i1_checks") == 0) SOAK_U64(s->total.i1_checks);
        else if (strcmp(key, "i3_checks") == 0) SOAK_U64(s->total.i3_checks);
        else if (strcmp(key, "i5_checks") == 0) SOAK_U64(s->total.i5_checks);
        else if (strcmp(key, "i8_checks") == 0) SOAK_U64(s->total.i8_checks);
#undef SOAK_U64
        else {
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') {
            }
        }
    }
    fclose(f);
    if (version != 1 || !have_seed || !have_chunk) return -1;
    return 1;
}

/* Writes the state atomically (temp file then replace), so a crash or power
 * loss during a batch leaves the last finished chunk's state intact. */
static int soak_state_save(const char *path, const soak_state *s) {
    char temp[1200];
    FILE *f;
    int ok;

    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) return 0;
    f = fopen(temp, "wb");
    if (!f) return 0;
    ok = fprintf(f,
                 "version 1\n"
                 "seed %llu\n"
                 "next_chunk %llu\n"
                 "elapsed %.6f\n"
                 "iterations %llu\n"
                 "text_ops %llu\n"
                 "key_ops %llu\n"
                 "command_ops %llu\n"
                 "command_edits %llu\n"
                 "edit_steps %llu\n"
                 "undo_cmds %llu\n"
                 "redo_cmds %llu\n"
                 "undo_steps %llu\n"
                 "redo_steps %llu\n"
                 "resets %llu\n"
                 "i1_checks %llu\n"
                 "i3_checks %llu\n"
                 "i5_checks %llu\n"
                 "i8_checks %llu\n",
                 (unsigned long long)s->seed, (unsigned long long)s->next_chunk, s->elapsed,
                 (unsigned long long)s->total.iterations, (unsigned long long)s->total.text_ops,
                 (unsigned long long)s->total.key_ops, (unsigned long long)s->total.command_ops,
                 (unsigned long long)s->total.command_edits,
                 (unsigned long long)s->total.edit_steps,
                 (unsigned long long)s->total.undo_cmds, (unsigned long long)s->total.redo_cmds,
                 (unsigned long long)s->total.undo_steps,
                 (unsigned long long)s->total.redo_steps, (unsigned long long)s->total.resets,
                 (unsigned long long)s->total.i1_checks, (unsigned long long)s->total.i3_checks,
                 (unsigned long long)s->total.i5_checks,
                 (unsigned long long)s->total.i8_checks) > 0;
    if (ok && (fflush(f) != 0 || ferror(f))) ok = 0;
    if (fclose(f) != 0) ok = 0;
    if (!ok) {
        remove(temp);
        return 0;
    }
#if defined(_WIN32)
    if (!MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        remove(temp);
        return 0;
    }
#else
    if (rename(temp, path) != 0) {
        remove(temp);
        return 0;
    }
#endif
    return 1;
}

static void soak_print_chunk(uint64_t chunk, uint64_t chunk_seed, double elapsed, double total_s,
                             const yamd_wys_fuzz_stats *total) {
    printf("soak chunk %llu seed %llu elapsed %.1f/%.1f s ops %llu: text %llu key %llu "
           "command %llu i1 %llu i3 %llu i5 %llu i8 %llu undo %llu/%llu redo %llu/%llu\n",
           (unsigned long long)chunk, (unsigned long long)chunk_seed, elapsed, total_s,
           (unsigned long long)total->iterations, (unsigned long long)total->text_ops,
           (unsigned long long)total->key_ops, (unsigned long long)total->command_ops,
           (unsigned long long)total->i1_checks, (unsigned long long)total->i3_checks,
           (unsigned long long)total->i5_checks, (unsigned long long)total->i8_checks,
           (unsigned long long)total->undo_steps, (unsigned long long)total->undo_cmds,
           (unsigned long long)total->redo_steps, (unsigned long long)total->redo_cmds);
    fflush(stdout);
}

int main(int argc, char **argv) {
    size_t iterations = 1000000u;
    size_t seconds = 0;
    double target = 86400.0;
    int target_set = 0;
    uint64_t seed = 20261216ull;
    const char *state_path = NULL;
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
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < (size_t)argc) {
            target = strtod(argv[++i], NULL);
            target_set = 1;
        } else if (strcmp(argv[i], "--state") == 0 && i + 1 < (size_t)argc) {
            state_path = argv[++i];
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else {
            fprintf(stderr,
                    "usage: yamd_wys_fuzz [--iterations N] [--seconds N] [--seed S] [--quiet]\n"
                    "       yamd_wys_fuzz --seconds BATCH [--state FILE [--target TOTAL]] ...\n");
            return 2;
        }
    }
    if (iterations == 0) {
        fprintf(stderr, "wys_fuzz: iterations must be >= 1\n");
        return 2;
    }
    if (target_set && !state_path) {
        fprintf(stderr, "wys_fuzz: --target needs --state\n");
        return 2;
    }
    if (state_path && !(target > 0.0)) {
        fprintf(stderr, "wys_fuzz: --target must be > 0\n");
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

    if (state_path) {
        soak_state st;
        double elapsed_before;
        double batch_start;
        int loaded = soak_state_load(state_path, seed, &st);
        if (loaded < 0) {
            fprintf(stderr, "wys_fuzz: cannot read soak state %s (malformed or unknown version)\n",
                    state_path);
            return 2;
        }
        if (loaded > 0) {
            printf("soak resume: state %s next chunk %llu seed %llu elapsed %.1f/%.1f s ops %llu\n",
                   state_path, (unsigned long long)st.next_chunk,
                   (unsigned long long)st.seed, st.elapsed, target,
                   (unsigned long long)st.total.iterations);
            fflush(stdout);
        } else {
            soak_state_init(&st, seed);
            if (!soak_state_save(state_path, &st)) {
                fprintf(stderr, "wys_fuzz: cannot write soak state %s\n", state_path);
                return 2;
            }
        }
        if (st.elapsed >= target) {
            printf("wys_fuzz soak already complete: %.1f/%.1f s, %llu operations, next chunk %llu, "
                   "seed %llu, no failure\n",
                   st.elapsed, target, (unsigned long long)st.total.iterations,
                   (unsigned long long)st.next_chunk, (unsigned long long)st.seed);
            return 0;
        }
        elapsed_before = st.elapsed;
        batch_start = yamd_clock_system();
        for (;;) {
            double batch_elapsed = yamd_clock_system() - batch_start;
            double cumulative = elapsed_before + batch_elapsed;
            uint64_t chunk_seed;
            yamd_wys_fuzz_stats one;

            if (batch_elapsed >= (double)seconds || cumulative >= target) break;
            chunk_seed = st.seed + st.next_chunk * 0x9E3779B97F4A7C15ull;
            if (chunk_seed == 0) chunk_seed = 1;
            rc = yamd_wys_fuzz_run(iterations, chunk_seed, &one, err, sizeof err, 1);
            if (rc != 0) {
                fprintf(stderr,
                        "wys_fuzz: soak chunk %llu (seed %llu, elapsed %.1f s): %s\n",
                        (unsigned long long)st.next_chunk, (unsigned long long)chunk_seed,
                        elapsed_before + (yamd_clock_system() - batch_start),
                        err[0] ? err : "invariant failure");
                return 1;
            }
            add_stats(&st.total, &one);
            st.next_chunk++;
            st.elapsed = elapsed_before + (yamd_clock_system() - batch_start);
            if (!soak_state_save(state_path, &st)) {
                fprintf(stderr, "wys_fuzz: cannot write soak state %s\n", state_path);
                return 2;
            }
            if (!quiet)
                soak_print_chunk(st.next_chunk - 1, chunk_seed, st.elapsed, target, &st.total);
        }
        printf("wys_fuzz soak batch complete: %.1f s this batch, cumulative %.1f/%.1f s, %llu "
               "chunks done, %llu operations, next chunk %llu, seed %llu, no failure%s\n",
               yamd_clock_system() - batch_start, st.elapsed, target,
               (unsigned long long)st.next_chunk, (unsigned long long)st.total.iterations,
               (unsigned long long)st.next_chunk, (unsigned long long)st.seed,
               st.elapsed >= target ? " (target reached)" : " (run another batch to continue)");
        fflush(stdout);
        return 0;
    }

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
            if (!quiet)
                soak_print_chunk(chunk, chunk_seed, elapsed, (double)seconds, &total);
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
