#include "core/font.h"

#include "core/font_chain.h"
#include "core/grapheme.h"
#include "core/utf8.h"

#if defined(_MSC_VER)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#endif

/* The reference metric in em fractions, so the cache holds values that do not
 * depend on the font size and one table serves every size. */
#define FONT_EM_ASCII 0.5
#define FONT_EM_SPACE 0.25
#define FONT_EM_WIDE 1.0
#define FONT_EM_MONO 0.6

#define FONT_CACHE_SLOTS 512u

/* Direct-mapped and keyed by (code point, monospace flag): a collision evicts
 * the entry and the next query recomputes it. That keeps the table fixed-size
 * and the result exact - the cache is a memo, not a source of truth. */
typedef struct font_cache_entry {
    uint32_t cp;
    unsigned mono;  /* 0 or 1 */
    unsigned stamp; /* the chain's stamp when this was computed, 0 for no chain */
    int used;
    double em;
} font_cache_entry;

static font_cache_entry g_font_cache[FONT_CACHE_SLOTS];
static size_t g_font_lookups;
static size_t g_font_misses;

/* The cache is a process-wide memo, and background export jobs measure with a
 * chain of their own while the UI thread lays out and paints. A tiny spinlock
 * keeps the memo consistent across those threads without pulling a platform
 * lock into the core. */
#if defined(_MSC_VER)
static volatile long g_font_cache_lock;
static void font_cache_lock(void) {
    while (InterlockedCompareExchange((volatile LONG *)&g_font_cache_lock, 1, 0) != 0) {
    }
}
static void font_cache_unlock(void) {
    (void)InterlockedExchange((volatile LONG *)&g_font_cache_lock, 0);
}
#else
static volatile int g_font_cache_lock;
static void font_cache_lock(void) {
    while (__sync_lock_test_and_set(&g_font_cache_lock, 1)) {
    }
}
static void font_cache_unlock(void) { __sync_lock_release(&g_font_cache_lock); }
#endif

static double font_em_compute(uint32_t cp, unsigned mono) {
    if (mono) return FONT_EM_MONO;
    if (cp == ' ') return FONT_EM_SPACE;
    if (cp < 0x80) return FONT_EM_ASCII;
    return FONT_EM_WIDE;
}

/* The advance in em fractions. With a chain the answer comes from a real face,
 * so the cache key has to include which chain - the stamp does that: adding a
 * face bumps it, and an entry computed against the older chain is no longer
 * served. Without that, a document measured before a fallback font was added
 * would keep the tofu widths it was first laid out with. */
static double font_em(const yamd_font_chain *fonts, uint32_t cp, unsigned style) {
    unsigned mono = (style & YAMD_FONT_MONO) ? 1u : 0u;
    unsigned stamp = fonts ? yamd_font_chain_stamp(fonts) : 0u;
    size_t slot = (size_t)(cp ^ (mono ? 0x9e3779b9u : 0u)) % FONT_CACHE_SLOTS;
    font_cache_entry *e = &g_font_cache[slot];
    double em;
    font_cache_lock();
    g_font_lookups++;
    if (e->used && e->cp == cp && e->mono == mono && e->stamp == stamp) {
        em = e->em;
        font_cache_unlock();
        return em;
    }
    g_font_misses++;
    e->cp = cp;
    e->mono = mono;
    e->stamp = stamp;
    e->used = 1;
    /* One em, so the ratio does not depend on the size and one table serves
     * every size. The chain measures at 1 point, which is exactly one em. */
    em = fonts ? yamd_font_chain_advance(fonts, cp, 1.0) : font_em_compute(cp, mono);
    e->em = em;
    font_cache_unlock();
    return em;
}

yamd_font_metrics yamd_font_vertical(const yamd_font_chain *fonts, double font_size) {
    yamd_font_metrics m;
    m.advance = 0.0;
    if (fonts && yamd_font_chain_count(fonts) > 0) {
        m.ascent = yamd_font_chain_ascent(fonts, font_size);
        m.descent = yamd_font_chain_descent(fonts, font_size);
        return m;
    }
    m.ascent = font_size * 0.8;
    m.descent = font_size * 0.2;
    return m;
}

double yamd_font_char_advance(const yamd_font_chain *fonts, uint32_t cp, unsigned style,
                              double font_size) {
    return font_em(fonts, cp, style) * font_size;
}

double yamd_font_advance(const yamd_font_chain *fonts, const char *s, size_t len, unsigned style,
                         double font_size) {
    size_t i = 0;
    double width = 0.0;
    if (!s || !len) return 0.0;
    while (i < len) {
        size_t next = yamd_grapheme_next(s, len, i);
        uint32_t cp = 0;
        int n;
        if (next <= i) next = i + 1;
        n = yamd_utf8_decode(s, len, i, &cp);
        if (n <= 0) {
            /* An invalid byte still takes a cell: the caller lays out whatever
             * was in the file, and dropping bytes would make the caret drift. */
            width += FONT_EM_ASCII * font_size;
        } else {
            /* One cluster, one cell: only the base code point contributes, and
             * the loop steps to the next cluster boundary, so a ZWJ sequence or
             * a combining mark does not multiply the width of what it modifies. */
            width += font_em(fonts, cp, style) * font_size;
        }
        i = next;
    }
    return width;
}

void yamd_font_cache_reset(void) {
    size_t i;
    for (i = 0; i < FONT_CACHE_SLOTS; i++) g_font_cache[i].used = 0;
    g_font_lookups = 0;
    g_font_misses = 0;
}

size_t yamd_font_cache_lookups(void) { return g_font_lookups; }

size_t yamd_font_cache_misses(void) { return g_font_misses; }
