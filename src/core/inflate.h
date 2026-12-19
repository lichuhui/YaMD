/* Raw DEFLATE (RFC 1951) decompressor for ZIP members (FR-IO-006).
 *
 * Supports stored, fixed-Huffman and dynamic-Huffman blocks, the full LZ77
 * length/distance tables and overlapping copies. The returned buffer is
 * malloc'd and NUL-terminated; `*out_len` excludes the terminator. Returns 1
 * on success, 0 on malformed input, truncated data, unsupported back-reference
 * or out of memory. */
#ifndef YAMD_CORE_INFLATE_H
#define YAMD_CORE_INFLATE_H

#include <stddef.h>

int yamd_inflate_raw(const unsigned char *in, size_t len, unsigned char **out, size_t *out_len);

#endif /* YAMD_CORE_INFLATE_H */
