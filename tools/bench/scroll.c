/* What one scrolling frame costs (docs/06 TC-LAY-013, docs/05 NFR-PERF-017).
 *
 *   yamd_scroll_bench <file.md> [frames] [width] [height] [--raster] [--split]
 *
 * The measurement is the frame the user gets, not one layer of it: the wheel
 * event goes through the adapter's queue, the application's route hands it to
 * the reading view, the shell builds the frame and the view paints the
 * document. `--raster` adds the software renderer, which is what a headless
 * process has instead of a GPU: without it the number is "the frame up to the
 * picture", with it the number is "the frame down to pixels". `--split` times
 * the index on its own and paints without moving, so "slow because the document
 * is being measured" and "slow because it is being drawn" are different numbers.
 *
 * The counts beside the frame times are there because a frame time alone says
 * nothing about what was drawn: `blocks` is the document, `laid` the blocks that
 * hold a box, `visited` the ones the frame asked about. A P99 taken while the
 * document was not moving, or one taken on a frame that asked 118,000 blocks
 * whether they had a box, would be small in one case and large in the other for
 * reasons that have nothing to do with drawing.
 */
#include "shell/app.h"
#include "shell/ui_cui.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

/* The sample at `fraction` of the sorted array, nearest rank. */
static double percentile(const double *sorted, int n, double fraction) {
    int index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return sorted[index];
}

int main(int argc, char **argv) {
    const char *path = NULL;
    int frames = 300, width = 1080, height = 720, raster = 0, split = 0;
    int i, arg = 1;
    yamd_app app;
    yamd_ui *ui;
    double *samples;
    unsigned char *pixels = NULL;
    double first_ms, raster_total = 0.0, scroll_total = 0.0, open_ms = 0.0;

    if (argc < 2) {
        fprintf(stderr, "usage: yamd_scroll_bench <file.md> [frames] [width] [height] "
                        "[--raster] [--split]\n");
        return 2;
    }
    path = argv[arg++];
    if (arg < argc && argv[arg][0] != '-') frames = atoi(argv[arg++]);
    if (arg < argc && argv[arg][0] != '-') width = atoi(argv[arg++]);
    if (arg < argc && argv[arg][0] != '-') height = atoi(argv[arg++]);
    if (arg < argc && strcmp(argv[arg], "--raster") == 0) raster = 1;
    if (arg < argc && strcmp(argv[arg], "--split") == 0) split = 1;
    if (frames < 1 || width < 100 || height < 100) {
        fprintf(stderr, "yamd_scroll_bench: frames >= 1 and a window of at least 100x100\n");
        return 2;
    }

    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* no session/recovery writes in this bench */
    {
        double open_start = yamd_clock_system();
        if (!yamd_app_start(&app, path)) {
            fprintf(stderr, "yamd_scroll_bench: %s\n", app.message);
            yamd_app_free(&app);
            return 1;
        }
        open_ms = (yamd_clock_system() - open_start) * 1000.0;
    }
    (void)yamd_app_command(&app, YAMD_CMD_SOURCE_MODE);

    ui = yamd_ui_create(width, height, 1.0f);
    if (!ui) {
        fprintf(stderr, "yamd_scroll_bench: no context\n");
        yamd_app_free(&app);
        return 1;
    }

    /* The first frame is the one that parses the index together with the
     * paint, so it is reported on its own: it is the open cost, not the scroll
     * cost (TC-LAY-014 measures that one). */
    {
        double t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        first_ms = (yamd_clock_system() - t0) * 1000.0;
    }

    samples = (double *)malloc(sizeof *samples * (size_t)frames);
    if (!samples) {
        yamd_ui_destroy(ui);
        yamd_app_free(&app);
        return 1;
    }
    if (raster) {
        pixels = (unsigned char *)malloc((size_t)width * (size_t)height * 4u);
        if (!pixels) {
            free(samples);
            yamd_ui_destroy(ui);
            yamd_app_free(&app);
            return 1;
        }
    }

    for (i = 0; i < frames; i++) {
        double t0;
        if (split) {
            /* Time the index on its own: a frame that is slow because the
             * document is being measured and a frame that is slow because it is
             * being drawn are two different bugs. */
            double s0 = yamd_clock_system();
            (void)yamd_doc_view_scroll_by(&app.shell.view, 76.8);
            scroll_total += (yamd_clock_system() - s0) * 1000.0;
        }
        /* One notch down per frame: the event is dispatched inside the frame it
         * was queued before, so frame i paints the offset frame i-1 asked for -
         * the same one-frame latency the window has. */
        if (!split) yamd_ui_push_scroll(ui, (float)width * 0.5f, (float)height * 0.5f, 0.0f, -1.0f);
        t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        if (pixels) {
            double t1 = yamd_clock_system();
            yamd_ui_render(ui, pixels, width, height);
            raster_total += (yamd_clock_system() - t1) * 1000.0;
        }
        samples[i] = (yamd_clock_system() - t0) * 1000.0;
    }

    {
        int dropped = 0;
        double sum = 0.0;
        for (i = 0; i < frames; i++) {
            sum += samples[i];
            if (samples[i] > 16.7) dropped++;
        }
        qsort(samples, (size_t)frames, sizeof *samples, compare_double);
        printf("{\"frames\":%d,\"window\":\"%dx%d\",\"raster\":%d,\"bytes\":%u,",
               frames, width, height, raster, (unsigned)app.doc.len);
        printf("\"open_ms\":%.3f,\"first_frame_ms\":%.3f,\"median_ms\":%.3f,\"mean_ms\":%.3f,"
               "\"p95_ms\":%.3f,\"p99_ms\":%.3f,\"max_ms\":%.3f,\"dropped\":%d,",
               open_ms, first_ms, percentile(samples, frames, 0.50), sum / (double)frames,
               percentile(samples, frames, 0.95), percentile(samples, frames, 0.99),
               samples[frames - 1], dropped);
        printf("\"parse_ms\":%.3f,\"index_ms\":%.3f,",
               yamd_doc_view_parse_ms(&app.shell.view), yamd_doc_view_index_ms(&app.shell.view));
        printf("\"blocks\":%d,\"laid\":%d,\"visited\":%d,\"scroll_end\":%.1f,",
               yamd_doc_view_block_count(&app.shell.view),
               yamd_doc_view_laid_count(&app.shell.view),
               yamd_doc_view_visited(&app.shell.view), yamd_doc_view_scroll_y(&app.shell.view));
        printf("\"raster_mean_ms\":%.3f,\"scroll_mean_ms\":%.3f}\n",
               raster ? raster_total / (double)frames : 0.0,
               split ? scroll_total / (double)frames : 0.0);
    }
    if (app.shell.view.frames <= 0)
        fprintf(stderr, "yamd_scroll_bench: no frame was painted\n");

    free(pixels);
    free(samples);
    /* The application first: the reading view holds a picture in the context,
     * and CUI textures do not outlive it (the same order main.c uses). */
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    return 0;
}
