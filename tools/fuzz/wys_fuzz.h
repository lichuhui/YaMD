/* TC-WYS-019: random keys and commands against the M4 editing model
 * (docs/06 §6.5.5). The same engine backs the one-million-operation CTest
 * entry and the fast smoke case in the test suite.
 */
#ifndef YAMD_WYS_FUZZ_H
#define YAMD_WYS_FUZZ_H

#include <stddef.h>
#include <stdint.h>

typedef struct yamd_wys_fuzz_stats {
    size_t iterations;
    size_t text_ops;
    size_t key_ops;
    size_t command_ops;
    size_t command_edits;
    size_t edit_steps;
    size_t undo_cmds;
    size_t redo_cmds;
    size_t undo_steps;
    size_t redo_steps;
    size_t resets;
    size_t i1_checks;
    size_t i3_checks;
    size_t i5_checks;
    size_t i8_checks;
} yamd_wys_fuzz_stats;

/* Runs `iterations` random operations starting from the given seed. Returns 0
 * when every invariant held, 1 otherwise with a replayable report in `err`.
 * `stats` may be NULL; `quiet` suppresses the final summary line. */
int yamd_wys_fuzz_run(size_t iterations, uint64_t seed, yamd_wys_fuzz_stats *stats, char *err,
                      size_t err_cap, int quiet);

#endif /* YAMD_WYS_FUZZ_H */
