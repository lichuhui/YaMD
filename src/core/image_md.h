/* Raw HTML <img> tags in the reading model (FR-IMG-005, docs/03 §3.9.4).
 *
 * Typora writes a resized picture as an <img> element: the Markdown image
 * syntax has no place for a width, so dragging a corner rewrites the image as
 * `<img src="..." alt="..." width="..." height="..." />`. This small module is
 * the one parser for that tag shape: the display model asks whether an inline
 * HTML node is a picture, the layout reads the source and explicit size from
 * it, and the editor rewrites the width/height attributes when a drag ends.
 */
#ifndef YAMD_CORE_IMAGE_MD_H
#define YAMD_CORE_IMAGE_MD_H

#include <stddef.h>

typedef struct yamd_img_tag {
    /* Value ranges inside the tag text (the quotes are excluded). */
    size_t src_start, src_len;
    size_t alt_start, alt_len;
    int has_width, has_height;
    int width, height; /* positive integer points, 0 when absent/invalid */
} yamd_img_tag;

/* Parses one raw HTML tag. Returns 1 when `tag` is an `<img ...>` start tag
 * with a `src` value, 0 otherwise. Attribute names are case-insensitive,
 * values may be double-quoted, single-quoted or unquoted, and a trailing `/`
 * before `>` is accepted. */
int yamd_img_tag_parse(const char *tag, size_t len, yamd_img_tag *out);

/* Finds a standalone `<img ...>` tag filling a block's source range except for
 * surrounding whitespace (a CommonMark HTML block whose whole content is one
 * picture tag). Returns 1 with the exact tag byte range [tag_start, tag_end). */
int yamd_img_tag_block_range(const char *src, size_t start, size_t end, size_t *tag_start,
                             size_t *tag_end);

/* Rewrites an `<img>` tag with `width` and `height` attributes set to decimal
 * integers, keeping every other attribute. Returns a malloc'd NUL-terminated
 * tag (length written to *out_len), or NULL when out of memory. */
char *yamd_img_tag_scale(const char *tag, size_t len, int width, int height, size_t *out_len);

/* Builds `<img src="..." alt="..." width="..." height="..." />` with `"`, `<`
 * and `>` escaped in the attribute values. Returns a malloc'd NUL-terminated
 * tag (length written to *out_len), or NULL when out of memory. */
char *yamd_img_tag_build(const char *src, size_t src_len, const char *alt, size_t alt_len,
                         int width, int height, size_t *out_len);

#endif /* YAMD_CORE_IMAGE_MD_H */
