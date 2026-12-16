/* TC-WYS-019 fuzz runner: random keys and commands over the M4 editing model.
 *
 *   yamd_wys_fuzz [--iterations N] [--seed S] [--quiet]
 *   yamd_wys_fuzz --seconds N [--iterations CHUNK] [--seed S] [--quiet]
 *   yamd_wys_fuzz --seconds BATCH --state FILE [--target TOTAL] [--iterations CHUNK]
 *   yamd_wys_fuzz --seconds BATCH --state FILE --shard I/N [--target TOTAL] ...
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
 *
 * `--shard I/N` splits one cumulative soak across N independent processes (one
 * core each): shard I uses the state file `<FILE>.shard<I>` and runs chunks
 * I, I+N, I+2N, of the same global seed chain an unsharded soak would use, so
 * no chunk repeats and replays stay by global chunk number. Each shard's share
 * of `--target` is `target / N`; after each batch every shard reads the sibling
 * states and prints the combined elapsed/operations, and writes the combined
 * summary to `<FILE>` once all N shards finished (marked `combined 1`, which
 * the unsharded mode refuses to resume). Shards may run in parallel (on as many
 * cores as the machine has) or one after another; a shard state file is
 * refused when its stored shard_index/shard_total does not match the command,
 * so never reuse a shard state file with a different split.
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
    int shard_index;   /* 0 when unsharded; otherwise 0..shard_total-1 */
    int shard_total;   /* 0 unsharded, N for a sharded run */
    int combined;      /* 1 for the combined shard summary written to <FILE> */
} soak_state;

static void soak_state_init(soak_state *s, uint64_t seed) {
    memset(s, 0, sizeof *s);
    s->seed = seed;
}

/* Per-shard state path: `<base>.shard<I>`. The base path holds the combined
 * summary only once every shard finished. */
static int soak_shard_path(const char *base, int index, char *out, size_t cap) {
    if (!base || !out || cap == 0) return 0;
    if (snprintf(out, cap, "%s.shard%d", base, index) >= (int)cap) return 0;
    return 1;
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
        else if (strcmp(key, "shard_index") == 0) {
            if (fscanf(f, "%d", &s->shard_index) != 1 || s->shard_index < 0) {
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "shard_total") == 0) {
            if (fscanf(f, "%d", &s->shard_total) != 1 || s->shard_total < 0 ||
                s->shard_total > 64) {
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "combined") == 0) {
            if (fscanf(f, "%d", &s->combined) != 1 ||
                (s->combined != 0 && s->combined != 1)) {
                fclose(f);
                return -1;
            }
        } else {
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') {
            }
        }
    }
    fclose(f);
    if (version != 1 || !have_seed || !have_chunk) return -1;
    if (s->shard_total == 0 && s->shard_index != 0) return -1;
    if (s->shard_total > 0 && s->shard_index >= s->shard_total) return -1;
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
                 "i8_checks %llu\n"
                 "shard_index %d\n"
                 "shard_total %d\n"
                 "combined %d\n",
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
                 (unsigned long long)s->total.i8_checks, s->shard_index, s->shard_total,
                 s->combined) > 0;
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
                             const yamd_wys_fuzz_stats *total, int shard_index,
                             int shard_total) {
    if (shard_total > 0) {
        printf("soak shard %d/%d chunk %llu seed %llu elapsed %.1f/%.1f s ops %llu: text %llu "
               "key %llu command %llu i1 %llu i3 %llu i5 %llu i8 %llu undo %llu/%llu redo "
               "%llu/%llu\n",
               shard_index, shard_total, (unsigned long long)chunk,
               (unsigned long long)chunk_seed, elapsed, total_s,
               (unsigned long long)total->iterations, (unsigned long long)total->text_ops,
               (unsigned long long)total->key_ops, (unsigned long long)total->command_ops,
               (unsigned long long)total->i1_checks, (unsigned long long)total->i3_checks,
               (unsigned long long)total->i5_checks, (unsigned long long)total->i8_checks,
               (unsigned long long)total->undo_steps, (unsigned long long)total->undo_cmds,
               (unsigned long long)total->redo_steps, (unsigned long long)total->redo_cmds);
    } else {
        printf("soak chunk %llu seed %llu elapsed %.1f/%.1f s ops %llu: text %llu key %llu "
               "command %llu i1 %llu i3 %llu i5 %llu i8 %llu undo %llu/%llu redo %llu/%llu\n",
               (unsigned long long)chunk, (unsigned long long)chunk_seed, elapsed, total_s,
               (unsigned long long)total->iterations, (unsigned long long)total->text_ops,
               (unsigned long long)total->key_ops, (unsigned long long)total->command_ops,
               (unsigned long long)total->i1_checks, (unsigned long long)total->i3_checks,
               (unsigned long long)total->i5_checks, (unsigned long long)total->i8_checks,
               (unsigned long long)total->undo_steps, (unsigned long long)total->undo_cmds,
               (unsigned long long)total->redo_steps, (unsigned long long)total->redo_cmds);
    }
    fflush(stdout);
}

/* Reads every sibling shard state, prints the combined soak progress and once
 * all N shards finished writes the combined summary to `base_path`. Returns 1
 * when the combined target is reached, 0 otherwise (a missing/unreadable
 * sibling is reported and treated as not finished). */
static int soak_combined_report(const char *base_path, int shard_total, double target,
                                uint64_t base_seed) {
    yamd_wys_fuzz_stats sum;
    double sum_elapsed = 0.0;
    uint64_t sum_chunks = 0;
    int present = 0, k;
    char path[1400];

    memset(&sum, 0, sizeof sum);
    for (k = 0; k < shard_total; k++) {
        soak_state st;
        int loaded;
        if (!soak_shard_path(base_path, k, path, sizeof path)) {
            fprintf(stderr, "wys_fuzz: soak state path too long\n");
            return 0;
        }
        loaded = soak_state_load(path, base_seed, &st);
        if (loaded < 0) {
            fprintf(stderr, "wys_fuzz: soak shard state %s is malformed or unknown version\n",
                    path);
            continue;
        }
        if (loaded == 0) continue;
        if (st.combined || st.shard_total != shard_total || st.shard_index != k) {
            fprintf(stderr, "wys_fuzz: soak shard state %s does not belong to shard %d/%d\n",
                    path, k, shard_total);
            continue;
        }
        present++;
        sum_elapsed += st.elapsed;
        sum_chunks += st.next_chunk / (uint64_t)shard_total;
        add_stats(&sum, &st.total);
    }
    printf("wys_fuzz soak shards combined: %d/%d shards, elapsed %.1f/%.1f s, %llu chunks, "
           "%llu operations%s\n",
           present, shard_total, sum_elapsed, target, (unsigned long long)sum_chunks,
           (unsigned long long)sum.iterations,
           (present == shard_total && sum_elapsed + 1e-6 >= target)
               ? " (target reached)"
               : " (run remaining shards or more batches)");
    fflush(stdout);
    if (present == shard_total && sum_elapsed + 1e-6 >= target) {
        soak_state cs;
        soak_state_init(&cs, base_seed);
        cs.next_chunk = sum_chunks;
        cs.elapsed = sum_elapsed;
        cs.total = sum;
        cs.shard_index = 0;
        cs.shard_total = shard_total;
        cs.combined = 1;
        if (!soak_state_save(base_path, &cs)) {
            fprintf(stderr, "wys_fuzz: cannot write combined soak state %s\n", base_path);
            return 0;
        }
        printf("wys_fuzz soak complete: %.1f/%.1f s across %d shards, %llu chunks, %llu "
               "operations, seed %llu, no failure (combined summary -> %s)\n",
               sum_elapsed, target, shard_total, (unsigned long long)sum_chunks,
               (unsigned long long)sum.iterations, (unsigned long long)base_seed, base_path);
        fflush(stdout);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    size_t iterations = 1000000u;
    size_t seconds = 0;
    double target = 86400.0;
    int target_set = 0;
    uint64_t seed = 20261216ull;
    const char *state_path = NULL;
    const char *shard_arg = NULL;
    int shard_index = 0, shard_total = 0;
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
        } else if (strcmp(argv[i], "--shard") == 0 && i + 1 < (size_t)argc) {
            shard_arg = argv[++i];
        } else if (strcmp(argv[i], "--seed") == 0 && i + 1 < (size_t)argc) {
            seed = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
        } else {
            fprintf(stderr,
                    "usage: yamd_wys_fuzz [--iterations N] [--seconds N] [--seed S] [--quiet]\n"
                    "       yamd_wys_fuzz --seconds BATCH [--state FILE [--target TOTAL]] ...\n"
                    "       yamd_wys_fuzz --seconds BATCH --state FILE --shard I/N [--target TOTAL]\n");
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
    if (shard_arg) {
        char *end1 = NULL, *end2 = NULL;
        long a, b;
        a = strtol(shard_arg, &end1, 10);
        if (end1 == shard_arg || *end1 != '/') {
            fprintf(stderr, "wys_fuzz: --shard wants I/N (e.g. 0/8)\n");
            return 2;
        }
        b = strtol(end1 + 1, &end2, 10);
        if (*end2 != '\0' || b < 2 || b > 64 || a < 0 || a >= b) {
            fprintf(stderr, "wys_fuzz: --shard wants 0 <= I < N and 2 <= N <= 64\n");
            return 2;
        }
        shard_index = (int)a;
        shard_total = (int)b;
        if (!state_path || seconds == 0) {
            fprintf(stderr, "wys_fuzz: --shard needs --seconds and --state\n");
            return 2;
        }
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
        char shard_path[1400];
        const char *run_state_path = state_path;
        double shard_target = target / (double)(shard_total > 0 ? shard_total : 1);
        double elapsed_before;
        double batch_start;
        uint64_t step = shard_total > 0 ? (uint64_t)shard_total : 1;
        int loaded;

        if (shard_total > 0) {
            if (!soak_shard_path(state_path, shard_index, shard_path, sizeof shard_path)) {
                fprintf(stderr, "wys_fuzz: soak state path too long\n");
                return 2;
            }
            run_state_path = shard_path;
        }
        loaded = soak_state_load(run_state_path, seed, &st);
        if (loaded < 0) {
            fprintf(stderr, "wys_fuzz: cannot read soak state %s (malformed or unknown version)\n",
                    run_state_path);
            return 2;
        }
        if (loaded > 0 && st.combined) {
            fprintf(stderr,
                    "wys_fuzz: %s is a combined shard summary; resume from a shard state (use "
                    "--shard with --state) or start a fresh state file\n",
                    run_state_path);
            return 2;
        }
        if (loaded > 0 && shard_total > 0 &&
            (st.shard_total != shard_total || st.shard_index != shard_index)) {
            fprintf(stderr,
                    "wys_fuzz: soak state %s belongs to shard %d/%d, not %d/%d; use a fresh state "
                    "file or the matching split\n",
                    run_state_path, st.shard_index, st.shard_total, shard_index, shard_total);
            return 2;
        }
        if (loaded > 0) {
            if (shard_total > 0)
                printf("soak shard %d/%d resume: state %s next chunk %llu seed %llu elapsed "
                       "%.1f/%.1f s (combined %.1f s over %d shards) ops %llu\n",
                       shard_index, shard_total, run_state_path,
                       (unsigned long long)st.next_chunk, (unsigned long long)st.seed,
                       st.elapsed, shard_target, target, shard_total,
                       (unsigned long long)st.total.iterations);
            else
                printf("soak resume: state %s next chunk %llu seed %llu elapsed %.1f/%.1f s "
                       "ops %llu\n",
                       run_state_path, (unsigned long long)st.next_chunk,
                       (unsigned long long)st.seed, st.elapsed, shard_target,
                       (unsigned long long)st.total.iterations);
            fflush(stdout);
        } else {
            soak_state_init(&st, seed);
            st.shard_index = shard_index;
            st.shard_total = shard_total;
            st.next_chunk = shard_total > 0 ? (uint64_t)shard_index : 0;
            if (!soak_state_save(run_state_path, &st)) {
                fprintf(stderr, "wys_fuzz: cannot write soak state %s\n", run_state_path);
                return 2;
            }
        }
        if (st.elapsed >= shard_target) {
            if (shard_total > 0) {
                printf("wys_fuzz soak shard %d/%d already complete: %.1f/%.1f s, %llu "
                       "operations, next chunk %llu, seed %llu, no failure\n",
                       shard_index, shard_total, st.elapsed, shard_target,
                       (unsigned long long)st.total.iterations,
                       (unsigned long long)st.next_chunk, (unsigned long long)st.seed);
                fflush(stdout);
                (void)soak_combined_report(state_path, shard_total, target, st.seed);
            } else {
                printf("wys_fuzz soak already complete: %.1f/%.1f s, %llu operations, next chunk "
                       "%llu, seed %llu, no failure\n",
                       st.elapsed, shard_target, (unsigned long long)st.total.iterations,
                       (unsigned long long)st.next_chunk, (unsigned long long)st.seed);
            }
            return 0;
        }
        elapsed_before = st.elapsed;
        batch_start = yamd_clock_system();
        for (;;) {
            double batch_elapsed = yamd_clock_system() - batch_start;
            double cumulative = elapsed_before + batch_elapsed;
            uint64_t chunk_seed;
            uint64_t chunk_index = st.next_chunk;
            yamd_wys_fuzz_stats one;

            if (batch_elapsed >= (double)seconds || cumulative >= shard_target) break;
            chunk_seed = st.seed + chunk_index * 0x9E3779B97F4A7C15ull;
            if (chunk_seed == 0) chunk_seed = 1;
            rc = yamd_wys_fuzz_run(iterations, chunk_seed, &one, err, sizeof err, 1);
            if (rc != 0) {
                fprintf(stderr,
                        "wys_fuzz: soak %schunk %llu (seed %llu, elapsed %.1f s): %s\n",
                        shard_total > 0 ? "shard " : "", (unsigned long long)chunk_index,
                        (unsigned long long)chunk_seed,
                        elapsed_before + (yamd_clock_system() - batch_start),
                        err[0] ? err : "invariant failure");
                return 1;
            }
            add_stats(&st.total, &one);
            st.next_chunk += step;
            st.elapsed = elapsed_before + (yamd_clock_system() - batch_start);
            if (!soak_state_save(run_state_path, &st)) {
                fprintf(stderr, "wys_fuzz: cannot write soak state %s\n", run_state_path);
                return 2;
            }
            if (!quiet)
                soak_print_chunk(chunk_index, chunk_seed, st.elapsed, shard_target, &st.total,
                                 shard_index, shard_total);
        }
        if (shard_total > 0) {
            printf("wys_fuzz soak shard %d/%d batch complete: %.1f s this batch, shard cumulative "
                   "%.1f/%.1f s, %llu operations, next chunk %llu, seed %llu, no failure%s\n",
                   shard_index, shard_total, yamd_clock_system() - batch_start, st.elapsed,
                   shard_target, (unsigned long long)st.total.iterations,
                   (unsigned long long)st.next_chunk, (unsigned long long)st.seed,
                   st.elapsed >= shard_target ? " (shard target reached)"
                                              : " (run another batch to continue)");
            fflush(stdout);
            (void)soak_combined_report(state_path, shard_total, target, st.seed);
        } else {
            printf("wys_fuzz soak batch complete: %.1f s this batch, cumulative %.1f/%.1f s, "
                   "%llu chunks done, %llu operations, next chunk %llu, seed %llu, no "
                   "failure%s\n",
                   yamd_clock_system() - batch_start, st.elapsed, shard_target,
                   (unsigned long long)st.next_chunk, (unsigned long long)st.total.iterations,
                   (unsigned long long)st.next_chunk, (unsigned long long)st.seed,
                   st.elapsed >= shard_target ? " (target reached)"
                                              : " (run another batch to continue)");
            fflush(stdout);
        }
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
                soak_print_chunk(chunk, chunk_seed, elapsed, (double)seconds, &total, 0, 0);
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
