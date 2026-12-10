#include "fixture_metrics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The sample texts: Latin words, a digit run (tabular in the code font), a
 * Chinese phrase, mixed text, and the emphasis example from docs/06 §6.2.3. */
static const char *const k_texts[YAMD_METRIC_COUNT] = {
    "Hello",
    "0123456789",
    "\xe4\xbd\xa0\xe5\xa5\xbd",
    "Hello \xe4\xbd\xa0\xe5\xa5\xbd",
    "\xe5\x89\x8d\xe9\x9d\xa2**\xe7\xb2\x97\xe4\xbd\x93**\xe5\x90\x8e\xe9\x9d\xa2"
};

const char *const *yamd_fixture_metric_texts(void) { return k_texts; }

float yamd_fixture_metrics_live(cui_ctx *ctx, const char *text, float size) {
    return cui_measure_text(ctx, CUI_FONT_BODY, size, text, (int)strlen(text)).width;
}

int yamd_fixture_metrics_write(cui_ctx *ctx, const char *path) {
    FILE *f = fopen(path, "wb");
    int i;
    if (!f) return 0;
    fputs("# YaMD measured text widths: text<TAB>width at 15 pt, CUI built-in body font.\n", f);
    fputs("# Reviewed by hand when written; a change here is a deliberate change.\n", f);
    for (i = 0; i < YAMD_METRIC_COUNT; i++)
        fprintf(f, "%s\t%.3f\n", k_texts[i], yamd_fixture_metrics_live(ctx, k_texts[i], YAMD_METRIC_FONT_SIZE));
    fclose(f);
    return 1;
}

int yamd_fixture_metrics_compare(cui_ctx *ctx, const char *reference_path, float tolerance,
                                 char *out, size_t out_cap) {
    FILE *f = fopen(reference_path, "rb");
    char line[512];
    int bad = 0, found = 0;
    size_t used = 0;

    if (out && out_cap) out[0] = '\0';
    if (!f) return -1;

    while (fgets(line, (int)sizeof line, f)) {
        const char *text = line;   /* the field before the tab, in place */
        const char *tab;
        float expected, live, diff;
        size_t text_len;
        int i;
        if (line[0] == '#' || line[0] == '\n') continue;
        tab = strchr(line, '\t');
        if (!tab) continue;
        text_len = (size_t)(tab - line);
        expected = (float)atof(tab + 1);
        /* The sample is matched by its length and bytes rather than copied into
         * a smaller buffer: copying was truncation the compiler could prove,
         * and a silently shortened name would never match. */
        live = 0.0f;
        for (i = 0; i < YAMD_METRIC_COUNT; i++) {
            if (strlen(k_texts[i]) == text_len && memcmp(k_texts[i], text, text_len) == 0) {
                live = yamd_fixture_metrics_live(ctx, k_texts[i], YAMD_METRIC_FONT_SIZE);
                break;
            }
        }
        if (i == YAMD_METRIC_COUNT) continue;
        found++;
        diff = live - expected;
        if (diff < 0) diff = -diff;
        if (out && out_cap && used < out_cap) {
            int n = snprintf(out + used, out_cap - used, "%s%.*s expected %.2f, got %.2f",
                             used ? "; " : "", (int)text_len, text, expected, live);
            if (n > 0 && (size_t)n < out_cap - used) used += (size_t)n;
        }
        if (diff > tolerance) bad++;
    }
    fclose(f);
    if (found == 0) return -1;
    return bad;
}
