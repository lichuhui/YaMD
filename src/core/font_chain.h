/* The font chain: which face draws which character, and what happens when none
 * does (docs/06 §6.5.4, TC-LAY-003).
 *
 * A chain is an ordered list of faces plus the rule that a character goes to the
 * first face that has a glyph for it. That is the whole of fallback: no
 * per-script table, no coverage negotiation. A chain built as "Latin, then CJK,
 * then emoji" gives a mixed line one glyph from each, in order, and the numbers
 * come from each face's own `hmtx`.
 *
 * The chain does not own its faces. A face is expensive (a whole file) and is
 * shared by every chain that names it, so freeing a chain frees the list and
 * nothing else; the caller who loaded a face frees it once, after the chains.
 *
 * A character no face covers is counted, not substituted. The count is the
 * whole point: "no missing glyphs" is the acceptance criterion for TC-LAY-003,
 * and it can only be asserted if something counts the misses. Drawing .notdef
 * as a tofu box is a decision for the renderer, which can ask
 * yamd_font_chain_lookup and see the NULL.
 */
#ifndef YAMD_CORE_FONT_CHAIN_H
#define YAMD_CORE_FONT_CHAIN_H

#include <stddef.h>
#include <stdint.h>

#include "core/font_file.h"

typedef struct yamd_font_chain yamd_font_chain;

/* An empty chain. Faces are added in priority order; the first one added is the
 * primary, and its vertical metrics set the line height. */
yamd_font_chain *yamd_font_chain_new(void);
void yamd_font_chain_free(yamd_font_chain *chain);

/* Appends a face. Borrowed, not owned. Adding the same face twice is allowed
 * and pointless, which is the caller's business, not something to guard. */
int yamd_font_chain_add(yamd_font_chain *chain, const yamd_face *face);

/* Appends every face in a font file. A file that does not parse adds nothing and
 * the return value says so, because "this font failed to load" is information a
 * user needs and a silent skip is not. */
int yamd_font_chain_add_file(yamd_font_chain *chain, const char *path);

int yamd_font_chain_count(const yamd_font_chain *chain);

/* The face at `index`, or NULL when out of range. Background jobs clone a
 * chain from the view's faces so their lookups touch only their own miss
 * counter. */
const yamd_face *yamd_font_chain_face_at(const yamd_font_chain *chain, int index);

/* The face registered under `family` (case and separators ignored), or NULL.
 * An exact match is what a document's font-family wants: fallback happens per
 * character later, not here. */
const yamd_face *yamd_font_chain_family(const yamd_font_chain *chain, const char *family);

/* The face and glyph index for a code point. Returns 0 and fills in the face
 * and the glyph index when some face has it, 1 when none does (and counts a
 * miss), -1 for a bad argument. */
int yamd_font_chain_lookup(const yamd_font_chain *chain, uint32_t cp, const yamd_face **face,
                           uint32_t *gid);

/* Advance of one code point in points, from whichever face has it. A code point
 * no face has falls back to the primary face's advance for .notdef, so a line's
 * width stays finite and the tofu box has a width. */
double yamd_font_chain_advance(const yamd_font_chain *chain, uint32_t cp, double font_size);

/* Advance of a whole UTF-8 run, walking grapheme clusters so a combining mark
 * costs nothing - the same rule the reference metric uses. */
double yamd_font_chain_advance_utf8(const yamd_font_chain *chain, const char *s, size_t len,
                                    double font_size);

/* Vertical metrics in points, from the primary face. Per-face differences are
 * ignored on purpose: a line's height must not change because a CJK glyph
 * appeared in it, or every row in a mixed paragraph would be a different
 * height. */
double yamd_font_chain_ascent(const yamd_font_chain *chain, double font_size);
double yamd_font_chain_descent(const yamd_font_chain *chain, double font_size);

/* Characters no face covered since the last reset. */
size_t yamd_font_chain_misses(const yamd_font_chain *chain);
void yamd_font_chain_reset_misses(yamd_font_chain *chain);

/* Bumped by every add (each new chain and each added face gets a stamp from one
 * process-wide counter, so two chains never share one). The advance cache in
 * core/font.c keys on it, so a measurement taken before a face was added - or
 * taken with another chain - is not served afterwards. */
unsigned yamd_font_chain_stamp(const yamd_font_chain *chain);

#endif /* YAMD_CORE_FONT_CHAIN_H */
