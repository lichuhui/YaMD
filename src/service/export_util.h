/* Shared helpers for the office/eBook exporters (FR-IO-004): XML escaping,
 * unsafe URL filtering and plain-text extraction for titles/alt text. */
#ifndef YAMD_SERVICE_EXPORT_UTIL_H
#define YAMD_SERVICE_EXPORT_UTIL_H

#include <stddef.h>

struct yamd_md_node;
struct yamd_md_buf;

/* Appends `s` with XML entities escaped. `attr` also escapes double/single
 * quotes (for attribute values); otherwise only & < > are escaped. */
void yamd_export_xml_escape(struct yamd_md_buf *out, const char *s, size_t len, int attr);

/* Returns 1 when `url` has no executable scheme (javascript:, vbscript:,
 * data: after optional leading whitespace/control characters). Empty URLs
 * return 0. */
int yamd_export_url_safe(const char *url);

/* Appends the visible plain text of `node`'s inline subtree to `out` (text
 * and code leaves, spaces for soft breaks, newlines for hard breaks). */
void yamd_export_plain_text(const struct yamd_md_node *node, struct yamd_md_buf *out);

typedef struct yamd_export_image_data {
    unsigned char *data;
    size_t size;
    char ext[8];
    const char *mime;
    unsigned width;
    unsigned height;
} yamd_export_image_data;

/* Loads a local (non-URL-scheme, non-data) raster image resolved against
 * `base_dir`, percent-decoding the path and stripping query/fragment.
 * Supports PNG, JPEG, GIF, WebP and BMP by magic bytes. Returns 1 on success
 * (caller frees via `yamd_export_image_data_free`), 0 otherwise. */
int yamd_export_load_local_image(const char *base_dir, const char *url,
                                 yamd_export_image_data *img);
void yamd_export_image_data_free(yamd_export_image_data *img);

#endif /* YAMD_SERVICE_EXPORT_UTIL_H */
