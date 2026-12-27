/* Small text scans: line counting, newline style detection and column
 * reporting for the status bar and the benchmark. They remain linear on
 * purpose; the document's reusable line index lives in core/doc.c
 * (docs/04 §4.4.1). A break is CRLF, LF or CR in all of them.
 */
#ifndef YAMD_CORE_TEXT_UTIL_H
#define YAMD_CORE_TEXT_UTIL_H

#include <stddef.h>

#include "core/doc.h"

/* Counts lines as an editor shows them: a final break does not open a new
 * line, so "a\n" is 1 line and "" is 1 line. */
int yamd_text_line_count(const char *text, size_t len);

/* The style that appears most often in the text; LF on a tie or no newline. */
yamd_eol yamd_text_detect_eol(const char *text, size_t len);

/* 1-based line and column of a byte offset; the column counts characters. */
void yamd_text_line_col(const char *text, size_t len, size_t offset, int *line, int *col);

/* FR-FIND-004 document/selection statistics. Counting conventions:
 * - `chars`: Unicode code points after newline normalization (each CRLF or
 *   lone CR counts as one '\n' code point, so one logical line break is one
 *   character; a CJK character is one character, not three bytes). Invalid
 *   UTF-8 bytes each count as one code point.
 * - `chars_no_space`: code points other than whitespace (space, tab, CR, LF,
 *   vertical tab, form feed and Unicode space/line separators).
 * - `words`: each CJK ideograph / kana / Hangul syllable code point is one word
 *   (U+3040..30FF, U+3400..4DBF, U+4E00..9FFF, U+F900..FAFF, U+AC00..D7A3 and
 *   supplementary CJK U+20000..2FA1F; U+3000..303F punctuation is not a word).
 *   A run of Latin letters (ASCII or accented) and digits is one word; a single
 *   apostrophe (' or ’) or hyphen between two letters/digits stays inside the
 *   word ("don't", "state-of-the-art"), while punctuation and whitespace split
 *   words and separate Latin runs from adjacent CJK characters.
 * - `lines`: logical lines with CRLF/LF/CR breaks; len == 0 gives 0 lines, a
 *   final line break does not add an empty trailing line ("a\n" is 1 line,
 *   "a\n\n" is 2 lines), matching yamd_text_line_count except for len == 0.
 * - `reading_minutes`: words / effective_wpm. */
typedef struct yamd_text_stats {
    size_t words;
    size_t chars;
    size_t chars_no_space;
    size_t lines;
    double reading_minutes;
} yamd_text_stats;

/* Counts `text`[0..len). `wpm <= 0` selects 400 words/minute; positive values
 * are clamped to [50, 2000]. Returns 0 without touching `*out` when `out` is
 * NULL or `text` is NULL with `len > 0`; otherwise writes all fields and
 * returns 1. */
int yamd_text_count_stats(const char *text, size_t len, int wpm, yamd_text_stats *out);

/* Same statistics for `doc`: when `selection_only` is non-zero and the
 * document has a non-empty selection, counts that selection [a, b); otherwise
 * counts the whole document. Returns 0 (leaving `*out` unchanged) when `doc`
 * or `out` is NULL. */
int yamd_text_stats_doc(const yamd_doc *doc, int selection_only, int wpm, yamd_text_stats *out);

#endif /* YAMD_CORE_TEXT_UTIL_H */
