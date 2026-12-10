/* The text kernel's byte helpers: UTF-8 validation and grapheme boundaries.
 *
 * docs/04 §4.4.1: the buffer holds validated UTF-8 without a BOM, offsets are
 * byte offsets, and no edit ever splits a multi-byte character. M0 needs only
 * the parts the minimum working flow exercises: validating what came from a
 * file, decoding one code point forward, and stepping back one character.
 */
#ifndef YAMD_CORE_UTF8_H
#define YAMD_CORE_UTF8_H

#include <stddef.h>
#include <stdint.h>

/* Decodes the code point at `i`. Returns the number of bytes consumed (1..4),
 * or 0 when the bytes at `i` are not a valid sequence. Invalid bytes are
 * treated as one byte long by everything that steps through a buffer. */
int yamd_utf8_decode(const char *s, size_t len, size_t i, uint32_t *cp);

/* The number of bytes in the character that ends at `i` (1..4); 1 for an
 * invalid or continuation byte on its own. */
int yamd_utf8_prev(const char *s, size_t len, size_t i);

/* True when the whole buffer is valid UTF-8. */
int yamd_utf8_valid(const char *s, size_t len);

/* Appends `cp` to `out` at `*used`; returns the bytes written, 0 when it does
 * not fit or the code point is not a scalar value. */
int yamd_utf8_encode(uint32_t cp, char *out, size_t cap, size_t *used);

/* The number of characters (code points) in a buffer. */
size_t yamd_utf8_count(const char *s, size_t len);

/* The byte offset of the start of line `index` (0 based) in `s`, counting LF
 * only; `len` when the line does not exist. */
size_t yamd_utf8_line_start(const char *s, size_t len, int index);

#endif /* YAMD_CORE_UTF8_H */
