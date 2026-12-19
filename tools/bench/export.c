/* What exporting a document costs (docs/06 TC-IO-014, docs/05 §5.3.7
 * NFR-PERF-037..041).
 *
 *   yamd_export_bench <file.md> [runs] [font.ttf|-] [range_start range_end]
 *
 * Runs the default export of the input through the same service entry points
 * the background export command uses, then writes the result with the same
 * atomic write path (`yamd_export_write_file`), and reports render and write
 * times in milliseconds for each format. Formats: HTML, PDF, image PNG, image
 * JPEG, DOCX, ODT, RTF and ePub. Options are the defaults of
 * `yamd_export_options_defaults`: light theme, no theme files, no outline, no
 * embedded images, strict off; PDF A4 with 57pt margins and bookmarks; image
 * 640px wide, 16pt body, quality 90. Fonts are the system face the app loads
 * when a candidate exists (`-` or a path selects one explicitly); images use
 * an empty cache rooted at the input's directory so missing dataset image
 * files behave like a fresh document. When range_start/range_end are given,
 * PNG and JPEG render that source byte range (line-expanded) instead of the
 * whole document; the other formats always export the whole file.
 *
 * JSON lines: summary {bytes,runs,font,formats,image} then one line per
 * format {format,ok,render_median_ms,render_p95_ms,total_median_ms,...} or
 * {format,ok:0,error}. A format that fails (for example an image taller than
 * the 16384px export cap) is reported as failed and not silently skipped.
 */
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/md.h"
#include "core/theme.h"
#include "service/export_docx.h"
#include "service/export_epub.h"
#include "service/export_odt.h"
#include "service/export_rtf.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/io.h"
#include "service/pdf.h"
#include "support/clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
static const char *const k_font_candidates[] = {
    "C:/Windows/Fonts/simhei.ttf",
    "C:/Windows/Fonts/simkai.ttf",
    "C:/Windows/Fonts/arial.ttf",
    NULL
};
#elif defined(__APPLE__)
static const char *const k_font_candidates[] = {
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/Library/Fonts/Arial.ttf",
    NULL
};
#else
static const char *const k_font_candidates[] = {
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    NULL
};
#endif

static double percentile(double *values, int n, double fraction) {
    int i, index;
    for (i = 1; i < n; i++) {
        double v = values[i];
        int j = i - 1;
        while (j >= 0 && values[j] > v) {
            values[j + 1] = values[j];
            j--;
        }
        values[j + 1] = v;
    }
    index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return values[index];
}

static char *read_file(const char *path, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    long n;
    char *data;
    size_t got;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (char *)malloc((size_t)n + 1);
    if (!data) {
        fclose(f);
        return NULL;
    }
    got = n ? fread(data, 1, (size_t)n, f) : 0;
    fclose(f);
    if (got != (size_t)n) {
        free(data);
        return NULL;
    }
    data[got] = '\0';
    if (len_out) *len_out = got;
    return data;
}

static yamd_font_chain *load_fonts(const char *explicit_font, const char **used,
                                   yamd_face **face_keep) {
    int i;
    *used = NULL;
    *face_keep = NULL;
    if (explicit_font && strcmp(explicit_font, "-") == 0) return NULL;
    for (i = 0; i < (explicit_font ? 1 : (int)(sizeof k_font_candidates / sizeof k_font_candidates[0])); i++) {
        const char *path = explicit_font ? explicit_font : k_font_candidates[i];
        yamd_face_status status = YAMD_FACE_OK;
        yamd_face *face = NULL;
        yamd_font_chain *chain;
        if (!path) continue;
        if (yamd_face_load_file(path, &face, &status) != 0 || !face) continue;
        chain = yamd_font_chain_new();
        if (!chain || yamd_font_chain_add(chain, face) != 0) {
            yamd_font_chain_free(chain);
            yamd_face_free(face);
            continue;
        }
        *face_keep = face;
        *used = path;
        return chain;
    }
    return NULL;
}

/* Renders one format in memory; `*out` is malloc'd and `*out_len` its bytes. */
static int export_memory(int format, const char *text, size_t len, yamd_font_chain *fonts,
                         yamd_image_cache *images, size_t range_start, size_t range_end,
                         void **out, size_t *out_len, char *err, size_t err_cap) {
    int ok = 0;
    *out = NULL;
    *out_len = 0;
    if (format == 0) {
        yamd_html_export_options ho;
        char *html = NULL;
        yamd_html_export_options_init(&ho);
        ho.title = "Document";
        ok = yamd_export_html(text, len, &ho, &html, out_len, err, err_cap);
        *out = html;
    } else if (format == 1) {
        yamd_pdf_options po;
        unsigned char *pdf = NULL;
        yamd_pdf_options_init(&po);
        po.title = "Document";
        ok = yamd_export_pdf(text, len, &po, fonts, images, NULL, NULL, &pdf, out_len, err,
                             err_cap);
        *out = pdf;
    } else if (format == 2 || format == 3) {
        yamd_image_export_options io;
        unsigned char *img = NULL;
        yamd_image_export_options_init(&io);
        io.format = format == 2 ? YAMD_IMAGE_FORMAT_PNG : YAMD_IMAGE_FORMAT_JPEG;
        io.range_start = range_start;
        io.range_end = range_end;
        ok = yamd_export_image(text, len, &io, fonts, images, NULL, NULL, &img, out_len, err,
                               err_cap);
        *out = img;
    } else if (format == 4 || format == 5) {
        unsigned char *bytes = NULL;
        if (format == 4)
            ok = yamd_export_docx(text, len, 0, &bytes, out_len, err, err_cap);
        else
            ok = yamd_export_odt(text, len, 0, &bytes, out_len, err, err_cap);
        *out = bytes;
    } else if (format == 6) {
        char *rtf = NULL;
        ok = yamd_export_rtf(text, len, 0, &rtf, out_len, err, err_cap);
        *out = rtf;
    } else if (format == 7) {
        unsigned char *bytes = NULL;
        ok = yamd_export_epub(text, len, 0, &bytes, out_len, err, err_cap);
        *out = bytes;
    }
    return ok;
}

int main(int argc, char **argv) {
    static const char *const k_names[] = { "html", "pdf", "png", "jpeg", "docx", "odt", "rtf", "epub" };
    static const char *const k_ext[] = { "html", "pdf", "png", "jpg", "docx", "odt", "rtf", "epub" };
    const char *path, *used_font = NULL, *font_arg = NULL;
    size_t range_start = 0, range_end = 0;
    int runs = 3, f, r, i;
    char *text;
    size_t len = 0;
    yamd_font_chain *fonts;
    yamd_face *font_face = NULL;
    yamd_image_cache *images;
    char base_dir[1024];
    char err[256];

    if (argc < 2) {
        fprintf(stderr, "usage: yamd_export_bench <file.md> [runs] [font.ttf|-] [range_start range_end]\n");
        return 2;
    }
    path = argv[1];
    if (argc > 2) runs = atoi(argv[2]);
    if (argc > 3) font_arg = argv[3];
    if (argc > 5) {
        long rs = atol(argv[4]);
        long re = atol(argv[5]);
        if (rs < 0 || re < 0) {
            fprintf(stderr, "yamd_export_bench: negative range\n");
            return 2;
        }
        range_start = (size_t)rs;
        range_end = (size_t)re;
    }
    if (runs < 1 || runs > 20) {
        fprintf(stderr, "yamd_export_bench: runs must be 1..20\n");
        return 2;
    }
    text = read_file(path, &len);
    if (!text) {
        fprintf(stderr, "yamd_export_bench: cannot read %s\n", path);
        return 1;
    }
    {
        const char *slash = strrchr(path, '/');
        const char *bslash = strrchr(path, '\\');
        const char *sep = slash > bslash ? slash : bslash;
        size_t n;
        if (!sep) {
            snprintf(base_dir, sizeof base_dir, ".");
        } else {
            n = (size_t)(sep - path);
            if (n >= sizeof base_dir) n = sizeof base_dir - 1;
            memcpy(base_dir, path, n);
            base_dir[n] = '\0';
        }
    }
    fonts = load_fonts(font_arg, &used_font, &font_face);
    images = yamd_image_cache_new();
    if (images) yamd_image_cache_set_base_dir(images, base_dir);

    printf("{\"bytes\":%lu,\"runs\":%d,\"font\":\"%s\",\"formats\":%d,"
           "\"image_range\":[%lu,%lu]}\n",
           (unsigned long)len, runs, used_font ? used_font : "none",
           (int)(sizeof k_names / sizeof k_names[0]), (unsigned long)range_start,
           (unsigned long)range_end);

    for (f = 0; f < (int)(sizeof k_names / sizeof k_names[0]); f++) {
        double render[20], total[20];
        int ok_runs = 0;
        char msg[256];
        size_t out_bytes = 0;
        msg[0] = '\0';
        for (r = 0; r < runs; r++) {
            char out_path[1200];
            void *out = NULL;
            size_t out_len = 0;
            double t0, t1, t2;
            int ok;
            snprintf(out_path, sizeof out_path, "%s/yamd_export_bench.%s", base_dir, k_ext[f]);
            err[0] = '\0';
            t0 = yamd_clock_system();
            ok = export_memory(f, text, len, fonts, images, f >= 2 && f <= 3 ? range_start : 0,
                               f >= 2 && f <= 3 ? range_end : 0, &out, &out_len, err,
                               sizeof err);
            t1 = yamd_clock_system();
            if (!ok) {
                snprintf(msg, sizeof msg, "%s", err[0] ? err : "export failed");
                free(out);
                break;
            }
            t2 = t1;
            if (!yamd_export_write_file((const char *)out, out_len, out_path, NULL, NULL, err,
                                        sizeof err)) {
                snprintf(msg, sizeof msg, "%s", err[0] ? err : "cannot write output");
                free(out);
                break;
            }
            t2 = yamd_clock_system();
            render[r] = (t1 - t0) * 1000.0;
            total[r] = (t2 - t0) * 1000.0;
            out_bytes = out_len;
            ok_runs++;
            free(out);
            (void)remove(out_path);
        }
        if (ok_runs == 0) {
            printf("{\"format\":\"%s\",\"ok\":0,\"error\":\"%s\"}\n", k_names[f], msg);
            continue;
        }
        {
            double *tmp = (double *)malloc(sizeof(double) * (size_t)ok_runs);
            double rmed, rp95, tmed, tp95, tmax;
            if (!tmp) {
                fprintf(stderr, "yamd_export_bench: out of memory\n");
                return 1;
            }
            for (i = 0; i < ok_runs; i++) tmp[i] = render[i];
            rmed = percentile(tmp, ok_runs, 0.5);
            rp95 = percentile(tmp, ok_runs, 0.95);
            for (i = 0; i < ok_runs; i++) tmp[i] = total[i];
            tmed = percentile(tmp, ok_runs, 0.5);
            tp95 = percentile(tmp, ok_runs, 0.95);
            tmax = percentile(tmp, ok_runs, 1.0);
            free(tmp);
            printf("{\"format\":\"%s\",\"ok\":1,\"runs\":%d,\"out_bytes\":%lu,"
                   "\"render_median_ms\":%.3f,\"render_p95_ms\":%.3f,"
                   "\"total_median_ms\":%.3f,\"total_p95_ms\":%.3f,\"total_max_ms\":%.3f}\n",
                   k_names[f], ok_runs, (unsigned long)out_bytes, rmed, rp95, tmed, tp95, tmax);
        }
    }
    yamd_image_cache_free(images);
    yamd_font_chain_free(fonts);
    yamd_face_free(font_face);
    free(text);
    return 0;
}
