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

/* ---- ZIP reader (FR-IO-006: DOCX and ePub import) ----------------------
 *
 * Reads the central directory of an existing archive and extracts entries
 * stored either uncompressed (method 0) or deflated (method 8, raw DEFLATE
 * through core/inflate). The archive bytes are borrowed and must stay alive
 * while the reader is used. Encrypted or ZIP64 archives are rejected. */
typedef struct yamd_zip_reader yamd_zip_reader;

/* Opens an archive; returns NULL when the EOCD/central directory is invalid,
 * truncated, encrypted, ZIP64 or out of memory. */
yamd_zip_reader *yamd_zip_reader_open(const unsigned char *data, size_t len);
void yamd_zip_reader_close(yamd_zip_reader *reader);
int yamd_zip_reader_count(const yamd_zip_reader *reader);
const char *yamd_zip_reader_name(const yamd_zip_reader *reader, int index);
/* Extracts entry `index` into a malloc'd NUL-terminated buffer (`*out`,
 * length in `*out_len`). Verifies the local header, uncompressed size and
 * CRC32. Returns 1 on success, 0 on failure. */
int yamd_zip_reader_extract(const yamd_zip_reader *reader, int index, unsigned char **out,
                            size_t *out_len);
/* Extracts the entry named `name`; returns 0 when no such entry exists or
 * extraction fails. */
int yamd_zip_reader_read(const yamd_zip_reader *reader, const char *name, unsigned char **out,
                         size_t *out_len);

#endif /* YAMD_CORE_ZIP_H */
