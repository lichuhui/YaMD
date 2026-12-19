/* Test stand-in for an external export command (FR-IO-007, TC-IO-012): parses
 * the flags the test template passes, proves each path arrived as one argument
 * (spaces included), and writes a deterministic output derived from the input
 * file and the --dir argument. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <time.h>
#endif

static void tool_sleep_ms(int ms) {
    if (ms <= 0) return;
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    {
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = (long)(ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
    }
#endif
}

int main(int argc, char **argv) {
    const char *in = NULL, *out = NULL, *dir = NULL;
    int sleep_ms = 0, fail_code = -1, no_output = 0, i;
    FILE *f;
    long size;
    char *buf;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--in") == 0 && i + 1 < argc) {
            in = argv[++i];
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
            dir = argv[++i];
        } else if (strcmp(argv[i], "--sleep") == 0 && i + 1 < argc) {
            sleep_ms = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--fail") == 0 && i + 1 < argc) {
            fail_code = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--no-output") == 0) {
            no_output = 1;
        } else {
            /* Unknown or split argument: quoting did not survive. */
            return 3;
        }
    }
    if (!in || !out) return 2;
    tool_sleep_ms(sleep_ms);
    if (fail_code >= 0) {
        if (out) {
            f = fopen(out, "wb");
            if (f) {
                fputs("PARTIAL", f);
                fclose(f);
            }
        }
        return fail_code;
    }
    if (no_output) return 0;

    f = fopen(in, "rb");
    if (!f) return 4;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 4;
    }
    size = ftell(f);
    if (size < 0) {
        fclose(f);
        return 4;
    }
    rewind(f);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return 5;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return 4;
    }
    fclose(f);
    buf[size] = '\0';

    f = fopen(out, "wb");
    if (!f) {
        free(buf);
        return 5;
    }
    fputs("EXT-BEGIN\n", f);
    if (size > 0) fwrite(buf, 1, (size_t)size, f);
    fputs("\nEXT-DIR=", f);
    fputs(dir ? dir : "", f);
    fputs("\nEXT-END\n", f);
    free(buf);
    if (fclose(f) != 0) return 5;
    return 0;
}
