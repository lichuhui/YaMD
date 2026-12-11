/* Grapheme cluster boundaries (UAX #29): the unit the caret, Backspace and
 * word movement use (docs/04 §4.4.1, docs/06 TC-TXT-004). The property ranges
 * come from Unicode 17.0.0; see core/grapheme_data.h.
 */
#ifndef YAMD_CORE_GRAPHEME_H
#define YAMD_CORE_GRAPHEME_H

#include <stddef.h>

/* The offset one grapheme cluster after `at`; len when at or beyond the end.
 * `at` must be a cluster boundary. */
size_t yamd_grapheme_next(const char *s, size_t len, size_t at);

/* The offset of the cluster boundary before `at`; 0 when at is 0. When `at`
 * is inside a cluster (not a boundary), this returns that cluster's start. */
size_t yamd_grapheme_prev(const char *s, size_t len, size_t at);

/* True when `at` is a grapheme cluster boundary (invariant I8). */
int yamd_grapheme_is_boundary(const char *s, size_t len, size_t at);

#endif /* YAMD_CORE_GRAPHEME_H */
