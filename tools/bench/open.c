/* What opening a document costs (docs/06 TC-LAY-014, docs/05 NFR-PERF-005..007).
 *
 *   yamd_open_bench <file.md> [repeats] [width] [height]
 *
 * Four numbers, because the whole is not actionable on its own:
 *
 *   open_ms        file read, encoding check, the document's copy of the bytes
 *   parse_ms       the Markdown tree
 *   index_ms       the lazy height index and the first screen's boxes
 *   first_frame_ms the frame that paints the first screen (parse, index, paint)
 *
 * `ready_ms` is open + first frame + a jump to the end and back: with block-lazy
 * layout there is no later moment when "the whole document is ready", because
 * each screen after the first is laid out when it is asked for. A jump to the
 * end is the most expensive thing a reader can ask for, so its cost is the
 * honest bound on what is left after the first screen.
 *
 * Opens are repeated and the *minimum* is reported beside the median: an open
 * happens once, so the number that describes the code is the best one the
 * machine managed, and a busy machine only ever adds time. Both are printed so
 * the gap between them - the noise - is visible rather than hidden.
 */
#include "shell/app.h"
#include "shell/ui_cui.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct sample {
    double open_ms;
    double parse_ms;
    double index_ms;
    double first_ms;
    double ready_ms;
} sample;

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static double pick(double *values, int n, double fraction) {
    int index;
    qsort(values, (size_t)n, sizeof *values, compare_double);
    index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return values[index];
}

static int run_once(const char *path, int width, int height, sample *out) {
    yamd_app app;
    yamd_ui *ui;
    double t0;

    memset(out, 0, sizeof *out);
    t0 = yamd_clock_system();
    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* no session/recovery writes in this bench */
    if (!yamd_app_start(&app, path)) {
        fprintf(stderr, "yamd_open_bench: %s\n", app.message);
        yamd_app_free(&app);
        return 0;
    }
    out->open_ms = (yamd_clock_system() - t0) * 1000.0;

    /* The view the window opens on (TC-VIEW-002 pins that it is the rendered
     * one). No mode command: what is measured is what a reader gets on open. */
    ui = yamd_ui_create(width, height, 1.0f);
    if (!ui) {
        yamd_app_free(&app);
        return 0;
    }

    t0 = yamd_clock_system();
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    out->first_ms = (yamd_clock_system() - t0) * 1000.0;
    out->parse_ms = yamd_doc_view_parse_ms(&app.shell.view);
    out->index_ms = yamd_doc_view_index_ms(&app.shell.view);

    /* The most expensive thing a reader can ask for, twice: the first jump to
     * the end measures a new screen, which makes the document taller, so the
     * second one is the one that actually lands at the bottom (the same reason
     * TC-VIEW-001 jumps twice). */
    {
        double before = yamd_clock_system();
        (void)yamd_doc_view_scroll_to(&app.shell.view, 1e12);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        (void)yamd_doc_view_scroll_to(&app.shell.view, 1e12);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        out->ready_ms = out->open_ms + out->first_ms + (yamd_clock_system() - before) * 1000.0;
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    return 1;
}

int main(int argc, char **argv) {
    const char *path;
    int repeats = 3, width = 1080, height = 720;
    int i, arg = 1;
    sample *runs;
    double open_v[64], parse_v[64], index_v[64], first_v[64], ready_v[64];
    int n = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: yamd_open_bench <file.md> [repeats] [width] [height]\n");
        return 2;
    }
    path = argv[arg++];
    if (arg < argc && argv[arg][0] != '-') repeats = atoi(argv[arg++]);
    if (arg < argc && argv[arg][0] != '-') width = atoi(argv[arg++]);
    if (arg < argc && argv[arg][0] != '-') height = atoi(argv[arg++]);
    if (repeats < 1 || repeats > 64 || width < 100 || height < 100) {
        fprintf(stderr, "yamd_open_bench: repeats 1..64, window at least 100x100\n");
        return 2;
    }

    runs = (sample *)calloc((size_t)repeats, sizeof *runs);
    if (!runs) return 1;
    for (i = 0; i < repeats; i++) {
        if (!run_once(path, width, height, &runs[i])) {
            free(runs);
            return 1;
        }
        open_v[n] = runs[i].open_ms;
        parse_v[n] = runs[i].parse_ms;
        index_v[n] = runs[i].index_ms;
        first_v[n] = runs[i].first_ms;
        ready_v[n] = runs[i].ready_ms;
        n++;
    }

    printf("{\"runs\":%d,\"window\":\"%dx%d\",", n, width, height);
    printf("\"open_min_ms\":%.3f,\"open_median_ms\":%.3f,", pick(open_v, n, 0.0),
           pick(open_v, n, 0.5));
    printf("\"parse_min_ms\":%.3f,\"parse_median_ms\":%.3f,", pick(parse_v, n, 0.0),
           pick(parse_v, n, 0.5));
    printf("\"index_min_ms\":%.3f,\"index_median_ms\":%.3f,", pick(index_v, n, 0.0),
           pick(index_v, n, 0.5));
    printf("\"first_frame_min_ms\":%.3f,\"first_frame_median_ms\":%.3f,", pick(first_v, n, 0.0),
           pick(first_v, n, 0.5));
    printf("\"ready_min_ms\":%.3f,\"ready_median_ms\":%.3f}\n", pick(ready_v, n, 0.0),
           pick(ready_v, n, 0.5));
    free(runs);
    return 0;
}
