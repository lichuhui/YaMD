/* Rasterized glyphs, kept across frames (docs/06 TC-LAY-013, docs/05 NFR-PERF-017).
 *
 * A frame redraws every glyph of the visible screen. Without a cache that is
 * 4x4 coverage sampling per pixel per glyph per frame, from the outline, which
 * measured 12 ms for a 1080x720 window - three quarters of the 16.7 ms budget
 * spent recomputing the same outlines. The outlines did not change: what a
 * glyph looks like depends on the face, the glyph id and the pixel size, and a
 * scrolled frame changes none of them.
 *
 * **The key is exact, not rounded.** A cache keyed on "the nearest half pixel"
 * would answer with coverage rasterized at a different size than the caller
 * asked for, and the text would be drawn at the wrong width - a bug the pixels
 * would show and the boxes would not. Sizes here come from layout options and
 * the device scale, so there is one size per style in a session, not a
 * continuum.
 *
 * **A full cache is emptied, not patched.** There is no eviction ordering here:
 * when an insert would exceed the budget the table is dropped and refilled by
 * the frame that is running. A screenful is a few hundred kilobytes, so the
 * budget is never reached in normal reading; reaching it means the caller is
 * drawing something unusual, and starting over is both correct and simple.
 *
 * **A bitmap here is borrowed.** The cache owns the pixels and hands them out
 * with `const`; a caller that freed one would leave the next frame reading
 * released memory. Inserting may invalidate every pointer, so a caller keeps a
 * pointer only for as long as it takes to composite it.
 */
#ifndef YAMD_CORE_GLYPH_CACHE_H
#define YAMD_CORE_GLYPH_CACHE_H

#include <stddef.h>
#include <stdint.h>

#include "core/raster.h"

#ifdef __cplusplus
extern "C" {
#endif

struct yamd_face;
struct yamd_font_chain;

typedef struct yamd_glyph_cache yamd_glyph_cache;

/* `budget_bytes` bounds the coverage pixels, not the bookkeeping; <= 0 uses
 * YAMD_GLYPH_CACHE_BUDGET. */
#define YAMD_GLYPH_CACHE_BUDGET (4u * 1024u * 1024u)

yamd_glyph_cache *yamd_glyph_cache_new(size_t budget_bytes);
void yamd_glyph_cache_free(yamd_glyph_cache *cache);

typedef struct yamd_glyph_slot {
    const yamd_bitmap *bitmap; /* borrowed; NULL when the glyph has no ink */
    double origin_x;
    double origin_y;
} yamd_glyph_slot;

/* The coverage for one glyph at `px_per_em` pixels, rasterized on the first
 * request and remembered afterwards. `pad` must be the same on every call for a
 * given (face, gid, size): it is part of what the pixels are.
 *
 * Returns 0 and fills `slot`; `slot->bitmap` is NULL for a glyph with nothing
 * to draw (a space, a face without outlines), which is a hit too - asking again
 * must not go back to the outline. Returns -1 on allocation failure. */
int yamd_glyph_cache_get(yamd_glyph_cache *cache, const struct yamd_face *face, uint32_t gid,
                         double px_per_em, int pad, yamd_glyph_slot *slot);

/* The same lookup starting from a code point: the chain's face/glyph lookup
 * and the glyph table are both memoized for the duration of the cache, because
 * a frame asks for the same hand of characters hundreds of times. Returns the
 * same values as yamd_glyph_cache_get; a code point no face covers is a hit
 * with a NULL bitmap. */
int yamd_glyph_cache_get_char(yamd_glyph_cache *cache, const struct yamd_font_chain *fonts,
                              uint32_t cp, double px_per_em, int pad, yamd_glyph_slot *slot);

/* Counters, for the tests and the report: how many times the outline was read,
 * and how many bytes are held. */
int yamd_glyph_cache_misses(const yamd_glyph_cache *cache);
size_t yamd_glyph_cache_bytes(const yamd_glyph_cache *cache);
int yamd_glyph_cache_entries(const yamd_glyph_cache *cache);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_GLYPH_CACHE_H */
