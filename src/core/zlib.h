/* Zlib stream writer shared by PNG encoding (core/png) and PDF page content
 * streams (service/pdf): RFC 1950 header/Adler-32 around one RFC 1951
 * DEFLATE stream. Effort 0 writes stored blocks; effort 1..100 writes one
 * fixed-Huffman block with greedy LZ77 matches (longer hash chains as effort
 * rises). The output always decompresses to exactly the input bytes. */
#ifndef YAMD_CORE_ZLIB_H
#define YAMD_CORE_ZLIB_H

#include <stddef.h>

/* Compresses `raw` (length `len`) into a malloc'd zlib stream in `*out` with
 * its length in `*out_len`. Returns 0 on success, -1 on allocation failure or
 * invalid arguments (no output is left behind). */
int yamd_zlib_compress(const unsigned char *raw, size_t len, int effort,
                       unsigned char **out, size_t *out_len);

#endif /* YAMD_CORE_ZLIB_H */
