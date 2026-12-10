/* The benchmark gate (docs/05 §5.11, docs/06 §6.7): a case more than 25%
 * slower than its baseline fails the build. The rule lives here, in one
 * function, so the program and its own test agree on what "regressed" means.
 */
#ifndef YAMD_BENCH_GATE_H
#define YAMD_BENCH_GATE_H

#include <stddef.h>

typedef struct yamd_bench_result {
    const char *name;
    double microseconds;
} yamd_bench_result;

typedef enum yamd_gate_verdict {
    YAMD_GATE_OK = 0,
    YAMD_GATE_REGRESSED,     /* slower than the baseline by more than the limit */
    YAMD_GATE_MISSING,       /* no baseline value for this case */
    YAMD_GATE_NO_BASELINE    /* the baseline file could not be read */
} yamd_gate_verdict;

typedef struct yamd_gate_line {
    const char *name;
    yamd_gate_verdict verdict;
    double baseline_us;
    double change_percent;
} yamd_gate_line;

/* Compares each result with the baseline file. Writes one line per result to
 * `lines` (at most `cap`) and returns how many are not YAMD_GATE_OK. */
int yamd_gate_compare(const char *baseline_path, const yamd_bench_result *results, int count,
                      double max_regression_percent, yamd_gate_line *lines, int cap);

/* Reads one case's baseline value; returns a negative number when absent. */
double yamd_gate_baseline(const char *baseline_path, const char *name);

#endif /* YAMD_BENCH_GATE_H */
