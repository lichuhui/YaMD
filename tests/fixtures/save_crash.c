/* A save helper that can be forced to die at an injection point of
 * yamd_file_save (docs/06 TC-FILE-003): it opens a real file, appends text
 * and saves. Modes:
 *
 *   normal   save normally (a subsequent save after a crash must succeed)
 *   temp     write the temporary file completely, then terminate the process
 *            before the replace step
 *   partial  write a truncated temporary file, then terminate the process
 *
 * The crash modes use a file-system wrapper over the real disk for the write
 * step, then call _exit(77): no atexit handler or buffer flush runs, which is
 * the closest a test can get to a forced kill between two system calls.
 */
#include "service/file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <process.h>
#else
#  include <unistd.h>
#endif

static const yamd_fs *g_real;
static const char *g_mode;

static yamd_fs_result crash_write_temp(void *user, const char *path, const char *data, size_t len,
                                       char *temp_path, size_t cap) {
    (void)user;
    if (strcmp(g_mode, "partial") == 0) {
        size_t half = len / 2;
        yamd_fs_result r = g_real->write_temp(g_real->user, path, data, half, temp_path, cap);
        if (r != YAMD_FS_OK) return r;
        _exit(77);
    }
    {
        yamd_fs_result r = g_real->write_temp(g_real->user, path, data, len, temp_path, cap);
        if (r != YAMD_FS_OK) return r;
    }
    _exit(77);
}

int main(int argc, char **argv) {
    yamd_doc doc;
    char err[256];
    int ok;

    if (argc != 4) {
        fprintf(stderr, "usage: yamd_save_crash <path> <normal|temp|partial> <text>\n");
        return 2;
    }
    yamd_doc_init(&doc);
    if (!yamd_file_open(&doc, argv[1], err, sizeof err)) {
        fprintf(stderr, "open: %s\n", err);
        yamd_doc_free(&doc);
        return 1;
    }
    yamd_doc_to_end(&doc);
    if (!yamd_doc_insert(&doc, argv[3], strlen(argv[3]))) {
        yamd_doc_free(&doc);
        return 1;
    }
    if (strcmp(argv[2], "normal") != 0) {
        static yamd_fs wrap;
        g_real = yamd_fs_disk();
        g_mode = argv[2];
        wrap = *g_real;
        wrap.write_temp = crash_write_temp;
        yamd_fs_set(&wrap);
    }
    ok = yamd_file_save(&doc, err, sizeof err);
    yamd_fs_set(NULL);
    if (!ok) {
        fprintf(stderr, "save: %s\n", err);
        yamd_doc_free(&doc);
        return 1;
    }
    yamd_doc_free(&doc);
    return 0;
}
