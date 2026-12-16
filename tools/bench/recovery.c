/* Recovery snapshot cost (docs/05 NFR-PERF-034): the UI-thread serialization
 * of a D-M-sized (1 MB) document and the background worker's atomic write.
 *
 *   yamd_recovery_bench [size_mb] [runs]
 *
 * Prints the median of the UI serialization over 51 runs and the background
 * submit-to-flush time over `runs` runs, writing into the current directory
 * (the snapshot file is removed afterwards).
 */
#include "core/doc.h"
#include "service/file.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

int main(int argc, char **argv) {
    size_t mb = 1, size;
    int runs = 5, i, j;
    char *text;
    yamd_doc doc;
    double ui[51], bg[20], sub[20];
    const char *path = "./yamd_recovery_bench.snap";

    if (argc > 1) {
        int v = atoi(argv[1]);
        if (v > 0) mb = (size_t)v;
    }
    if (argc > 2) {
        int v = atoi(argv[2]);
        if (v > 0 && v <= 20) runs = v;
    }
    size = mb * 1024u * 1024u;
    text = (char *)malloc(size + 1);
    if (!text) return 1;
    for (i = 0; (size_t)i < size; i++) text[i] = (i % 79 == 78) ? '\n' : 'a';
    text[size] = '\0';

    yamd_doc_init(&doc);
    if (!yamd_doc_set_text(&doc, text, size) || !yamd_doc_set_path(&doc, "/bench/recovery.md")) {
        free(text);
        return 1;
    }
    (void)yamd_doc_text(&doc); /* warm the materialized buffer */
    free(text);

    for (i = 0; i < 51; i++) {
        unsigned char *data = NULL;
        size_t len = 0;
        double t0 = yamd_clock_system();
        if (!yamd_recovery_serialize(&doc, (double)i, &data, &len, NULL, 0)) return 1;
        ui[i] = (yamd_clock_system() - t0) * 1000.0;
        free(data);
    }
    qsort(ui, 51, sizeof ui[0], cmp_double);

    for (j = 0; j < runs; j++) {
        yamd_recovery_writer *w = yamd_recovery_writer_new();
        unsigned char *data = NULL;
        size_t len = 0;
        double t0, t1, t2;
        if (!w) return 1;
        if (!yamd_recovery_serialize(&doc, (double)j, &data, &len, NULL, 0)) return 1;
        t0 = yamd_clock_system();
        if (!yamd_recovery_writer_submit(w, path, data, len, NULL, 0)) return 1;
        t1 = yamd_clock_system();
        if (!yamd_recovery_writer_flush(w)) return 1;
        t2 = yamd_clock_system();
        sub[j] = (t1 - t0) * 1000.0;
        bg[j] = (t2 - t0) * 1000.0;
        yamd_recovery_writer_free(w);
    }
    qsort(bg, (size_t)runs, sizeof bg[0], cmp_double);
    qsort(sub, (size_t)runs, sizeof sub[0], cmp_double);

    printf("doc %.0f MB: UI serialize median %.3f ms (max %.3f), "
           "background write median %.2f ms (min %.2f, max %.2f), submit median %.3f ms\n",
           (double)size / (1024.0 * 1024.0), ui[25], ui[50], bg[runs / 2], bg[0],
           bg[runs - 1], sub[runs / 2]);
    yamd_doc_free(&doc);
    return 0;
}
