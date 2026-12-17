/* Image insertion and reference management (FR-IMG-002/005/007/008, M6 loops
 * 11-15): copy a pasted or chosen picture into the configured folder, write
 * the document destination (relative or absolute, optional `./` prefix,
 * percent-escaped), find local image references for uploading and rewrite
 * them when an image is renamed.
 */
#ifndef YAMD_SERVICE_IMAGE_MANAGE_H
#define YAMD_SERVICE_IMAGE_MANAGE_H

#include <stddef.h>

#include "core/doc.h"
#include "service/settings.h"

/* Sniffs the picture format from its first bytes and writes its canonical
 * extension (".png", ".jpg", ".gif", ".webp", ".avif", ".bmp", ".svg").
 * Returns 1 and fills `out`, or 0 when the signature is not recognized. */
int yamd_image_format_ext(const unsigned char *data, size_t len, char *out, size_t cap);

/* True when `path` ends with one of the image extensions the decoder takes
 * (case-insensitive). */
int yamd_image_path_is_image(const char *path);

/* Directory part of `path` without the trailing separator; "." for a bare
 * name. Returns 0 when the result does not fit. */
int yamd_image_path_dirname(const char *path, char *out, size_t cap);
int yamd_image_path_is_absolute(const char *path);
int yamd_image_path_equal(const char *a, const char *b);

/* Computes the relative path from `from_dir` to `to_path` using `/`
 * separators (same volume). Returns 1 on success, 0 when the two paths share
 * no common root or input is unusable. */
int yamd_image_path_relative(const char *from_dir, const char *to_path, char *out, size_t cap);

/* Percent-encodes a filesystem path for a Markdown destination, and decodes
 * it back. `escape` encodes spaces, parentheses, `%`, `#`, `?`, `[`, `]`,
 * `"`, `<`, `>`; `unescape` decodes `%HH` sequences into bytes. */
int yamd_image_url_escape(const char *path, char *out, size_t cap);
int yamd_image_url_unescape(const char *url, size_t len, char *out, size_t cap);

/* Reads a whole picture file (up to 64 MiB) / writes bytes creating parent
 * folders. Returns 1 on success, 0 with `err` filled. */
int yamd_image_read_file(const char *path, unsigned char **data, size_t *len, char *err,
                         size_t err_cap);
int yamd_image_write_file(const char *path, const unsigned char *data, size_t len, char *err,
                          size_t err_cap);

/* Computes the destination string an inserted picture gets in the document:
 * relative to the document's folder when `settings->image_path_relative` is on
 * (and the two share a root), with `./` when `settings->image_path_dot_prefix`
 * is on, percent-escaped. Returns 1 on success. */
int yamd_image_markdown_path(const char *doc_path, const char *target_path,
                             const yamd_settings *settings, char *out, size_t cap);

typedef struct yamd_image_prepared {
    char path[1024];    /* the local file on disk (source for keep/upload, copy for copy) */
    char md_path[1024]; /* the destination to write in Markdown (copy/keep rules) */
    char alt[256];      /* alt text derived from the base name stem */
} yamd_image_prepared;

/* Applies the insert rule to a picture given either as a file (`source_path`)
 * or as bytes (`data`,`len`, e.g. clipboard image). KEEP links to the file;
 * COPY (and UPLOAD when there is no source file) stores it in the configured
 * folder (or `<document folder>/assets`) under a free name. The upload rule
 * does not run a command here: it returns the local path the app uploads.
 * Returns 1 on success, 0 with `err` filled. */
int yamd_image_prepare(const char *doc_path, const char *source_path, const unsigned char *data,
                       size_t len, const char *name_hint, const yamd_settings *settings,
                       yamd_image_prepared *out, char *err, size_t err_cap);

/* One local image destination found in a document. */
typedef struct yamd_image_ref {
    size_t start, end; /* source bytes of the destination (Markdown) or src value (HTML) */
    char url[1024];    /* destination as written (raw) */
    char path[1024];   /* normalized file path resolved against the document folder */
    int is_remote;
    int absolute;
    int dot_prefix;
} yamd_image_ref;

typedef struct yamd_image_refs {
    yamd_image_ref *items;
    int count;
} yamd_image_refs;

/* Collects every inline image reference (`![...](dest)` and raw `<img src>`)
 * in `src[0,len)`, resolving local destinations against `doc_dir`. Reference-
 * style Markdown images resolved through a definition have no destination in
 * the tree and are not collected. Returns 1 on success (even with 0 items), 0
 * on allocation/parse failure; free with yamd_image_refs_free. */
int yamd_image_collect_refs(const char *doc_dir, const char *src, size_t len,
                            yamd_image_refs *out);
void yamd_image_refs_free(yamd_image_refs *refs);

/* Rewrites the image at [src_start, src_end) to the given pixel width/height:
 * a Markdown image becomes `<img src="..." alt="..." width="..." height="..." />`
 * and an existing `<img>` tag gets its width/height attributes replaced. One
 * undo transaction. Returns 1 when the document changed. */
int yamd_image_resize_in_doc(struct yamd_doc *doc, size_t src_start, size_t src_end, int width,
                             int height);

#endif /* YAMD_SERVICE_IMAGE_MANAGE_H */
