/* Shared helpers for the plain-text importers (reStructuredText, Org,
 * MediaWiki, DokuWiki, Textile): HTML entity decoding, Markdown escaping,
 * code spans, links/images and block separation. */
#ifndef YAMD_SERVICE_IMPORT_COMMON_H
#define YAMD_SERVICE_IMPORT_COMMON_H

#include <stddef.h>

#include "core/md.h"

void yamd_import_error(char *err, size_t cap, const char *fmt, ...);

/* Next line in `s[0..len)` starting at `pos`: sets `*line_start`/`*line_len`
 * (without the line terminator; CR of CRLF excluded) and returns the start of
 * the following line (len when done). */
size_t yamd_import_line(const char *s, size_t len, size_t pos, size_t *line_start,
                        size_t *line_len);

/* Decodes HTML entities in `s[0..len)` into raw bytes (no escaping). */
void yamd_import_plain(yamd_md_buf *out, const char *s, size_t len);

/* Decodes HTML entities and escapes Markdown inline punctuation so plain
 * source text stays plain text. */
void yamd_import_text(yamd_md_buf *out, const char *s, size_t len);

/* Appends a Markdown code span holding `s` (entities decoded; fence length
 * exceeds any backtick run inside). */
void yamd_import_code_span(yamd_md_buf *out, const char *s, size_t len);

/* Appends `[label](url)` (or just the label when the URL scheme is unsafe);
 * entities are decoded in both parts and the label is inline-escaped. */
void yamd_import_link(yamd_md_buf *out, const char *label, size_t label_len, const char *url,
                      size_t url_len);

/* Appends `![alt](url)` with the same safety rules; unsafe URLs produce the
 * alt text only. */
void yamd_import_image(yamd_md_buf *out, const char *alt, size_t alt_len, const char *url,
                       size_t url_len);

/* Trims trailing spaces/tabs. */
void yamd_import_trim_right(yamd_md_buf *out);

/* Ends the current block: trims trailing whitespace/newlines and appends a
 * blank line when the buffer is non-empty. */
void yamd_import_finish_block(yamd_md_buf *out);

/* Appends a fenced code block with `lang` (may be empty) and `body` lines. */
void yamd_import_code_block(yamd_md_buf *out, const char *lang, size_t lang_len, const char *body,
                            size_t body_len);

#endif /* YAMD_SERVICE_IMPORT_COMMON_H */
