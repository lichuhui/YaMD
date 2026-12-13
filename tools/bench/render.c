/* What formula numbering costs at render time (FR-MATH-004, docs/verification/
 * m7-progress.md "渲染耗时").
 *
 *   yamd_render_bench [formulas] [rounds]
 *
 * Builds a document with `formulas` display formulas, each labelled, and one
 * inline formula plus one `\ref` per paragraph; then renders it with numbering
 * off, labelled only, and on, reporting median and P95 of each round.
 *
 * The three modes are measured separately because the cost only exists when
 * numbering is on: a single "render is fast" number without the option set says
 * nothing about what a user with numbering enabled will feel.
 */
#include "core/md.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

int main(int argc, char **argv) {
    int formulas = argc > 1 ? atoi(argv[1]) : 100;
    int rounds = argc > 2 ? atoi(argv[2]) : 30;
    size_t cap = (size_t)formulas * 160 + 64;
    char *text = (char *)malloc(cap);
    size_t len = 0;
    double *samples;
    yamd_md_options options;
    int i, mode;

    if (!text) return 2;
    if (formulas < 1 || rounds < 1) {
        fprintf(stderr, "usage: yamd_render_bench [formulas] [rounds]\n");
        free(text);
        return 2;
    }
    for (i = 0; i < formulas; i++) {
        len += (size_t)snprintf(text + len, cap - len,
                                "paragraph %d with inline $x^%d$ and a reference \\ref{eq:%d}.\n\n"
                                "$$\ny = \\frac{a_%d}{b}\\label{eq:%d}\n$$\n\n",
                                i, i % 9, i, i, i);
    }
    yamd_md_options_typora(&options);
    options.math = 1;

    samples = (double *)malloc(sizeof *samples * (size_t)rounds);
    if (!samples) {
        free(text);
        return 2;
    }

    printf("{\"bytes\":%u,\"formulas\":%d,\"rounds\":%d}\n", (unsigned)len, formulas, rounds);
    for (mode = 0; mode < 3; mode++) {
        yamd_md_document *doc;
        yamd_md_buf html;
        int r;
        options.math_numbering = mode;
        doc = yamd_md_parse(text, len, &options);
        if (!doc) return 1;
        for (r = 0; r < rounds; r++) {
            yamd_md_buf_init(&html);
            {
                double t0 = yamd_clock_system();
                yamd_md_render_html(doc, &html);
                samples[r] = (yamd_clock_system() - t0) * 1000.0;
            }
            yamd_md_buf_free(&html);
        }
        qsort(samples, (size_t)rounds, sizeof *samples, compare_double);
        printf("{\"mode\":%d,\"median_ms\":%.3f,\"p95_ms\":%.3f,\"max_ms\":%.3f}\n", mode,
               samples[rounds / 2], samples[(int)((double)rounds * 0.95)],
               samples[rounds - 1]);
        yamd_md_free(doc);
    }
    free(samples);
    free(text);
    return 0;
}
