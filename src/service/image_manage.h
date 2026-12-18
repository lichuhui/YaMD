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
#include "service/image.h"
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

/* Same, with an explicit base directory for relative destinations: when a
 * document's front matter sets `typora-root-url`, relative destinations are
 * written from that root (FR-IMG-006). */
int yamd_image_markdown_path_from(const char *base_dir, const char *target_path,
                                  const yamd_settings *settings, char *out, size_t cap);

/* The folder a COPIED picture goes into given the document path and settings:
 * the configured `image_folder` (resolved against the document folder when
 * relative) or `<document folder>/assets`. Returns 1 on success. */
int yamd_image_target_folder(const char *doc_path, const yamd_settings *settings, char *out,
                             size_t cap);

/* ---- typora-root-url (FR-IMG-006) --------------------------------------- */

/* Reads `key` from a closed YAML front matter block at the very start of
 * `src[0,len)` (opening `---` line, closed by `---` or `...`). Surrounding
 * whitespace and matching quotes around the value are trimmed. Returns 1 when
 * the key is present and its value fits `out`, 0 otherwise (`out` is then an
 * empty string). Shared by the image and export front matter readers. */
int yamd_doc_front_matter_get(const char *src, size_t len, const char *key, char *out,
                              size_t cap);

/* Reads `typora-root-url` from YAML front matter at the very start of
 * `src[0,len)` (opening `---` line, closed by `---` or `...`). Whitespace and
 * matching single/double quotes around the value are trimmed. Returns 1 when
 * the key is present and non-empty, with the value copied to `out`. */
int yamd_image_root_url(const char *src, size_t len, char *out, size_t cap);

/* Joins the document's folder and the root URL into the base directory that
 * relative image destinations resolve against. A relative root or a leading
 * `/` is document-relative; a drive-letter or UNC path is used as is. An empty
 * root gives the document folder. Returns 0 only when there is no document
 * path and no root (the caller falls back to the working directory). */
int yamd_image_base_dir(const char *doc_path, const char *root_url, char *out, size_t cap);

/* Sets `typora-root-url` in the document's front matter in one undo
 * transaction; a NULL/empty `value` removes the key (and the whole front
 * matter block when nothing else remains). Returns 1 when the document
 * changed, 0 when it already had the requested state or the value is invalid. */
int yamd_image_set_root_url(yamd_doc *doc, const char *value);

/* ---- per-document image settings (FR-IMG-002) --------------------------- */

/* Front matter overrides for image insertion/path style. A flag `*_set` says
 * that key is present in the document's YAML front matter and wins over the
 * global yamd_settings; absent keys inherit the global value. Recognized keys:
 *   yamd-image-rule: keep | copy | upload
 *   typora-copy-images-to: <folder>      (empty string means <doc>/assets)
 *   yamd-image-relative-path: true | false
 *   yamd-image-dot-prefix: true | false
 * Invalid/unrecognized values are ignored (treated as absent). */
typedef struct yamd_image_doc_settings {
    int rule_set;
    int rule; /* YAMD_IMAGE_KEEP / COPY / UPLOAD */
    int folder_set;
    char folder[1024];
    int relative_set;
    int relative;
    int dot_prefix_set;
    int dot_prefix;
} yamd_image_doc_settings;

/* Reads the document's front matter overrides into `out` (zeroed first).
 * Returns 1 when a closed front matter block was found (even with no
 * overrides), 0 otherwise. */
int yamd_image_doc_settings_read(const char *src, size_t len, yamd_image_doc_settings *out);

/* Copies `global` to `out`, then applies any document overrides from the
 * document text `src[0,len)`. */
void yamd_image_effective_settings(const yamd_settings *global, const char *src, size_t len,
                                   yamd_settings *out);

/* Writes the given overrides into the document's front matter in one undo
 * transaction: a `*_set` field writes/updates its key, a clear field removes
 * it. Other front matter lines (e.g. typora-root-url, title) are preserved;
 * clearing the last keys removes an otherwise empty block. Returns 1 when the
 * document changed, 0 when it already matched (or nothing was present to
 * clear), and -1 for invalid input or allocation/edit failure. */
int yamd_image_set_doc_settings(yamd_doc *doc, const yamd_image_doc_settings *settings);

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

/* Like yamd_image_prepare with an explicit destination base directory for the
 * Markdown path (the root-url-aware base; NULL keeps the document folder). */
int yamd_image_prepare_with_base(const char *doc_path, const char *base_dir,
                                 const char *source_path, const unsigned char *data, size_t len,
                                 const char *name_hint, const yamd_settings *settings,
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

typedef struct yamd_image_reloc_report {
    int copied;     /* files copied into the target folder */
    int moved;      /* files moved (copied, then the source removed) */
    int skipped;    /* referenced local files that do not exist (left untouched) */
    int rewritten;  /* document destinations rewritten */
    int downloaded; /* remote images downloaded into the target folder */
    int failed;     /* remote images that could not be fetched or were not images */
} yamd_image_reloc_report;

/* "Move or copy all images" (FR-IMG-007): relocates every existing local
 * picture referenced by the document (Markdown images and raw <img> tags,
 * duplicate references to one file counted once) into `target_dir`, choosing a
 * free name when a different file is already there, and rewrites each
 * destination relative to `base_dir` in one undo transaction. A file already
 * in `target_dir` is not copied/moved. Remote destinations and missing files
 * are skipped; with `move` non-zero the source is removed only after its copy
 * is written. Returns 1 on success (report filled), 0 on failure with `err`
 * set. */
int yamd_image_relocate_all(yamd_doc *doc, const char *doc_path, const char *base_dir,
                            const char *target_dir, int move, const yamd_settings *settings,
                            yamd_image_reloc_report *report, char *err, size_t err_cap);

/* Like yamd_image_relocate_all, and also downloads referenced remote http(s)
 * images into `target_dir` when settings->remote_images is enabled: each unique
 * URL is fetched once (through `fetch`, or the built-in WinHTTP fetcher when
 * NULL), its format is sniffed from the bytes for the extension, a collision
 * gets a free suffix, and the destination is rewritten relative to `base_dir`
 * in the same undo transaction. A remote fetch failure or non-image response is
 * skipped and counted in report->failed (the rest of the operation continues).
 * Local move semantics do not apply to downloaded remote files. */
int yamd_image_relocate_all_ex(yamd_doc *doc, const char *doc_path, const char *base_dir,
                               const char *target_dir, int move, const yamd_settings *settings,
                               yamd_image_fetch_fn fetch, void *fetch_user,
                               yamd_image_reloc_report *report, char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IMAGE_MANAGE_H */
