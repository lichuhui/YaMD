/* Measures the syntax highlighter on the NFR-PERF-021 fixture.
 *
 *   yamd_highlight_bench [rounds]
 *
 * Builds a 5,000-line C code block, highlights the whole text `rounds` times
 * (the first-highlight cost) and then performs a one-line edit at line 100
 * through the incremental session `rounds` times. Prints one JSON object with
 * the median, P95 and maximum for both, the span count, and how many lines the
 * incremental update re-scanned. It reads no clock in the syntax engine itself
 * and is not part of the benchmark regression gate; docs/verification records
 * the numbers from the same source as TC-CODE-005.
 */
#include "core/syntax.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

#define HL_LINES 5000
#define HL_MAX_ROUNDS 200

int main(int argc, char **argv) {
    int rounds = 20;
    const yamd_syntax_definition *def;
    char *code, *edited;
    size_t cap = HL_LINES * 32 + 64;
    size_t len = 0, line100 = 0;
    int i, rc = 0;
    double full[HL_MAX_ROUNDS], inc[HL_MAX_ROUNDS];
    yamd_syntax_session *session;
    int rescanned = -1, spans = 0;

    if (argc > 1) rounds = atoi(argv[1]);
    if (rounds < 1 || rounds > HL_MAX_ROUNDS) {
        fprintf(stderr, "rounds must be between 1 and %d\n", HL_MAX_ROUNDS);
        return 2;
    }
    def = yamd_syntax_lookup("c", 1);
    code = (char *)malloc(cap);
    edited = (char *)malloc(cap + 16);
    if (!def || !code || !edited) {
        free(code);
        free(edited);
        return 2;
    }
    for (i = 0; i < HL_LINES; i++) {
        if (i == 100) line100 = len;
        len += (size_t)snprintf(code + len, cap - len, "int v%d = %d;\n", i, i);
    }
    /* A same-length edit on line 100: `int` -> `long` is not the same length,
     * so swap the value's first digit instead; the line's token count and end
     * state are unchanged. */
    memcpy(edited, code, len + 1);
    edited[line100 + 11] = edited[line100 + 11] == '0' ? '1' : '0';

    for (i = 0; i < rounds; i++) {
        yamd_syntax_tokens tokens;
        double t0;
        yamd_syntax_tokens_init(&tokens);
        t0 = yamd_clock_system();
        if (yamd_syntax_highlight(def, code, len, &tokens) != 0) {
            yamd_syntax_tokens_free(&tokens);
            rc = 3;
            break;
        }
        full[i] = (yamd_clock_system() - t0) * 1000.0;
        spans = tokens.count;
        yamd_syntax_tokens_free(&tokens);
    }
    if (rc == 0) {
        session = yamd_syntax_session_new(def);
        if (!session || yamd_syntax_session_set_text(session, code, len) != 0) {
            rc = 4;
        } else {
            for (i = 0; i < rounds; i++) {
                double t0;
                char save = edited[line100 + 11];
                edited[line100 + 11] = (char)(save == '0' ? '1' : '0');
                t0 = yamd_clock_system();
                if (yamd_syntax_session_update(session, edited, len, 100, &rescanned) != 0) {
                    rc = 5;
                    break;
                }
                inc[i] = (yamd_clock_system() - t0) * 1000.0;
                edited[line100 + 11] = save;
                if (yamd_syntax_session_update(session, code, len, 100, &rescanned) != 0) {
                    rc = 5;
                    break;
                }
            }
        }
        yamd_syntax_session_free(session);
    }
    if (rc == 0) {
        qsort(full, (size_t)rounds, sizeof full[0], cmp_double);
        qsort(inc, (size_t)rounds, sizeof inc[0], cmp_double);
        printf("{\"case\":\"syntax_highlight_5000\",\"lines\":%d,\"bytes\":%zu,\"rounds\":%d,"
               "\"spans\":%d,\"full_median_ms\":%.3f,\"full_p95_ms\":%.3f,\"full_max_ms\":%.3f,"
               "\"inc_median_ms\":%.4f,\"inc_p95_ms\":%.4f,\"inc_max_ms\":%.4f,"
               "\"inc_rescanned_lines\":%d}\n",
               HL_LINES, len, rounds, spans, full[rounds / 2], full[(rounds * 95) / 100],
               full[rounds - 1], inc[rounds / 2], inc[(rounds * 95) / 100], inc[rounds - 1],
               rescanned);
    }
    free(code);
    free(edited);
    return rc;
}
