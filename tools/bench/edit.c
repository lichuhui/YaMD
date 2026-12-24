/* What one editing frame costs on a large document (docs/06 TC-WYS-018,
 * docs/05 NFR-PERF-011/014).
 *
 *   yamd_edit_bench <file.md> [keys] [--source]
 *
 * Each iteration drives one key through the same path a window uses: the
 * event is queued in the adapter, the frame is built, the route edits the
 * document (or moves the caret), and the frame is committed. The mix alternates
 * ASCII typing, Backspace, and left/right caret movement around a fixed point
 * in the middle of the document: every eight keys insert and delete two
 * characters one position apart and return the caret, so the document and the
 * caret end where they started while the editing path is exercised.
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

static double percentile(const double *sorted, int n, double fraction) {
    int index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return sorted[index];
}

int main(int argc, char **argv) {
    const char *path = NULL;
    int keys = 10000, source = 0;
    yamd_app app;
    yamd_ui *ui;
    double *samples;
    int i;
    size_t mid = 0;

    if (argc < 2) {
        fprintf(stderr, "usage: yamd_edit_bench <file.md> [keys] [--source]\n");
        return 2;
    }
    path = argv[1];
    if (argc > 2 && argv[2][0] != '-') keys = atoi(argv[2]);
    for (i = 2; i < argc; i++)
        if (strcmp(argv[i], "--source") == 0) source = 1;
    if (keys < 1) {
        fprintf(stderr, "yamd_edit_bench: keys >= 1\n");
        return 2;
    }

    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* no session/recovery writes in this bench */
    if (!yamd_app_start(&app, path)) {
        fprintf(stderr, "yamd_edit_bench: %s\n", app.message);
        yamd_app_free(&app);
        return 1;
    }
    if (source) app.shell.render = 0;
    ui = yamd_ui_create(1080, 720, 1.0f);
    if (!ui) {
        yamd_app_free(&app);
        return 1;
    }
    {
        double t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        fprintf(stderr, "open frame %.1f ms, blocks %d, edit point %u\n",
                (yamd_clock_system() - t0) * 1000.0,
                yamd_doc_view_block_count(&app.shell.view),
                (unsigned)mid);
    }
    /* A space near the middle of the document (inside a line, not on a blank
     * separator), and scroll the view there so the caret is on screen for the
     * rendered path. */
    {
        const char *base = yamd_doc_text(&app.doc);
        mid = app.doc.len / 2;
        while (mid < app.doc.len && base[mid] != ' ') mid++;
        if (mid >= app.doc.len) mid = app.doc.len / 2;
    }
    app.doc.caret = app.doc.anchor = mid;
    if (!source) {
        double total = yamd_doc_view_total_height(&app.shell.view);
        yamd_doc_view_scroll_to(&app.shell.view,
                                total * (double)mid / (double)(app.doc.len ? app.doc.len : 1));
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        {
            double x = 0.0, y = 0.0, h = 0.0;
            if (yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h) == 0)
                yamd_doc_view_scroll_to(&app.shell.view, y - 200.0 > 0 ? y - 200.0 : 0.0);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
        }
    }

    samples = (double *)malloc(sizeof *samples * (size_t)keys);
    if (!samples) {
        yamd_ui_destroy(ui);
        yamd_app_free(&app);
        return 1;
    }
    for (i = 0; i < keys; i++) {
        double t0;
        switch (i % 8) {
        case 0: yamd_ui_push_text(ui, "a"); break;
        case 1: yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0); break;
        case 2: yamd_ui_push_key(ui, YAMD_UI_KEY_RIGHT, 0, 0, 0); break;
        case 3: yamd_ui_push_text(ui, "b"); break;
        case 4: yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0); break;
        case 5: yamd_ui_push_key(ui, YAMD_UI_KEY_LEFT, 0, 0, 0); break;
        case 6: yamd_ui_push_key(ui, YAMD_UI_KEY_RIGHT, 0, 0, 0); break;
        default: yamd_ui_push_key(ui, YAMD_UI_KEY_LEFT, 0, 0, 0); break;
        }
        t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        {
            double t1 = yamd_clock_system();
            (void)yamd_app_frame(&app, ui);
            double t2 = yamd_clock_system();
            yamd_ui_end(ui);
            samples[i] = (yamd_clock_system() - t0) * 1000.0;
            if (getenv("YAMD_EDIT_VERBOSE") && samples[i] > 8.0)
                fprintf(stderr, "slow %d: %.2f (frame %.2f end %.2f) len=%u caret=%u\n",
                        i, samples[i], (t2 - t1) * 1000.0,
                        (yamd_clock_system() - t2) * 1000.0, (unsigned)app.doc.len,
                        (unsigned)app.doc.caret);
        }
    }
    {
        double sum = 0.0, p50, p99, p999;
        int over8 = 0;
        for (i = 0; i < keys; i++) {
            sum += samples[i];
            if (samples[i] > 8.0) over8++;
        }
        qsort(samples, (size_t)keys, sizeof *samples, compare_double);
        p50 = percentile(samples, keys, 0.50);
        p99 = percentile(samples, keys, 0.99);
        p999 = percentile(samples, keys, 0.999);
        printf("{\"keys\":%d,\"source\":%d,\"len\":%u,\"median_ms\":%.3f,\"mean_ms\":%.3f,"
               "\"p99_ms\":%.3f,\"p999_ms\":%.3f,\"max_ms\":%.3f,\"over8\":%d,"
               "\"parse_ms\":%.3f,\"index_ms\":%.3f,\"blocks\":%d,\"laid\":%d}\n",
               keys, source, (unsigned)app.doc.len, p50, sum / (double)keys, p99, p999,
               samples[keys - 1], over8, yamd_doc_view_parse_ms(&app.shell.view),
               yamd_doc_view_index_ms(&app.shell.view), yamd_doc_view_block_count(&app.shell.view),
               yamd_doc_view_laid_count(&app.shell.view));
    }
    free(samples);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    return 0;
}
