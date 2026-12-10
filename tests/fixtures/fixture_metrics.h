/* Recorded text metrics (docs/06 §6.3.2 "度量参考数据"): the widths CUI gave
 * for a fixed set of strings, stored in tests/data/metrics.tsv and compared
 * with a tolerance. A layout case can then assert on geometry without the
 * machine's fonts moving the expected numbers; when a font really changes, one
 * reviewed update to the data file records why.
 */
#ifndef YAMD_TESTS_FIXTURE_METRICS_H
#define YAMD_TESTS_FIXTURE_METRICS_H

#include <stddef.h>

#include <cui/cui.h>

typedef struct yamd_metric_sample {
    char text[128];
    float width;
} yamd_metric_sample;

/* The samples the reference covers. */
#define YAMD_METRIC_COUNT 5
const char *const *yamd_fixture_metric_texts(void);
#define YAMD_METRIC_FONT_SIZE 15.0f

/* Measures `text` with CUI at `size`; the live value. */
float yamd_fixture_metrics_live(cui_ctx *ctx, const char *text, float size);

/* Measures every sample and compares it with the reference file. `out` gets a
 * line per sample. Returns the number of samples outside `tolerance`, or -1
 * when the reference cannot be read. */
int yamd_fixture_metrics_compare(cui_ctx *ctx, const char *reference_path, float tolerance,
                                 char *out, size_t out_cap);

/* Measures every sample and writes a reference file for review. Returns false
 * on a write error. */
int yamd_fixture_metrics_write(cui_ctx *ctx, const char *path);

#endif /* YAMD_TESTS_FIXTURE_METRICS_H */
