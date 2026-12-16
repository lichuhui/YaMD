/* Saving a D-L document (docs/05 NFR-PERF-033): UI-thread occupation and
 * total time from the Save command to the payload on disk with flush.
 *
 *   yamd_save_bench [size_mb] [runs]
 *
 * Builds a document of `size_mb` (> 64 KB, so the background path runs),
 * makes it modified and runs Save `runs` times, printing each run's UI time
 * (command call: external check + encode + submit) and total time (until the
 * worker's flush/replace is complete and the result applied).
 */
#include "shell/app.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

int main(int argc, char **argv) {
    size_t mb = 10, size, i;
    int runs = 5, j;
    char *big;
    yamd_app app;
    double ui[20], total[20];
    const char *path = "./yamd_save_bench.tmp.md";

    if (argc > 1) {
        int v = atoi(argv[1]);
        if (v > 0) mb = (size_t)v;
    }
    if (argc > 2) {
        int v = atoi(argv[2]);
        if (v > 0 && v <= 20) runs = v;
    }
    size = mb * 1024u * 1024u;
    big = (char *)malloc(size + 1);
    if (!big) return 1;
    for (i = 0; i < size; i++) big[i] = (i % 71 == 70) ? '\n' : (char)('a' + (int)(i % 26));
    big[size] = '\0';

    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* no session/recovery writes in this bench */
    if (!yamd_app_start(&app, NULL)) {
        free(big);
        return 1;
    }
    if (!yamd_doc_set_text(&app.doc, big, size) || !yamd_doc_set_path(&app.doc, path)) {
        free(big);
        return 1;
    }
    free(big);

    for (j = 0; j < runs; j++) {
        double t0, t1, t2;
        app.doc.modified = 1;
        t0 = yamd_clock_system();
        if (!yamd_app_command(&app, YAMD_CMD_SAVE)) {
            fprintf(stderr, "yamd_save_bench: save command failed: %s\n", app.message);
            yamd_app_free(&app);
            return 1;
        }
        t1 = yamd_clock_system();
        if (!yamd_app_flush_save_writes(&app)) {
            fprintf(stderr, "yamd_save_bench: save failed: %s\n", app.message);
            yamd_app_free(&app);
            return 1;
        }
        t2 = yamd_clock_system();
        ui[j] = (t1 - t0) * 1000.0;
        total[j] = (t2 - t0) * 1000.0;
        printf("run %d: UI %.2f ms (encode+submit), total %.2f ms\n", j + 1, ui[j], total[j]);
    }
    yamd_app_free(&app);
    remove(path);
    qsort(ui, (size_t)runs, sizeof ui[0], cmp_double);
    qsort(total, (size_t)runs, sizeof total[0], cmp_double);
    printf("D-L %.0f MB: UI median %.2f ms (max %.2f; budget <= 16.7), "
           "total median %.2f ms (max %.2f; budget <= 300)\n",
           (double)size / (1024.0 * 1024.0), ui[runs / 2], ui[runs - 1],
           total[runs / 2], total[runs - 1]);
    return 0;
}
