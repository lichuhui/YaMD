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

void yamd_image_pages_free(yamd_image_page *pages, int page_count) {
    int i;
    if (!pages) return;
    for (i = 0; i < page_count; i++) free(pages[i].data);
    free(pages);
}

int yamd_image_page_path(const char *path, int index, int count, char *out, size_t cap) {
    const char *base, *dot, *ext;
    size_t dir_len, stem_len, need;
    int written;

    if (!path || !path[0] || !out || cap == 0 || index < 0 || count < 1 || index >= count)
        return 0;
    dir_len = strlen(path);
    if (count == 1) {
        if (dir_len + 1 > cap) return 0;
        memcpy(out, path, dir_len + 1);
        return 1;
    }
    base = path;
    {
        const char *slash = strrchr(path, '/');
        const char *bslash = strrchr(path, '\\');
        if (slash) base = slash + 1;
        if (bslash && bslash + 1 > base) base = bslash + 1;
    }
    dot = strrchr(base, '.');
    ext = dot ? dot : "";
    stem_len = dot ? (size_t)(dot - base) : strlen(base);
    need = (size_t)(base - path) + stem_len + 1 + 10 + 1 + strlen(ext) + 1;
    if (need > cap) return 0;
    written = snprintf(out, cap, "%.*s%.*s-%d%s", (int)(base - path), path, (int)stem_len, base,
                       index + 1, ext);
    return written >= 0 && (size_t)written < cap;
}

int yamd_export_image_pages(const char *markdown, size_t len,
                            const yamd_image_export_options *options,
                            const struct yamd_font_chain *fonts,
                            struct yamd_image_cache *images,
                            int (*cancelled)(void *user), void *cancel_user,
                            yamd_image_page **pages_out, int *page_count_out, char *err,
                            size_t err_cap) {
    yamd_image_export_options defaults;
    const yamd_image_export_options *opt = options;
    yamd_md_options mopts;
    yamd_layout_options lo;
    yamd_theme theme;
    yamd_render_options ropts;
    yamd_glyph_cache *glyphs = NULL;
    yamd_md_document *md = NULL;
    yamd_box *column = NULL;
    yamd_image_page *pages = NULL;
    double content_w, h;
    int width, height, max_h, page_count, page_index, ok = 0;

    if (pages_out) *pages_out = NULL;
    if (page_count_out) *page_count_out = 0;
    if (err && err_cap) err[0] = '\0';
    if (!pages_out || !page_count_out) {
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
    if (opt->max_height != 0 &&
        (opt->max_height < YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN ||
         opt->max_height > YAMD_IMAGE_EXPORT_MAX_HEIGHT)) {
        img_error(err, err_cap, "invalid image max height");
        return 0;
    }
    max_h = opt->max_height ? opt->max_height : YAMD_IMAGE_EXPORT_MAX_HEIGHT;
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
    h = column->h;
    if (!(h >= 0.0)) h = 0.0;
    height = (int)ceil(h);
    if (height < 1) height = 1;
    page_count = (height + max_h - 1) / max_h;
    if (page_count < 1) page_count = 1;
    pages = (yamd_image_page *)calloc((size_t)page_count, sizeof *pages);
    if (!pages) {
        img_error(err, err_cap, "out of memory");
        yamd_box_free(column);
        yamd_md_free(md);
        return 0;
    }
    glyphs = yamd_glyph_cache_new(0);
    for (page_index = 0; page_index < page_count; page_index++) {
        int top = page_index * max_h;
        int ph = height - top;
        yamd_canvas canvas;
        unsigned char *encoded = NULL;
        size_t encoded_len = 0;

        if (ph > max_h) ph = max_h;
        if (img_cancelled(cancelled, cancel_user)) {
            img_error(err, err_cap, "cancelled");
            goto done;
        }
        if (yamd_canvas_init(&canvas, width, ph) != 0) {
            img_error(err, err_cap, "out of memory");
            goto done;
        }
        yamd_render_options_init(&ropts);
        ropts.scale = 1.0;
        ropts.width = content_w;
        ropts.origin_y = (double)top;
        ropts.viewport = page_count > 1 ? (double)ph : 0.0;
        ropts.draw_text = 1;
        ropts.image_pixels = images ? yamd_image_cache_pixels : NULL;
        ropts.image_ctx = images;
        ropts.glyph_cache = glyphs;
        if (yamd_render_fill_page(&theme, &canvas) != 0 ||
            yamd_render_block(&theme, column, (double)YAMD_IMAGE_EXPORT_PADDING, 0.0, fonts,
                              &ropts, &canvas) != 0) {
            yamd_canvas_free(&canvas);
            img_error(err, err_cap, "cannot render the document");
            goto done;
        }
        if (img_cancelled(cancelled, cancel_user)) {
            yamd_canvas_free(&canvas);
            img_error(err, err_cap, "cancelled");
            goto done;
        }
        if (opt->format == YAMD_IMAGE_FORMAT_JPEG) {
            if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)ph, opt->quality,
                                 &encoded, &encoded_len) != 0) {
                yamd_canvas_free(&canvas);
                img_error(err, err_cap, "cannot encode image");
                goto done;
            }
        } else if (yamd_png_encode(canvas.pixels, (uint32_t)width, (uint32_t)ph, opt->quality,
                                   &encoded, &encoded_len) != 0) {
            yamd_canvas_free(&canvas);
            img_error(err, err_cap, "out of memory");
            goto done;
        }
        yamd_canvas_free(&canvas);
        if (img_cancelled(cancelled, cancel_user)) {
            free(encoded);
            img_error(err, err_cap, "cancelled");
            goto done;
        }
        pages[page_index].data = encoded;
        pages[page_index].len = encoded_len;
    }
    *pages_out = pages;
    *page_count_out = page_count;
    pages = NULL;
    ok = 1;

done:
    if (pages) yamd_image_pages_free(pages, page_count);
    yamd_glyph_cache_free(glyphs);
    yamd_box_free(column);
    yamd_md_free(md);
    return ok;
}

int yamd_export_image(const char *markdown, size_t len,
                      const yamd_image_export_options *options,
                      const struct yamd_font_chain *fonts, struct yamd_image_cache *images,
                      int (*cancelled)(void *user), void *cancel_user, unsigned char **out,
                      size_t *out_len, char *err, size_t err_cap) {
    yamd_image_page *pages = NULL;
    int page_count = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len) {
        img_error(err, err_cap, "invalid output");
        return 0;
    }
    if (!yamd_export_image_pages(markdown, len, options, fonts, images, cancelled, cancel_user,
                                 &pages, &page_count, err, err_cap))
        return 0;
    if (page_count != 1) {
        yamd_image_pages_free(pages, page_count);
        img_error(err, err_cap, "image is too tall");
        return 0;
    }
    *out = pages[0].data;
    *out_len = pages[0].len;
    pages[0].data = NULL;
    yamd_image_pages_free(pages, page_count);
    return 1;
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
