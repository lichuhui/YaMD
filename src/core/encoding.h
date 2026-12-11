/* File encodings (docs/04 §4.7, NFR-COMPAT-008): the buffer is always UTF-8;
 * this module converts from and to the encoding the file was opened with.
 *
 * POSIX uses iconv; Windows uses the Win32 code-page API (CP 54936, 950, 932).
 * Both convert strictly: an invalid sequence or an unmappable character is a
 * failure, never a replacement. That is what makes the open/save round trip
 * byte-for-byte for a document that was not edited.
 */
#ifndef YAMD_CORE_ENCODING_H
#define YAMD_CORE_ENCODING_H

#include <stddef.h>

typedef enum yamd_encoding {
    YAMD_ENC_UTF8 = 0,
    YAMD_ENC_GB18030,
    YAMD_ENC_BIG5,
    YAMD_ENC_SHIFT_JIS
} yamd_encoding;

const char *yamd_encoding_name(yamd_encoding encoding);

/* Decodes `in` to UTF-8; allocates `*out` (NUL-terminated) and sets
 * `*out_len`. Returns false on an invalid sequence or out of memory. */
int yamd_encoding_decode(yamd_encoding encoding, const char *in, size_t in_len,
                         char **out, size_t *out_len);

/* Encodes UTF-8 to `encoding`; allocates `*out` (NUL-terminated) and sets
 * `*out_len`. Returns false when a character has no mapping. */
int yamd_encoding_encode(yamd_encoding encoding, const char *utf8, size_t len,
                         char **out, size_t *out_len);

/* Test seam: the allocation after `n` successful ones in encoding.c fails
 * once. -1 disables it. The product never calls this. */
void yamd_encoding_test_fail_alloc_after(int n);

#if defined(_WIN32)
/* Test seam: the Win32 conversion call after `n` successful ones fails once.
 * -1 disables it. The product never calls this. */
void yamd_encoding_test_fail_winapi_after(int n);
#endif

#endif /* YAMD_CORE_ENCODING_H */
