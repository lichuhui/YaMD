/* Text measurement for the layout kernel (docs/04 §4.4.5, docs/06 §6.5.4).
 *
 * Every entry point takes a font chain (core/font_chain.h) and falls back to
 * the reference metric below when it is NULL. Two paths, one interface: a
 * document in a test measures with the reference metric, the same document in
 * the editor measures with the faces the user installed, and the layout code
 * does not know which it got.
 *
 * The reference metric exists for reproducibility in a process with no fonts -
 * and because a fallback that produces visible numbers is better than one that
 * produces zeroes. One em is the font size:
 *
 *   ASCII           0.5 em per character
 *   space           0.25 em
 *   other code points 1 em
 *   monospace run   0.6 em per character, spaces included
 *
 * A grapheme cluster is given the advance of its base character: a combining
 * mark adds nothing, so "e" followed by U+0301 occupies one cell like "e".
 *
 * The metric is behind this interface on purpose. Swapping in real glyph
 * advances changes numbers in this file and nothing else.
 */
#ifndef YAMD_CORE_FONT_H
#define YAMD_CORE_FONT_H

#include <stddef.h>
#include <stdint.h>

/* Inline style bits carried by a run. They select the face, so they are part
 * of the metric key; decoration-only bits (strike, highlight) are not, and are
 * listed here because the renderer needs them on the box anyway. */
typedef enum yamd_font_style {
    YAMD_FONT_REGULAR = 0,
    YAMD_FONT_BOLD = 1u << 0,
    YAMD_FONT_ITALIC = 1u << 1,
    YAMD_FONT_MONO = 1u << 2
} yamd_font_style;

/* Decoration bits: they do not affect measurement. */
#define YAMD_FONT_STRIKE (1u << 3)
#define YAMD_FONT_UNDERLINE (1u << 4)
#define YAMD_FONT_HIGHLIGHT (1u << 5)
/* A link is a decoration, not a face: the same word in the same font only
 * changes colour, so putting it here keeps the metric cache from splitting on
 * it. The theme resolves it to YAMD_THEME_LINK (core/theme.h). */
#define YAMD_FONT_LINK (1u << 6)
/* A marker shown in the expanded state (docs/03 §3.5): the source bytes of a
 * `**`, a `#`, a fence, laid out as text so the caret can sit in them, drawn in
 * the muted ink. Decoration only - the marker is the face's ordinary glyphs. */
#define YAMD_FONT_MARK (1u << 7)
/* Subscript / superscript: drawn at 0.75x on a shifted baseline. Layout sets
 * run->size and run->y from them; they never select a face. */
#define YAMD_FONT_SUB (1u << 8)
#define YAMD_FONT_SUP (1u << 9)

/* Bits that select a different face. */
#define YAMD_FONT_FACE_MASK (YAMD_FONT_BOLD | YAMD_FONT_ITALIC | YAMD_FONT_MONO)

typedef struct yamd_font_metrics {
    double advance; /* width of the measured run, in points */
    double ascent;  /* above the baseline */
    double descent; /* below the baseline */
} yamd_font_metrics;

struct yamd_font_chain;

/* Vertical extents of a line, in points. The reference metrics are 0.8 em up
 * and 0.2 em down for every face, so the content box of a line is exactly one
 * em tall and the leading is the whole line-height difference. With a chain the
 * numbers come from its primary face.
 *
 * The style is not consulted: a bold CJK face has a slightly larger ascent than
 * the regular one, and honouring that would make rows of mixed text different
 * heights - a line must be as tall as the line, not as tall as its widest
 * glyph's face. */
yamd_font_metrics yamd_font_vertical(const struct yamd_font_chain *fonts, double font_size);

/* Advance of one code point. Correct for any input; a repeated query is served
 * from the cache. With a chain, the character goes to the first face that has a
 * glyph for it - fallback happens here, once, so every caller measures the same
 * way. */
double yamd_font_char_advance(const struct yamd_font_chain *fonts, uint32_t cp, unsigned style,
                              double font_size);

/* Advance of a whole run. Walks grapheme clusters, so a cluster counts once. */
double yamd_font_advance(const struct yamd_font_chain *fonts, const char *s, size_t len,
                         unsigned style, double font_size);

/* Cache counters. The kernel measures every character of every visible block,
 * so the point of the cache is that the number of computed advances stops
 * growing with the amount of text; a test asserts that by measuring the same
 * paragraph twice (docs/06 §6.5.4, the TC-LAY-001 refactor step). */
void yamd_font_cache_reset(void);
size_t yamd_font_cache_lookups(void);
size_t yamd_font_cache_misses(void);

#endif /* YAMD_CORE_FONT_H */
