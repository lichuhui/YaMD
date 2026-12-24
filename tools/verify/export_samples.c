/* AC-M9-3 reference-inspection samples (docs/06 acceptance AC-M9-3).
 *
 *   yamd_export_samples <input.md> <out_dir> [font.ttf|-]
 *
 * Exports one representative Markdown document to all nine output formats
 * with the product's default-ish options so each file can be opened in its
 * reference application. Writes <out_dir>/sample.{html,pdf,png,jpg,docx,odt,
 * rtf,epub,tex,mediawiki} and prints one JSON line per file. The companion
 * tools/verify/ac_m9_3.py validates the packages independently and runs
 * installed reference applications when present.
 */
#include "core/font_chain.h"
#include "core/font_file.h"
#include "service/export_docx.h"
#include "service/export_epub.h"
#include "service/export_latex.h"
#include "service/export_mediawiki.h"
#include "service/export_odt.h"
#include "service/export_rtf.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/io.h"
#include "service/pdf.h"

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

static const char k_sample_css[] =
    "body{font-family:system-ui,'Segoe UI',Arial,sans-serif;max-width:760px;margin:2em auto;"
    "padding:0 1em;line-height:1.6;color:#222;background:#fff}"
    "h1,h2{line-height:1.25}table{border-collapse:collapse;margin:1em 0}"
    "th,td{border:1px solid #999;padding:.35em .7em}th{background:#f0f0f0}"
    "code{background:#f2f2f2;padding:.1em .3em;border-radius:3px}"
    "pre{background:#f6f8fa;padding:1em;overflow:auto}"
    "blockquote{border-left:4px solid #ccc;margin-left:0;padding-left:1em;color:#555}"
    ".admonition{border-left:4px solid #6a8caf;background:#f4f8fc;margin:1em 0;padding:.4em 1em}"
    ".admonition-title{margin:.2em 0;font-weight:600}"
    "img{max-width:100%}";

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

/* Secondary faces cover glyphs missing from the primary CJK font (for
 * example SimHei has no U+2022 bullet and falls back to gid 0 otherwise). */
static const char *const k_fallback_font_candidates[] = {
#if defined(_WIN32)
    "C:/Windows/Fonts/arial.ttf",
    "C:/Windows/Fonts/seguisym.ttf",
#elif defined(__APPLE__)
    "/System/Library/Fonts/Supplemental/Arial.ttf",
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
#else
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
    NULL
};

static yamd_font_chain *load_fonts(const char *explicit_font, const char **used) {
    int i;
    yamd_font_chain *chain;
    *used = NULL;
    if (explicit_font && strcmp(explicit_font, "-") == 0) return NULL;
    chain = yamd_font_chain_new();
    if (!chain) return NULL;
    for (i = 0; i < (explicit_font ? 1 : (int)(sizeof k_font_candidates / sizeof k_font_candidates[0])); i++) {
        const char *path = explicit_font ? explicit_font : k_font_candidates[i];
        if (!path) continue;
        if (yamd_font_chain_add_file(chain, path) == 0) {
            *used = path;
            break;
        }
    }
    if (!*used) {
        yamd_font_chain_free(chain);
        return NULL;
    }
    for (i = 0; k_fallback_font_candidates[i]; i++) {
        (void)yamd_font_chain_add_file(chain, k_fallback_font_candidates[i]);
    }
    return chain;
}

static int write_out(const char *out_dir, const char *name, const void *data, size_t len,
                     char *err, size_t err_cap) {
    char path[1400];
    if (snprintf(path, sizeof path, "%s/%s", out_dir, name) >= (int)sizeof path) return 0;
    return yamd_export_write_file((const char *)data, len, path, NULL, NULL, err, err_cap);
}

int main(int argc, char **argv) {
    const char *in_path, *out_dir, *font_arg = NULL, *used_font = NULL;
    char base_dir[1024], err[256];
    char *text;
    size_t len = 0;
    yamd_font_chain *fonts;
    yamd_image_cache *images;
    int failures = 0;
    const char *slash, *bslash, *sep;

    if (argc < 3) {
        fprintf(stderr, "usage: yamd_export_samples <input.md> <out_dir> [font.ttf|-]\n");
        return 2;
    }
    in_path = argv[1];
    out_dir = argv[2];
    if (argc > 3) font_arg = argv[3];
    text = read_file(in_path, &len);
    if (!text) {
        fprintf(stderr, "yamd_export_samples: cannot read %s\n", in_path);
        return 1;
    }
    slash = strrchr(in_path, '/');
    bslash = strrchr(in_path, '\\');
    sep = (slash > bslash) ? slash : bslash;
    if (!sep) {
        snprintf(base_dir, sizeof base_dir, ".");
    } else {
        size_t n = (size_t)(sep - in_path);
        if (n >= sizeof base_dir) n = sizeof base_dir - 1;
        memcpy(base_dir, in_path, n);
        base_dir[n] = '\0';
    }
    fonts = load_fonts(font_arg, &used_font);
    images = yamd_image_cache_new();
    if (images) yamd_image_cache_set_base_dir(images, base_dir);

    printf("{\"input\":\"%s\",\"font\":\"%s\"}\n", in_path, used_font ? used_font : "none");

#define SAMPLE_CHECK(ok_, name_, bytes_) do { \
        if (ok_) printf("{\"file\":\"%s\",\"ok\":1,\"bytes\":%lu}\n", (name_), (unsigned long)(bytes_)); \
        else { \
            printf("{\"file\":\"%s\",\"ok\":0,\"error\":\"%s\"}\n", (name_), err[0] ? err : "failed"); \
            failures++; \
        } \
    } while (0)

    {
        yamd_html_export_options ho;
        char *html = NULL;
        size_t html_len = 0;
        err[0] = '\0';
        yamd_html_export_options_init(&ho);
        ho.title = "AC-M9-3 Sample";
        ho.css = k_sample_css;
        ho.outline = 0;
        ho.embed_images = 0;
        if (yamd_export_html(text, len, &ho, &html, &html_len, err, sizeof err) &&
            write_out(out_dir, "sample.html", html, html_len, err, sizeof err))
            SAMPLE_CHECK(1, "sample.html", html_len);
        else
            SAMPLE_CHECK(0, "sample.html", 0);
        free(html);
    }
    {
        yamd_pdf_options po;
        unsigned char *pdf = NULL;
        size_t pdf_len = 0;
        err[0] = '\0';
        yamd_pdf_options_init(&po);
        po.title = "AC-M9-3 Sample";
        po.author = "YaMD";
        po.base_dir = base_dir;
        if (yamd_export_pdf(text, len, &po, fonts, images, NULL, NULL, &pdf, &pdf_len, err,
                            sizeof err) &&
            write_out(out_dir, "sample.pdf", pdf, pdf_len, err, sizeof err))
            SAMPLE_CHECK(1, "sample.pdf", pdf_len);
        else
            SAMPLE_CHECK(0, "sample.pdf", 0);
        free(pdf);
    }
    {
        static const struct {
            const char *name;
            int format;
            int quality;
        } k_images[2] = {
            { "sample.png", YAMD_IMAGE_FORMAT_PNG, 90 },
            { "sample.jpg", YAMD_IMAGE_FORMAT_JPEG, 88 },
        };
        int i;
        for (i = 0; i < 2; i++) {
            yamd_image_export_options io;
            unsigned char *img = NULL;
            size_t img_len = 0;
            err[0] = '\0';
            yamd_image_export_options_init(&io);
            io.width = 900;
            io.font_size = 16;
            io.quality = k_images[i].quality;
            io.format = k_images[i].format;
            io.base_dir = base_dir;
            if (yamd_export_image(text, len, &io, fonts, images, NULL, NULL, &img, &img_len,
                                  err, sizeof err) &&
                write_out(out_dir, k_images[i].name, img, img_len, err, sizeof err))
                SAMPLE_CHECK(1, k_images[i].name, img_len);
            else
                SAMPLE_CHECK(0, k_images[i].name, 0);
            free(img);
        }
    }
    {
        unsigned char *bytes = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_docx_in_dir(text, len, 0, base_dir, &bytes, &n, err, sizeof err) &&
            write_out(out_dir, "sample.docx", bytes, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.docx", n);
        else
            SAMPLE_CHECK(0, "sample.docx", 0);
        free(bytes);
    }
    {
        unsigned char *bytes = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_odt_in_dir(text, len, 0, base_dir, &bytes, &n, err, sizeof err) &&
            write_out(out_dir, "sample.odt", bytes, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.odt", n);
        else
            SAMPLE_CHECK(0, "sample.odt", 0);
        free(bytes);
    }
    {
        char *rtf = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_rtf(text, len, 0, &rtf, &n, err, sizeof err) &&
            write_out(out_dir, "sample.rtf", rtf, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.rtf", n);
        else
            SAMPLE_CHECK(0, "sample.rtf", 0);
        free(rtf);
    }
    {
        unsigned char *bytes = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_epub_in_dir(text, len, 0, base_dir, &bytes, &n, err, sizeof err) &&
            write_out(out_dir, "sample.epub", bytes, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.epub", n);
        else
            SAMPLE_CHECK(0, "sample.epub", 0);
        free(bytes);
    }
    {
        char *tex = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_latex(text, len, 0, &tex, &n, err, sizeof err) &&
            write_out(out_dir, "sample.tex", tex, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.tex", n);
        else
            SAMPLE_CHECK(0, "sample.tex", 0);
        free(tex);
    }
    {
        char *wiki = NULL;
        size_t n = 0;
        err[0] = '\0';
        if (yamd_export_mediawiki(text, len, 0, &wiki, &n, err, sizeof err) &&
            write_out(out_dir, "sample.mediawiki", wiki, n, err, sizeof err))
            SAMPLE_CHECK(1, "sample.mediawiki", n);
        else
            SAMPLE_CHECK(0, "sample.mediawiki", 0);
        free(wiki);
    }
#undef SAMPLE_CHECK

    yamd_image_cache_free(images);
    if (fonts) {
        int i;
        for (i = 0; i < yamd_font_chain_count(fonts); i++) {
            yamd_face_free((yamd_face *)yamd_font_chain_face_at(fonts, i));
        }
    }
    yamd_font_chain_free(fonts);
    free(text);
    return failures ? 1 : 0;
}
