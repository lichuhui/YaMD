/* The benchmark program (docs/05 §5.2.4): runs the pure computational paths
 * with no window, prints one JSON object, and applies the regression gate when
 * a baseline is given.
 *
 *   yamd_bench --write-baseline bench.tsv
 *   yamd_bench --baseline bench.tsv --max-regression 25
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/doc.h"
#include "core/text_util.h"
#include "core/utf8.h"
#include "gate.h"
#include "support/clock.h"

#define MAX_CASES 32

static yamd_bench_result g_cases[MAX_CASES];
static int g_case_count;

static void record(const char *name, double microseconds) {
    if (g_case_count >= MAX_CASES) return;
    g_cases[g_case_count].name = name;
    g_cases[g_case_count].microseconds = microseconds;
    g_case_count++;
}

typedef void (*bench_fn)(void *user);

/* Runs `fn` `iterations` times in each of `rounds` rounds and records the
 * median microseconds per iteration, divided by `scale` when one call does
 * several operations (TC-TXT-012 batches 100 lookups). */
static void run_case_scaled(const char *name, bench_fn fn, void *user, int rounds, int iterations,
                            double scale) {
    double samples[16];
    int r;
    if (rounds > 16) rounds = 16;
    for (r = 0; r < rounds; r++) {
        double t0 = yamd_clock_system();
        int i;
        for (i = 0; i < iterations; i++) fn(user);
        samples[r] = (yamd_clock_system() - t0) * 1e6 / (double)iterations / scale;
    }
    for (r = 1; r < rounds; r++) {
        double v = samples[r];
        int j = r - 1;
        while (j >= 0 && samples[j] > v) { samples[j + 1] = samples[j]; j--; }
        samples[j + 1] = v;
    }
    record(name, samples[rounds / 2]);
}

static void run_case(const char *name, bench_fn fn, void *user, int rounds, int iterations) {
    run_case_scaled(name, fn, user, rounds, iterations, 1.0);
}

/* ---- the cases ---- */

typedef struct bench_input {
    char *text;
    size_t len;
    yamd_doc doc;
    uint64_t rng;
    unsigned edits;
    volatile int sink;
} bench_input;

static void case_utf8_valid(void *user) {
    bench_input *in = (bench_input *)user;
    volatile int ok = yamd_utf8_valid(in->text, in->len);
    (void)ok;
}

static void case_line_count(void *user) {
    bench_input *in = (bench_input *)user;
    volatile int n = yamd_text_line_count(in->text, in->len);
    (void)n;
}

/* TC-TXT-011: one random one-byte replacement through the public edit path.
 * Ten thousand of these make one round; the text is reset at the end so the
 * next round starts from the same 1 MB document. */
static void case_random_edit(void *user) {
    bench_input *in = (bench_input *)user;
    uint64_t x = in->rng;
    size_t pos;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    in->rng = x;
    if (in->doc.len == 0) return;
    pos = (size_t)((x * 0x2545F4914F6CDD1Dull) % (uint64_t)in->doc.len);
    (void)yamd_doc_replace(&in->doc, pos, pos + 1, "x", 1);
    if (++in->edits == 10000u) {
        yamd_doc_set_text(&in->doc, in->text, in->len);
        in->edits = 0;
    }
}

/* TC-TXT-012: one random offset-to-line/column lookup in a 10 MB document.
 * The line index is built once before the timed rounds. */
static void case_line_lookup(void *user) {
    enum { LOOKUPS_PER_CALL = 100 };
    bench_input *in = (bench_input *)user;
    int line = 0, col = 0;
    int k;
    for (k = 0; k < LOOKUPS_PER_CALL; k++) {
        uint64_t x = in->rng;
        size_t offset;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        in->rng = x;
        offset = (size_t)((x * 0x2545F4914F6CDD1Dull) % (uint64_t)in->len);
        yamd_doc_line_col(&in->doc, offset, &line, &col);
    }
    in->sink = line + col;
}

static void case_insert(void *user) {
    bench_input *in = (bench_input *)user;
    (void)yamd_doc_insert(&in->doc, "x", 1);
    if (in->doc.len > in->len * 2) yamd_doc_set_text(&in->doc, in->text, in->len);
}

static void case_measure_prefix(void *user) {
    bench_input *in = (bench_input *)user;
    volatile int n = (int)yamd_utf8_count(in->text, in->len < 200 ? in->len : 200);
    (void)n;
}

static bench_input *make_input(size_t size) {
    bench_input *in = (bench_input *)calloc(1, sizeof *in);
    size_t i;
    if (!in) return NULL;
    in->text = (char *)malloc(size + 17);
    if (!in->text) { free(in); return NULL; }
    for (i = 0; i + 16 <= size; i += 16) memcpy(in->text + i, "line of text abc\n", 16);
    in->text[i] = '\0';
    in->len = i;
    yamd_doc_init(&in->doc);
    yamd_doc_set_text(&in->doc, in->text, in->len);
    in->rng = 0x9E3779B97F4A7C15ull;
    return in;
}

/* A 10 MB document with real line breaks: the other inputs use a fixed
 * 16-byte copy that omits the newline, which is fine for byte scans but not
 * for a line index. */
static bench_input *make_line_input(size_t size) {
    static const char k_line[] = "line of text abc\n";
    const size_t line_len = sizeof k_line - 1;   /* 17, including the newline */
    bench_input *in = (bench_input *)calloc(1, sizeof *in);
    size_t i;
    if (!in) return NULL;
    in->text = (char *)malloc(size + line_len);
    if (!in->text) { free(in); return NULL; }
    for (i = 0; i + line_len <= size; i += line_len) memcpy(in->text + i, k_line, line_len);
    in->text[i] = '\0';
    in->len = i;
    yamd_doc_init(&in->doc);
    if (!yamd_doc_set_text(&in->doc, in->text, in->len)) {
        yamd_doc_free(&in->doc);
        free(in->text);
        free(in);
        return NULL;
    }
    in->rng = 0x9E3779B97F4A7C15ull;
    return in;
}

static void free_input(bench_input *in) {
    if (!in) return;
    yamd_doc_free(&in->doc);
    free(in->text);
    free(in);
}

int main(int argc, char **argv) {
    const char *baseline = NULL, *write_baseline = NULL;
    double max_regression = 25.0;
    bench_input *small, *medium, *large;
    yamd_gate_line lines[MAX_CASES];
    int i, bad;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--baseline") == 0 && i + 1 < argc) baseline = argv[++i];
        else if (strcmp(argv[i], "--write-baseline") == 0 && i + 1 < argc) write_baseline = argv[++i];
        else if (strcmp(argv[i], "--max-regression") == 0 && i + 1 < argc) max_regression = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: yamd_bench [--baseline file] [--write-baseline file] "
                            "[--max-regression percent]\n");
            return 2;
        }
    }

    small = make_input(10 * 1024);
    medium = make_input(1024 * 1024);
    large = make_line_input(10u * 1024u * 1024u);
    if (!small || !medium || !large) {
        fprintf(stderr, "yamd_bench: out of memory\n");
        free_input(small);
        free_input(medium);
        free_input(large);
        return 1;
    }
    /* Building the index is the one-time cost; every timed lookup is query
     * only, as TC-TXT-012 specifies. */
    (void)yamd_doc_line_count(&large->doc);

    run_case("utf8_valid_10k", case_utf8_valid, small, 5, 50);
    run_case("utf8_valid_1m", case_utf8_valid, medium, 5, 5);
    run_case("line_count_10k", case_line_count, small, 5, 200);
    run_case("line_count_1m", case_line_count, medium, 5, 20);
    run_case_scaled("line_lookup_10m", case_line_lookup, large, 5, 1000, 100.0);
    run_case("edit_random_1m", case_random_edit, medium, 5, 10000);
    run_case("insert_1m", case_insert, medium, 5, 300);
    run_case("utf8_count_200", case_measure_prefix, medium, 5, 2000);

    free_input(small);
    free_input(medium);
    free_input(large);

    if (write_baseline) {
        FILE *f = fopen(write_baseline, "wb");
        if (!f) {
            fprintf(stderr, "yamd_bench: cannot write %s\n", write_baseline);
            return 1;
        }
        fputs("# yamd_bench baseline: case<TAB>microseconds per iteration (median of 5 rounds)\n", f);
        for (i = 0; i < g_case_count; i++)
            fprintf(f, "%s\t%.4f\n", g_cases[i].name, g_cases[i].microseconds);
        fclose(f);
    }

    bad = baseline ? yamd_gate_compare(baseline, g_cases, g_case_count, max_regression, lines, MAX_CASES) : 0;

    printf("{\"cases\":[\n");
    for (i = 0; i < g_case_count; i++) {
        printf("  {\"name\":\"%s\",\"us\":%.4f", g_cases[i].name, g_cases[i].microseconds);
        if (baseline && lines[i].verdict != YAMD_GATE_NO_BASELINE) {
            printf(",\"baseline_us\":%.4f,\"change_percent\":%.2f,\"verdict\":\"%s\"",
                   lines[i].baseline_us, lines[i].change_percent,
                   lines[i].verdict == YAMD_GATE_OK ? "ok" :
                   lines[i].verdict == YAMD_GATE_REGRESSED ? "regressed" : "missing");
        }
        printf("}%s\n", i + 1 < g_case_count ? "," : "");
    }
    printf("]}\n");

    if (baseline && bad > 0) {
        for (i = 0; i < g_case_count; i++) {
            if (lines[i].verdict == YAMD_GATE_REGRESSED)
                fprintf(stderr, "yamd_bench: %s is %.1f%% slower than its baseline (limit %.1f%%)\n",
                        lines[i].name, lines[i].change_percent, max_regression);
            else if (lines[i].verdict == YAMD_GATE_MISSING)
                fprintf(stderr, "yamd_bench: %s has no baseline value\n", lines[i].name);
        }
        if (lines[0].verdict == YAMD_GATE_NO_BASELINE)
            fprintf(stderr, "yamd_bench: cannot read the baseline %s\n", baseline);
        return 1;
    }
    return 0;
}
