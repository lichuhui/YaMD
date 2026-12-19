#include "service/image_export.h"

#include "core/canvas.h"
#include "core/glyph_cache.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/png.h"
#include "core/render.h"
#include "core/theme.h"
#include "service/image.h"
#include "service/image_jpeg.h"
#include "service/io.h"
#include "service/theme.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void img_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, fmt, ap);
    va_end(ap);
}

void yamd_image_export_options_init(yamd_image_export_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->width = YAMD_IMAGE_EXPORT_WIDTH_DEFAULT;
    options->font_size = YAMD_IMAGE_EXPORT_FONT_DEFAULT;
    options->quality = YAMD_IMAGE_EXPORT_QUALITY_DEFAULT;
    options->format = YAMD_IMAGE_FORMAT_PNG;
}

const char *yamd_image_format_name(int format) {
    if (format == YAMD_IMAGE_FORMAT_PNG) return "png";
    if (format == YAMD_IMAGE_FORMAT_JPEG) return "jpeg";
    return NULL;
}

const char *yamd_image_format_extension(int format) {
    if (format == YAMD_IMAGE_FORMAT_PNG) return "png";
    if (format == YAMD_IMAGE_FORMAT_JPEG) return "jpg";
    return NULL;
}

int yamd_image_format_from_name(const char *name) {
    static const char *const k_names[] = { "png", "jpeg", "jpg" };
    static const int k_formats[] = { YAMD_IMAGE_FORMAT_PNG, YAMD_IMAGE_FORMAT_JPEG,
                                     YAMD_IMAGE_FORMAT_JPEG };
    int k;
    if (!name) return -1;
    for (k = 0; k < 3; k++) {
        const char *a = name, *b = k_names[k];
        int ok = 1;
        while (*a && *b) {
            unsigned char ca = (unsigned char)*a++;
            unsigned char cb = (unsigned char)*b++;
            if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + ('a' - 'A'));
            if (ca != cb) {
                ok = 0;
                break;
            }
        }
        if (ok && *a == '\0' && *b == '\0') return k_formats[k];
    }
    return -1;
}

static int img_cancelled(int (*cancelled)(void *user), void *user) {
    return cancelled && cancelled(user);
}

int yamd_export_image(const char *markdown, size_t len,
                      const yamd_image_export_options *options,
                      const struct yamd_font_chain *fonts, struct yamd_image_cache *images,
                      int (*cancelled)(void *user), void *cancel_user, unsigned char **out,
                      size_t *out_len, char *err, size_t err_cap) {
    yamd_image_export_options defaults;
    const yamd_image_export_options *opt = options;
    yamd_md_options mopts;
    yamd_layout_options lo;
    yamd_theme theme;
    yamd_canvas canvas;
    yamd_render_options ropts;
    yamd_glyph_cache *glyphs = NULL;
    yamd_md_document *md = NULL;
    yamd_box *column = NULL;
    unsigned char *encoded = NULL;
    size_t encoded_len = 0;
    double content_w;
    int width, height, ok = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        img_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!markdown && len) {
        img_error(err, err_cap, "invalid markdown");
        return 0;
    }
    if (!opt) {
        yamd_image_export_options_init(&defaults);
        opt = &defaults;
    }
    if (opt->width < YAMD_IMAGE_EXPORT_WIDTH_MIN || opt->width > YAMD_IMAGE_EXPORT_WIDTH_MAX) {
        img_error(err, err_cap, "invalid image width");
        return 0;
    }
    if (opt->font_size < YAMD_IMAGE_EXPORT_FONT_MIN ||
        opt->font_size > YAMD_IMAGE_EXPORT_FONT_MAX) {
        img_error(err, err_cap, "invalid image font size");
        return 0;
    }
    if (opt->quality < YAMD_IMAGE_EXPORT_QUALITY_MIN ||
        opt->quality > YAMD_IMAGE_EXPORT_QUALITY_MAX) {
        img_error(err, err_cap, "invalid image quality");
        return 0;
    }
    if (opt->format != YAMD_IMAGE_FORMAT_PNG && opt->format != YAMD_IMAGE_FORMAT_JPEG) {
        img_error(err, err_cap, "invalid image format");
        return 0;
    }
    if (img_cancelled(cancelled, cancel_user)) {
        img_error(err, err_cap, "cancelled");
        return 0;
    }
    if (opt->range_start != 0 || opt->range_end != 0) {
        size_t rs = opt->range_start, re = opt->range_end;
        if (rs >= re || re > len) {
            img_error(err, err_cap, "invalid image range");
            return 0;
        }
        while (rs > 0 && markdown[rs - 1] != '\n') rs--;
        while (re < len && markdown[re] != '\n') re++;
        if (re < len) re++;
        markdown += rs;
        len = re - rs;
    }

    if (images && opt->base_dir) yamd_image_cache_set_base_dir(images, opt->base_dir);
    yamd_md_options_typora(&mopts);
    if (opt->strict) {
        size_t skip = yamd_export_skip_front_matter(markdown, len);
        mopts.strict = 1;
        if (skip > 0) {
            markdown += skip;
            len -= skip;
        }
    }
    md = yamd_md_parse(markdown ? markdown : "", len, &mopts);
    if (!md) {
        img_error(err, err_cap, "cannot parse markdown");
        return 0;
    }
    if (yamd_md_ensure_inlines(md, NULL) != 0) {
        img_error(err, err_cap, "cannot parse markdown");
        yamd_md_free(md);
        return 0;
    }

    yamd_theme_init(&theme, opt->dark ? YAMD_THEME_DARK : YAMD_THEME_LIGHT);
    if (opt->themes_dir && opt->themes_dir[0]) {
        const char *name = opt->theme_name && opt->theme_name[0] ? opt->theme_name : NULL;
        (void)yamd_theme_load_cascade(&theme, opt->themes_dir, name);
    }

    width = opt->width;
    content_w = (double)width - 2.0 * (double)YAMD_IMAGE_EXPORT_PADDING;
    yamd_layout_options_init(&lo);
    lo.width = content_w;
    lo.font_size = (double)opt->font_size;
    lo.fonts = fonts;
    lo.image_size = images ? yamd_image_cache_size : NULL;
    lo.image_ctx = images;
    lo.image_label_fallback = 1;
    lo.highlight_code = 1;
    column = yamd_layout_document(md, &lo);
    if (!column) {
        img_error(err, err_cap, "cannot lay out the document");
        yamd_md_free(md);
        return 0;
    }
    if (img_cancelled(cancelled, cancel_user)) {
        img_error(err, err_cap, "cancelled");
        yamd_box_free(column);
        yamd_md_free(md);
        return 0;
    }
    {
        double h = column->h;
        if (!(h >= 0.0)) h = 0.0;
        if (h > (double)YAMD_IMAGE_EXPORT_MAX_HEIGHT) {
            img_error(err, err_cap, "image is too tall");
            yamd_box_free(column);
            yamd_md_free(md);
            return 0;
        }
        height = (int)ceil(h);
        if (height < 1) height = 1;
    }
    if (yamd_canvas_init(&canvas, width, height) != 0) {
        img_error(err, err_cap, "out of memory");
        yamd_box_free(column);
        yamd_md_free(md);
        return 0;
    }
    yamd_render_options_init(&ropts);
    ropts.scale = 1.0;
    ropts.width = content_w;
    ropts.origin_y = 0.0;
    ropts.viewport = 0.0;
    ropts.draw_text = 1;
    ropts.image_pixels = images ? yamd_image_cache_pixels : NULL;
    ropts.image_ctx = images;
    glyphs = yamd_glyph_cache_new(0);
    ropts.glyph_cache = glyphs;
    if (yamd_render_fill_page(&theme, &canvas) != 0 ||
        yamd_render_block(&theme, column, (double)YAMD_IMAGE_EXPORT_PADDING, 0.0, fonts, &ropts,
                          &canvas) != 0) {
        img_error(err, err_cap, "cannot render the document");
        goto done;
    }
    if (img_cancelled(cancelled, cancel_user)) {
        img_error(err, err_cap, "cancelled");
        goto done;
    }
    if (opt->format == YAMD_IMAGE_FORMAT_JPEG) {
        if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)height, opt->quality,
                             &encoded, &encoded_len) != 0) {
            img_error(err, err_cap, "cannot encode image");
            goto done;
        }
    } else if (yamd_png_encode(canvas.pixels, (uint32_t)width, (uint32_t)height, opt->quality,
                               &encoded, &encoded_len) != 0) {
        img_error(err, err_cap, "out of memory");
        goto done;
    }
    if (img_cancelled(cancelled, cancel_user)) {
        img_error(err, err_cap, "cancelled");
        free(encoded);
        encoded = NULL;
        encoded_len = 0;
        goto done;
    }
    *out = encoded;
    *out_len = encoded_len;
    encoded = NULL;
    ok = 1;

done:
    free(encoded);
    yamd_glyph_cache_free(glyphs);
    yamd_canvas_free(&canvas);
    yamd_box_free(column);
    yamd_md_free(md);
    return ok;
}

int yamd_export_image_file(const char *markdown, size_t len,
                           const yamd_image_export_options *options,
                           const struct yamd_font_chain *fonts,
                           struct yamd_image_cache *images, const char *path,
                           int (*cancelled)(void *user), void *cancel_user, char *err,
                           size_t err_cap) {
    unsigned char *bytes = NULL;
    size_t blen = 0;
    int ok;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        img_error(err, err_cap, "invalid path");
        return 0;
    }
    if (!yamd_export_image(markdown, len, options, fonts, images, cancelled, cancel_user, &bytes,
                           &blen, err, err_cap))
        return 0;
    ok = yamd_export_write_file((const char *)bytes, blen, path, cancelled, cancel_user, err,
                                err_cap);
    free(bytes);
    return ok;
}
