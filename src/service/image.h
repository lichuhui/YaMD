/* Image loading for the reading view (docs/02 FR-002/003, docs/04 §4.9).
 *
 * One cache answers the two questions layout and render ask separately:
 * `size` (from the file header, before pixels exist) and `pixels` (RGBA for
 * the renderer). A local path is resolved against the document directory; a
 * remote http(s) address is downloaded once into the local image cache
 * (`cache/images/<hash>.png`) and from then on is read from disk like any
 * other local picture, so a second open works offline.
 *
 * Only PNG is decoded here: the core has its own decoder (core/png.h). A file
 * or response that is not a PNG is reported as unavailable, which lets the
 * layout draw the alt-text label instead of guessing a size.
 *
 * Remote access is off by default; the caller enables it explicitly
 * (NFR-SEC-001). The network fetch can be replaced for deterministic tests.
 */
#ifndef YAMD_SERVICE_IMAGE_H
#define YAMD_SERVICE_IMAGE_H

#include <stddef.h>

typedef struct yamd_image_cache yamd_image_cache;

/* Fetches `url` into malloc'd bytes. Returns 0 on success, non-zero on failure. */
typedef int (*yamd_image_fetch_fn)(void *user, const char *url, unsigned char **data,
                                   size_t *len);

yamd_image_cache *yamd_image_cache_new(void);
void yamd_image_cache_free(yamd_image_cache *cache);

/* Document directory used to resolve relative local paths. Passing the same
 * value again does nothing; changing it drops the entries that belonged to the
 * previous directory. Returns 1 when the base changed, 0 otherwise. */
int yamd_image_cache_set_base_dir(yamd_image_cache *cache, const char *dir);

/* Overrides the on-disk cache directory (tests use a temporary directory).
 * NULL restores the per-user default under LOCALAPPDATA / XDG_CACHE_HOME. */
void yamd_image_cache_set_cache_dir(yamd_image_cache *cache, const char *dir);

/* Enables or disables downloading remote http(s) images. Off by default. */
void yamd_image_cache_set_remote(yamd_image_cache *cache, int allowed);

/* Downloads the raw bytes of a remote http(s) URL (not rewritten to a PNG
 * variant) through `fetch`, or the built-in WinHTTP fetcher when `fetch` is
 * NULL. Returns 0 on success with a malloc'd buffer in *data and its length in
 * *len (free with free()); non-zero on failure or when `url` is not http(s).
 * The built-in fetcher is Windows-only; other platforms fail without a custom
 * `fetch`. */
int yamd_image_fetch_bytes(const char *url, yamd_image_fetch_fn fetch, void *user,
                           unsigned char **data, size_t *len);

/* Replaces the network fetcher. NULL restores the built-in WinHTTP one
 * (Win32; on other platforms remote download is unavailable). */
void yamd_image_cache_set_fetch(yamd_image_cache *cache, yamd_image_fetch_fn fetch, void *user);

/* The layout's image_size callback: 1 with the header's size, 0 when the
 * picture is missing, unreadable, not a PNG, or remote access is off. */
int yamd_image_cache_size(void *ctx, const char *src, size_t len, double *width, double *height);

/* The renderer's image_pixels callback: 0 with RGBA pixels, -1 when the image
 * cannot be decoded. The pixel buffer stays in the cache. */
int yamd_image_cache_pixels(void *ctx, const char *src, size_t len, const unsigned char **rgba,
                            int *width, int *height);

/* Counters for the report and the tests. */
int yamd_image_cache_fetches(const yamd_image_cache *cache);
int yamd_image_cache_cache_hits(const yamd_image_cache *cache);
int yamd_image_cache_failures(const yamd_image_cache *cache);
int yamd_image_cache_remote_allowed(const yamd_image_cache *cache);

/* The directory remote images are cached in: the explicit override or the
 * per-user default. Fills `out` without creating anything. */
int yamd_image_cache_effective_dir(const yamd_image_cache *cache, char *out, size_t cap);

/* The URL the last fetch actually requested after the PNG-variant rewrite
 * (e.g. shields.io gets `.png`, a GitHub Actions badge maps to shields). The
 * string is owned by the cache. */
const char *yamd_image_cache_last_url(const yamd_image_cache *cache);

/* Maps a remote image address to the address that serves a PNG of it. Known
 * badge services only return SVG at their plain badge URL, so the PNG variant
 * is requested instead; every other address is copied unchanged. Returns 0
 * when `out` is too small or an argument is missing. */
int yamd_image_cache_png_url(const char *url, char *out, size_t cap);

#endif /* YAMD_SERVICE_IMAGE_H */
