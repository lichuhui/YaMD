#include "service/image_export.h"
#include "service/i18n.h"

#include "core/canvas.h"
#include "core/font.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/png.h"
#include "core/render.h"
#include "core/theme.h"
#include "core/utf8.h"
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
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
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

/* ---- selection pixel bounds (crop_selection) --------------------------- */

typedef struct img_bounds {
    int has;
    double x0, y0, x1, y1;
} img_bounds;

static void img_bounds_add(img_bounds *b, double x0, double y0, double x1, double y1) {
    if (x1 <= x0 || y1 <= y0) return;
    if (!b->has) {
        b->x0 = x0;
        b->y0 = y0;
        b->x1 = x1;
        b->y1 = y1;
        b->has = 1;
        return;
    }
    if (x0 < b->x0) b->x0 = x0;
    if (y0 < b->y0) b->y0 = y0;
    if (x1 > b->x1) b->x1 = x1;
    if (y1 > b->y1) b->y1 = y1;
}

/* Horizontal span of the clusters of `run` that the source selection covers,
 * using the same byte mapping and grapheme walk as the renderer's selection
 * fill so the crop starts and ends on the same glyphs the highlight would. */
static int img_run_selection_span(const yamd_box *run, const struct yamd_font_chain *fonts,
                                  size_t sel_start, size_t sel_end, double *out_x0,
                                  double *out_x1) {
    const char *text = run->text;
    size_t len, src_len, ts, te, at = 0;
    double size, pen = 0.0, left = 0.0, right = 0.0;
    int started = 0;

    if (!text || sel_end <= sel_start || run->src_end <= run->src_start) return 0;
    if (sel_start >= run->src_end || sel_end <= run->src_start) return 0;
    len = strlen(text);
    if (len == 0) return 0;
    src_len = run->src_end - run->src_start;
    {
        size_t a = sel_start > run->src_start ? sel_start - run->src_start : 0;
        size_t b = sel_end < run->src_end ? sel_end - run->src_start : src_len;
        if (src_len == len) {
            ts = a;
            te = b;
        } else {
            ts = a * len / src_len;
            te = b * len / src_len;
        }
        if (te > len) te = len;
        if (ts >= te) return 0;
    }
    size = run->size > 0.0 ? run->size : run->h;
    while (at < len) {
        uint32_t cp = 0;
        int bytes = yamd_utf8_decode(text, len, at, &cp);
        size_t next;
        double adv;
        if (bytes <= 0) {
            cp = 0xFFFD;
            bytes = 1;
        }
        next = yamd_grapheme_next(text, len, at);
        if (next <= at) next = at + (size_t)bytes;
        adv = yamd_font_char_advance(fonts, cp, run->style, size);
        if (at < te && next > ts) {
            if (!started) {
                left = pen;
                started = 1;
            }
            right = pen + adv;
        }
        pen += adv;
        at = next;
    }
    if (!started || right <= left) return 0;
    *out_x0 = left;
    *out_x1 = right;
    return 1;
}

static void img_selection_walk(const yamd_box *box, double ox, double oy, size_t sel_start,
                               size_t sel_end, const struct yamd_font_chain *fonts,
                               img_bounds *bounds) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_RUN) {
        double x0 = 0.0, x1 = 0.0;
        if (img_run_selection_span(box, fonts, sel_start, sel_end, &x0, &x1))
            img_bounds_add(bounds, ax + x0, ay, ax + x1, ay + box->h);
        return;
    }
    if (box->type == YAMD_BOX_IMAGE || box->type == YAMD_BOX_CHECKBOX ||
        box->type == YAMD_BOX_TEXT) {
        if (box->src_end > box->src_start && sel_start < box->src_end &&
            sel_end > box->src_start)
            img_bounds_add(bounds, ax, ay, ax + box->w, ay + box->h);
        if (box->type == YAMD_BOX_TEXT) return;
    }
    for (child = box->first_child; child; child = child->next)
        img_selection_walk(child, ax, ay, sel_start, sel_end, fonts, bounds);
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
    int region_x = 0, region_y = 0, region_w, region_h;
    int have_selection = 0;
    size_t sel_start = 0, sel_end = 0;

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
        if (opt->crop_selection) {
            sel_start = opt->range_start - rs;
            sel_end = opt->range_end - rs;
            have_selection = 1;
        }
        markdown += rs;
        len = re - rs;
    }

    if (images && opt->base_dir) yamd_image_cache_set_base_dir(images, opt->base_dir);
    yamd_md_options_typora(&mopts);
    if (opt->strict) {
        size_t skip = yamd_export_skip_front_matter(markdown, len);
        mopts.strict = 1;
        if (skip > 0) {
            if (have_selection) {
                if (sel_end <= skip) {
                    have_selection = 0;
                } else {
                    sel_start = sel_start > skip ? sel_start - skip : 0;
                    sel_end -= skip;
                }
            }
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
    region_x = 0;
    region_y = 0;
    region_w = width;
    region_h = height;
    if (opt->crop_selection && have_selection) {
        img_bounds bounds;
        memset(&bounds, 0, sizeof bounds);
        img_selection_walk(column, (double)YAMD_IMAGE_EXPORT_PADDING, 0.0, sel_start, sel_end,
                           fonts, &bounds);
        if (bounds.has) {
            int x0 = (int)floor(bounds.x0 - (double)YAMD_IMAGE_EXPORT_SELECTION_PADDING);
            int y0 = (int)floor(bounds.y0 - (double)YAMD_IMAGE_EXPORT_SELECTION_PADDING);
            int x1 = (int)ceil(bounds.x1 + (double)YAMD_IMAGE_EXPORT_SELECTION_PADDING);
            int y1 = (int)ceil(bounds.y1 + (double)YAMD_IMAGE_EXPORT_SELECTION_PADDING);
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > width) x1 = width;
            if (y1 > height) y1 = height;
            if (x1 > x0 && y1 > y0) {
                region_x = x0;
                region_y = y0;
                region_w = x1 - x0;
                region_h = y1 - y0;
            }
        }
    }
    page_count = (region_h + max_h - 1) / max_h;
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
        int ph = region_h - top;
        int source_top = region_y + top;
        int sliced = page_count > 1 || region_x != 0 || region_y != 0 || region_w != width ||
                     region_h != height;
        yamd_canvas canvas;
        unsigned char *encoded = NULL;
        size_t encoded_len = 0;

        if (ph > max_h) ph = max_h;
        if (img_cancelled(cancelled, cancel_user)) {
            img_error(err, err_cap, "cancelled");
            goto done;
        }
        if (yamd_canvas_init(&canvas, region_w, ph) != 0) {
            img_error(err, err_cap, "out of memory");
            goto done;
        }
        yamd_render_options_init(&ropts);
        ropts.scale = 1.0;
        ropts.width = content_w;
        ropts.origin_y = (double)source_top;
        ropts.viewport = sliced ? (double)ph : 0.0;
        ropts.draw_text = 1;
        ropts.image_pixels = images ? yamd_image_cache_pixels : NULL;
        ropts.image_ctx = images;
        ropts.glyph_cache = glyphs;
        if (yamd_render_fill_page(&theme, &canvas) != 0 ||
            yamd_render_block(&theme, column,
                              (double)YAMD_IMAGE_EXPORT_PADDING - (double)region_x, 0.0, fonts,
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
            if (yamd_jpeg_encode(canvas.pixels, (uint32_t)region_w, (uint32_t)ph, opt->quality,
                                 &encoded, &encoded_len) != 0) {
                yamd_canvas_free(&canvas);
                img_error(err, err_cap, "cannot encode image");
                goto done;
            }
        } else if (yamd_png_encode(canvas.pixels, (uint32_t)region_w, (uint32_t)ph, opt->quality,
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
