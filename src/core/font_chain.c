#include "core/font_chain.h"

#include "core/grapheme.h"
#include "core/utf8.h"

#include <stdlib.h>

#if defined(_MSC_VER)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#endif

struct yamd_font_chain {
    const yamd_face **faces;
    int count;
    int capacity;
    size_t misses;
    unsigned stamp;
};

/* Stamps come from one process-wide counter rather than from each chain's own
 * face count: core/font.c caches an advance by (code point, mono, stamp) alone,
 * so two chains that happened to hold the same number of faces would otherwise
 * serve each other's measurements - a fixture face and a system face both with
 * one glyph would disagree on how wide "A" is. Every new chain and every face
 * added gets a stamp no other chain will present again. */
static unsigned next_chain_stamp(void) {
#if defined(_MSC_VER)
    static volatile long counter;
    return (unsigned)InterlockedIncrement(&counter);
#else
    static volatile unsigned counter;
    return __sync_add_and_fetch(&counter, 1u);
#endif
}

yamd_font_chain *yamd_font_chain_new(void) {
    yamd_font_chain *chain = (yamd_font_chain *)calloc(1, sizeof(*chain));
    if (chain) chain->stamp = next_chain_stamp();
    return chain;
}

void yamd_font_chain_free(yamd_font_chain *chain) {
    if (!chain) return;
    free(chain->faces);
    free(chain);
}

int yamd_font_chain_add(yamd_font_chain *chain, const yamd_face *face) {
    if (!chain || !face) return -1;
    if (chain->count == chain->capacity) {
        int next = chain->capacity ? chain->capacity * 2 : 4;
        const yamd_face **faces =
            (const yamd_face **)realloc(chain->faces, (size_t)next * sizeof(*faces));
        if (!faces) return -1;
        chain->faces = faces;
        chain->capacity = next;
    }
    chain->faces[chain->count++] = face;
    chain->stamp = next_chain_stamp();
    return 0;
}

int yamd_font_chain_add_file(yamd_font_chain *chain, const char *path) {
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    int rc;

    if (!chain) return -1;
    if (yamd_face_load_file(path, &face, &status) != 0) return -1;
    rc = yamd_font_chain_add(chain, face);
    /* A chain borrows its faces, so a face that failed to join it has no owner
     * and would leak; freeing it here is the only correct thing to do. */
    if (rc != 0) yamd_face_free(face);
    return rc;
}

int yamd_font_chain_count(const yamd_font_chain *chain) { return chain ? chain->count : 0; }

const yamd_face *yamd_font_chain_face_at(const yamd_font_chain *chain, int index) {
    if (!chain || index < 0 || index >= chain->count) return NULL;
    return chain->faces[index];
}

unsigned yamd_font_chain_stamp(const yamd_font_chain *chain) { return chain ? chain->stamp : 0u; }

const yamd_face *yamd_font_chain_family(const yamd_font_chain *chain, const char *family) {
    int i;
    if (!chain || !family) return NULL;
    for (i = 0; i < chain->count; i++) {
        if (yamd_face_family_is(chain->faces[i], family)) return chain->faces[i];
    }
    return NULL;
}

int yamd_font_chain_lookup(const yamd_font_chain *chain, uint32_t cp, const yamd_face **face,
                           uint32_t *gid) {
    int i;
    if (face) *face = NULL;
    if (gid) *gid = 0;
    if (!chain) return -1;
    for (i = 0; i < chain->count; i++) {
        uint32_t g = yamd_face_glyph(chain->faces[i], cp);
        if (g) {
            if (face) *face = chain->faces[i];
            if (gid) *gid = g;
            return 0;
        }
    }
    /* No face has it. The miss is counted even though nothing is drawn: the
     * count is the only way to tell "this document is fully covered" from "this
     * document has three characters nothing can draw". */
    ((yamd_font_chain *)chain)->misses++;
    return 1;
}

static double face_advance_points(const yamd_face *face, uint32_t gid, double font_size) {
    int upem;
    if (!face) return 0.0;
    upem = yamd_face_units_per_em(face);
    if (upem <= 0) return 0.0;
    return (double)yamd_face_advance(face, gid) * font_size / (double)upem;
}

double yamd_font_chain_advance(const yamd_font_chain *chain, uint32_t cp, double font_size) {
    const yamd_face *face = NULL;
    uint32_t gid = 0;
    if (!chain || chain->count == 0) return 0.0;
    if (yamd_font_chain_lookup(chain, cp, &face, &gid) != 0) {
        /* .notdef of the primary face: a character nothing can draw still takes
         * space, and a width of zero would let a whole string of them collapse
         * into one column - which is worse than wrong, it is invisible. */
        face = chain->faces[0];
        gid = 0;
    }
    return face_advance_points(face, gid, font_size);
}

double yamd_font_chain_advance_utf8(const yamd_font_chain *chain, const char *s, size_t len,
                                    double font_size) {
    size_t i = 0;
    double width = 0.0;

    if (!chain || !s || !len) return 0.0;
    while (i < len) {
        size_t next = yamd_grapheme_next(s, len, i);
        uint32_t cp = 0;
        if (next <= i) next = i + 1;
        if (yamd_utf8_decode(s, len, i, &cp) > 0) {
            width += yamd_font_chain_advance(chain, cp, font_size);
        } else {
            width += yamd_font_chain_advance(chain, '?', font_size);
        }
        i = next;
    }
    return width;
}

/* Points, not rounded to whole points: a 1024-unit em whose ascent is 800 gives
 * 12.5 points at 16, and rounding that to 13 would move the baseline of every
 * line by half a point - a visible drift, and exactly the kind of thing that is
 * invisible in a metric and obvious on screen. */
double yamd_font_chain_ascent(const yamd_font_chain *chain, double font_size) {
    int upem;
    if (!chain || chain->count == 0) return 0.0;
    upem = yamd_face_units_per_em(chain->faces[0]);
    if (upem <= 0) return 0.0;
    return (double)yamd_face_ascent(chain->faces[0]) * font_size / (double)upem;
}

double yamd_font_chain_descent(const yamd_font_chain *chain, double font_size) {
    int upem;
    if (!chain || chain->count == 0) return 0.0;
    upem = yamd_face_units_per_em(chain->faces[0]);
    if (upem <= 0) return 0.0;
    return (double)yamd_face_descent(chain->faces[0]) * font_size / (double)upem;
}

size_t yamd_font_chain_misses(const yamd_font_chain *chain) { return chain ? chain->misses : 0u; }

void yamd_font_chain_reset_misses(yamd_font_chain *chain) {
    if (chain) chain->misses = 0;
}
