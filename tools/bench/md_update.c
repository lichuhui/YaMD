/* Measures the incremental update path on a real Markdown file.
 *
 *   yamd_md_update_bench <file.md> [rounds]
 *
 * It parses once with the GFM options, picks the middle top-level block and
 * performs same-length single-byte replacements there, reporting the median,
 * P95 and maximum update time. This is the reproducible form of the M2
 * AC-M2-3 measurement; it is not part of the benchmark regression gate.
 */
#include "core/md.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

int main(int argc, char **argv) {
    FILE *file;
    long size;
    char *text;
    yamd_md_options options;
    yamd_md_document *doc;
    const yamd_md_node *root;
    const yamd_md_node *block;
    size_t pos, count = 0, i;
    int rounds = 50;
    double *samples;

    if (argc < 2) {
        fprintf(stderr, "usage: yamd_md_update_bench <file.md> [rounds]\n");
        return 2;
    }
    if (argc > 2) rounds = atoi(argv[2]);
    if (rounds < 1 || rounds > 10000) {
        fprintf(stderr, "rounds must be between 1 and 10000\n");
        return 2;
    }
    file = fopen(argv[1], "rb");
    if (!file) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 2;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    text = (char *)malloc((size_t)size + 1);
    samples = (double *)calloc((size_t)rounds, sizeof *samples);
    if (!text || !samples) {
        fclose(file);
        free(text);
        free(samples);
        return 2;
    }
    if (fread(text, 1, (size_t)size, file) != (size_t)size) {
        fclose(file);
        free(text);
        free(samples);
        return 2;
    }
    fclose(file);
    text[size] = '\0';

    yamd_md_options_gfm(&options);
    doc = yamd_md_parse(text, (size_t)size, &options);
    if (!doc) {
        free(text);
        free(samples);
        return 3;
    }
    root = yamd_md_root_const(doc);
    for (block = root->first_child; block; block = block->next) count++;
    block = root->first_child;
    for (i = 0; block && i < count / 2; i++) block = block->next;
    if (!block) {
        yamd_md_free(doc);
        free(text);
        free(samples);
        return 4;
    }
    pos = block->start + 5;
    if (pos >= block->end) pos = block->start;
    if ((size_t)size == 0) pos = 0;

    for (i = 0; i < (size_t)rounds; i++) {
        double t0, ms;
        char old = text[pos];
        text[pos] = old == 'x' ? 'y' : 'x';
        t0 = yamd_clock_system();
        if (!yamd_md_update(doc, text, (size_t)size, pos, pos + 1)) {
            fprintf(stderr, "update failed at round %lu\n", (unsigned long)i);
            yamd_md_free(doc);
            free(text);
            free(samples);
            return 5;
        }
        ms = (yamd_clock_system() - t0) * 1000.0;
        samples[i] = ms;
    }
    qsort(samples, (size_t)rounds, sizeof *samples, cmp_double);
    printf("{\"case\":\"md_update_local\",\"bytes\":%ld,\"rounds\":%d,"
           "\"median_ms\":%.3f,\"p95_ms\":%.3f,\"max_ms\":%.3f}\n",
           size, rounds, samples[rounds / 2], samples[(rounds * 95) / 100],
           samples[rounds - 1]);
    yamd_md_free(doc);
    free(text);
    free(samples);
    return 0;
}
