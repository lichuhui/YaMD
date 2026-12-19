/* See glyph_cache.h for why this exists and what its key is. */
#include "core/glyph_cache.h"

#include <stdlib.h>
#include <string.h>

#include "core/font_chain.h"
#include "core/font_file.h"

typedef struct glyph_entry {
    const struct yamd_face *face;
    uint32_t gid;
    double px;
    int pad;
    /* The pixels this cache owns. `pixels == NULL` means "this glyph has
     * nothing to draw", which is remembered so the outline is read once. */
    yamd_bitmap bitmap;
    double origin_x, origin_y;
} glyph_entry;

#define GLYPH_MEMO_SLOTS 512
#define GLYPH_CHAR_SLOTS 512

typedef struct glyph_memo_entry {
    const struct yamd_face *face;
    uint32_t gid;
    double px;
    int pad;
    unsigned long generation;
    yamd_glyph_slot slot;
} glyph_memo_entry;

typedef struct glyph_char_entry {
    const struct yamd_font_chain *fonts;
    unsigned stamp;
    uint32_t cp;
    const struct yamd_face *face;
    uint32_t gid;
} glyph_char_entry;

struct yamd_glyph_cache {
    glyph_entry *slots; /* open addressing, capacity is a power of two */
    int capacity;
    int count;
    size_t bytes;
    size_t budget;
    int misses;
    /* Direct-mapped fronts for the hashed table and the chain's cmap search:
     * both are pure memos, so a collision only costs a normal lookup. The
     * generation changes whenever entries are cleared (their bitmap pixels are
     * released), which drops every glyph memo at once. */
    glyph_memo_entry memo[GLYPH_MEMO_SLOTS];
    glyph_char_entry chars[GLYPH_CHAR_SLOTS];
    unsigned long generation;
};

#define GLYPH_INITIAL_CAPACITY 512
#define GLYPH_MAX_CAPACITY 32768

/* The three properties of a glyph that decide its pixels, mixed into one word.
 * A collision only costs a comparison, so a cheap mix is enough; what it must
 * not do is ignore a component, which would return another glyph's pixels. */
static uint64_t glyph_hash(const struct yamd_face *face, uint32_t gid, double px, int pad) {
    uint64_t bits = 0;
    uint64_t h = (uint64_t)(uintptr_t)face;
    memcpy(&bits, &px, sizeof bits);
    h ^= bits + 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t)gid * 0xC2B2AE3D27D4EB4Full;
    h ^= (uint64_t)(unsigned)pad * 0x165667B19E3779F9ull;
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    return h;
}

/* Finds the slot holding (face, gid, px, pad), or the empty slot where it
 * belongs. The caller keeps at least one slot free, which `make_room`
 * guarantees: a full table would make this loop run forever. */
static glyph_entry *find_slot(glyph_entry *slots, int capacity, const struct yamd_face *face,
                              uint32_t gid, double px, int pad) {
    uint64_t mask = (uint64_t)capacity - 1u;
    uint64_t at = glyph_hash(face, gid, px, pad) & mask;
    for (;;) {
        glyph_entry *entry = &slots[at];
        if (!entry->face) return entry;
        if (entry->face == face && entry->gid == gid && entry->px == px && entry->pad == pad)
            return entry;
        at = (at + 1u) & mask;
    }
}

static void entry_release(glyph_entry *entry) {
    yamd_bitmap_free(&entry->bitmap);
}

/* Drops every entry but keeps the table. Called when the budget is reached: a
 * full cache starts over rather than guessing what to evict. */
static void cache_clear(yamd_glyph_cache *cache) {
    int i;
    cache->generation++;
    for (i = 0; i < cache->capacity; i++) entry_release(&cache->slots[i]);
    memset(cache->slots, 0, sizeof *cache->slots * (size_t)cache->capacity);
    cache->count = 0;
    cache->bytes = 0;
}

/* Rehashes into a table of `capacity` slots. Returns 0 when the allocation
 * failed, in which case the old table is untouched. */
static int cache_rehash(yamd_glyph_cache *cache, int capacity) {
    glyph_entry *slots = (glyph_entry *)calloc((size_t)capacity, sizeof *slots);
    int i;
    if (!slots) return -1;
    for (i = 0; i < cache->capacity; i++) {
        glyph_entry *old = &cache->slots[i];
        if (!old->face) continue;
        *find_slot(slots, capacity, old->face, old->gid, old->px, old->pad) = *old;
    }
    free(cache->slots);
    /* Every glyph memo hands out `&entry->bitmap` inside the old slots array;
     * after a rehash that address is freed even though the bitmap pixels moved
     * with the entry. Dropping the memos keeps a reused glyph from painting
     * through a dangling pointer (a large document crosses the first growth
     * after 384 glyphs). */
    cache->generation++;
    cache->slots = slots;
    cache->capacity = capacity;
    return 0;
}

/* Makes one slot free, growing the table first and starting over when it is
 * already as large as it may get. */
static int cache_make_room(yamd_glyph_cache *cache) {
    if ((cache->count + 1) * 4 <= cache->capacity * 3) return 0;
    if (cache->capacity < GLYPH_MAX_CAPACITY && cache_rehash(cache, cache->capacity * 2) == 0)
        return 0;
    cache_clear(cache);
    return 0;
}

yamd_glyph_cache *yamd_glyph_cache_new(size_t budget_bytes) {
    yamd_glyph_cache *cache = (yamd_glyph_cache *)calloc(1, sizeof *cache);
    if (!cache) return NULL;
    cache->slots = (glyph_entry *)calloc(GLYPH_INITIAL_CAPACITY, sizeof *cache->slots);
    if (!cache->slots) {
        free(cache);
        return NULL;
    }
    cache->capacity = GLYPH_INITIAL_CAPACITY;
    cache->budget = budget_bytes > 0 ? budget_bytes : (size_t)YAMD_GLYPH_CACHE_BUDGET;
    cache->generation = 1;
    return cache;
}

void yamd_glyph_cache_free(yamd_glyph_cache *cache) {
    if (!cache) return;
    cache_clear(cache);
    free(cache->slots);
    free(cache);
}

/* The entry's own bitmap is handed out as a view. The caller must not free it,
 * and must not keep the pointer across another get: growing or emptying the
 * table drops what it points at. */
static void fill_slot(const glyph_entry *entry, yamd_glyph_slot *slot) {
    slot->bitmap = entry->bitmap.pixels ? &entry->bitmap : NULL;
    slot->origin_x = entry->origin_x;
    slot->origin_y = entry->origin_y;
}

int yamd_glyph_cache_get(yamd_glyph_cache *cache, const struct yamd_face *face, uint32_t gid,
                         double px_per_em, int pad, yamd_glyph_slot *slot) {
    glyph_entry *entry;
    yamd_bitmap coverage;
    double origin_x = 0.0, origin_y = 0.0;
    size_t added = 0;
    int rc;

    if (!cache || !slot) return -1;
    memset(&coverage, 0, sizeof coverage);
    slot->bitmap = NULL;
    slot->origin_x = 0.0;
    slot->origin_y = 0.0;
    if (!face) return 0; /* nothing to look up: no ink, and no table touch */

    {
        uint64_t h = glyph_hash(face, gid, px_per_em, pad);
        glyph_memo_entry *m = &cache->memo[h & (GLYPH_MEMO_SLOTS - 1)];
        if (m->face == face && m->gid == gid && m->px == px_per_em && m->pad == pad &&
            m->generation == cache->generation) {
            *slot = m->slot;
            return 0;
        }
    }

    entry = find_slot(cache->slots, cache->capacity, face, gid, px_per_em, pad);
    if (entry->face) {
        uint64_t h = glyph_hash(face, gid, px_per_em, pad);
        fill_slot(entry, slot);
        {
            glyph_memo_entry *m = &cache->memo[h & (GLYPH_MEMO_SLOTS - 1)];
            m->face = face;
            m->gid = gid;
            m->px = px_per_em;
            m->pad = pad;
            m->generation = cache->generation;
            m->slot = *slot;
        }
        return 0;
    }

    /* A miss. Rasterize into a bitmap the cache then owns - no copy - and
     * remember "no ink" as well, so a space does not send the next frame back
     * to the outline. */
    cache->misses++;
    rc = yamd_raster_glyph(face, gid, px_per_em, pad, &coverage, &origin_x, &origin_y);
    if (rc == 0 && coverage.pixels)
        added = (size_t)coverage.width * (size_t)coverage.height;

    /* The table may be rebuilt below, so this happens before the pointer is
     * taken: a cleared or rehashed table invalidates every borrowed bitmap,
     * including the one this call is about to hand out. */
    if (cache->bytes + added > cache->budget) cache_clear(cache);
    cache_make_room(cache);

    entry = find_slot(cache->slots, cache->capacity, face, gid, px_per_em, pad);
    entry->face = face;
    entry->gid = gid;
    entry->px = px_per_em;
    entry->pad = pad;
    entry->origin_x = origin_x;
    entry->origin_y = origin_y;
    if (added) {
        /* Ownership moves from `coverage` to the entry: no copy of the pixels. */
        entry->bitmap = coverage;
        cache->bytes += added;
    } else {
        yamd_bitmap_free(&coverage);
    }
    cache->count++;
    fill_slot(entry, slot);
    {
        uint64_t h = glyph_hash(face, gid, px_per_em, pad);
        glyph_memo_entry *m = &cache->memo[h & (GLYPH_MEMO_SLOTS - 1)];
        m->face = face;
        m->gid = gid;
        m->px = px_per_em;
        m->pad = pad;
        m->generation = cache->generation;
        m->slot = *slot;
    }
    return 0;
}

int yamd_glyph_cache_get_char(yamd_glyph_cache *cache, const struct yamd_font_chain *fonts,
                              uint32_t cp, double px_per_em, int pad, yamd_glyph_slot *slot) {
    glyph_char_entry *c;
    const struct yamd_face *face;
    uint32_t gid = 0;
    unsigned stamp;

    if (!cache || !slot) return -1;
    slot->bitmap = NULL;
    slot->origin_x = 0.0;
    slot->origin_y = 0.0;
    if (!fonts) return 0;
    stamp = yamd_font_chain_stamp(fonts);
    c = &cache->chars[((uintptr_t)fonts >> 4 ^ (uintptr_t)cp * 2654435761u) & (GLYPH_CHAR_SLOTS - 1)];
    if (!(c->fonts == fonts && c->cp == cp && c->stamp == stamp)) {
        if (yamd_font_chain_lookup(fonts, cp, &face, &gid) != 0) {
            face = NULL;
            gid = 0;
        }
        c->fonts = fonts;
        c->stamp = stamp;
        c->cp = cp;
        c->face = face;
        c->gid = gid;
    } else {
        face = c->face;
        gid = c->gid;
    }
    if (!face) return 0;
    return yamd_glyph_cache_get(cache, face, gid, px_per_em, pad, slot);
}

int yamd_glyph_cache_misses(const yamd_glyph_cache *cache) {
    return cache ? cache->misses : 0;
}

size_t yamd_glyph_cache_bytes(const yamd_glyph_cache *cache) {
    return cache ? cache->bytes : 0;
}

int yamd_glyph_cache_entries(const yamd_glyph_cache *cache) {
    return cache ? cache->count : 0;
}
