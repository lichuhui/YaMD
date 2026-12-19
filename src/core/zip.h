/* Minimal ZIP archive writer (docs/06 §6.5.10).
 *
 * Writes stored (uncompressed, method 0) entries with UTF-8 names, local
 * headers, a central directory and an end-of-central-directory record. Stored
 * entries are what ODF and ePub require for their first `mimetype` member and
 * are valid in OOXML packages as well; no deflate encoder is needed and the
 * bytes stay deterministic. */
#ifndef YAMD_CORE_ZIP_H
#define YAMD_CORE_ZIP_H

#include <stddef.h>

typedef struct yamd_zip yamd_zip;

/* Creates an empty archive. Returns NULL when out of memory. */
yamd_zip *yamd_zip_create(void);

/* Appends one stored entry. `name` must be a non-empty relative path, unique in
 * the archive, and at most 65535 bytes long; `data` may be NULL when `len` is
 * 0. Returns 1 on success, 0 on invalid arguments, duplicate name, limit
 * overflow or out of memory. */
int yamd_zip_add(yamd_zip *zip, const char *name, const void *data, size_t len);

/* Serialises the archive into a malloc'd buffer (`*out`, length in `*out_len`),
 * NUL-terminated for convenience. The archive holds at most 65535 entries and
 * 4 GiB of offsets/sizes. Returns 1 on success, 0 on failure. */
int yamd_zip_finish(yamd_zip *zip, unsigned char **out, size_t *out_len);

/* Frees the archive and any entries added to it. */
void yamd_zip_free(yamd_zip *zip);

#endif /* YAMD_CORE_ZIP_H */
