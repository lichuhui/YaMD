#include "core/grapheme.h"
#include "core/grapheme_data.h"
#include "core/utf8.h"

static unsigned char prop_of(uint32_t cp) {
    size_t lo = 0, hi = sizeof k_grapheme_ranges / sizeof k_grapheme_ranges[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < k_grapheme_ranges[mid].lo) hi = mid;
        else if (cp > k_grapheme_ranges[mid].hi) lo = mid + 1;
        else return k_grapheme_ranges[mid].prop;
    }
    return YAMD_GCB_OTHER;
}

static unsigned char incb_of(uint32_t cp) {
    size_t lo = 0, hi = sizeof k_incb_ranges / sizeof k_incb_ranges[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < k_incb_ranges[mid].lo) hi = mid;
        else if (cp > k_incb_ranges[mid].hi) lo = mid + 1;
        else return k_incb_ranges[mid].prop;
    }
    return YAMD_INCB_NONE;
}

static int is_extended_pictographic(uint32_t cp) {
    size_t lo = 0, hi = sizeof k_extended_pictographic / sizeof k_extended_pictographic[0];
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < k_extended_pictographic[mid].lo) hi = mid;
        else if (cp > k_extended_pictographic[mid].hi) lo = mid + 1;
        else return 1;
    }
    return 0;
}

/* UAX #29 rules GB3 to GB13. GB1/GB2 are the ends, GB999 the default. `emoji`
 * is the cluster state: 0 none, 1 = Extended_Pictographic Extend*, 2 = that
 * plus ZWJ. `ri` counts the regional indicators at the end of the cluster. */
static int joins(unsigned char a, unsigned char b, int b_is_pictographic, int emoji, int ri,
                 unsigned char b_incb, int incb_state) {
    if (a == YAMD_GCB_CR && b == YAMD_GCB_LF) return 1;                 /* GB3 */
    if (a == YAMD_GCB_CONTROL || a == YAMD_GCB_CR || a == YAMD_GCB_LF) return 0; /* GB4 */
    if (b == YAMD_GCB_CONTROL || b == YAMD_GCB_CR || b == YAMD_GCB_LF) return 0; /* GB5 */
    if (a == YAMD_GCB_L && (b == YAMD_GCB_L || b == YAMD_GCB_V ||
                            b == YAMD_GCB_LV || b == YAMD_GCB_LVT)) return 1; /* GB6 */
    if ((a == YAMD_GCB_LV || a == YAMD_GCB_V) &&
        (b == YAMD_GCB_V || b == YAMD_GCB_T)) return 1;                 /* GB7 */
    if ((a == YAMD_GCB_LVT || a == YAMD_GCB_T) && b == YAMD_GCB_T) return 1; /* GB8 */
    if (b == YAMD_GCB_EXTEND || b == YAMD_GCB_ZWJ) return 1;            /* GB9 */
    if (b == YAMD_GCB_SPACINGMARK) return 1;                            /* GB9a */
    if (a == YAMD_GCB_PREPEND) return 1;                                /* GB9b */
    if (incb_state == 2 && b_incb == YAMD_INCB_CONSONANT) return 1;     /* GB9c */
    if (emoji == 2 && b_is_pictographic) return 1;                      /* GB11 */
    if (a == YAMD_GCB_RI && b == YAMD_GCB_RI && (ri % 2) == 1) return 1; /* GB12/13 */
    return 0;
}

size_t yamd_grapheme_next(const char *s, size_t len, size_t at) {
    size_t i;
    uint32_t cp;
    int n;
    unsigned char prev_prop, incb;
    int ri, emoji;

    if (at >= len) return len;
    n = yamd_utf8_decode(s, len, at, &cp);
    if (n == 0) return at + 1;   /* an invalid byte stands alone */
    i = at + (size_t)n;
    prev_prop = prop_of(cp);
    incb = incb_of(cp);
    if (incb != YAMD_INCB_CONSONANT) incb = YAMD_INCB_NONE;
    ri = prev_prop == YAMD_GCB_RI ? 1 : 0;
    emoji = is_extended_pictographic(cp) ? 1 : 0;

    while (i < len) {
        uint32_t b;
        int bn = yamd_utf8_decode(s, len, i, &b);
        unsigned char bp, b_incb;
        int b_is_pictographic;
        if (bn == 0) break;
        bp = prop_of(b);
        b_incb = incb_of(b);
        b_is_pictographic = is_extended_pictographic(b);
        if (!joins(prev_prop, bp, b_is_pictographic, emoji, ri, b_incb, incb)) break;
        i += (size_t)bn;

        if (b_incb == YAMD_INCB_CONSONANT) incb = 1;
        else if (b_incb == YAMD_INCB_EXTEND) incb = incb ? incb : 0;
        else if (b_incb == YAMD_INCB_LINKER) incb = incb ? 2 : 0;
        else incb = 0;
        if (bp == YAMD_GCB_RI)
            ri = (prev_prop == YAMD_GCB_RI && (ri % 2) == 1) ? ri + 1 : 1;
        else
            ri = 0;
        if (b_is_pictographic) emoji = 1;
        else if (bp == YAMD_GCB_EXTEND && emoji == 1) emoji = 1;
        else if (bp == YAMD_GCB_ZWJ && emoji == 1) emoji = 2;
        else emoji = 0;
        prev_prop = bp;
    }
    return i;
}

static size_t prev_code_point(const char *s, size_t at) {
    size_t p = at;
    if (p == 0) return 0;
    p--;
    while (p > 0 && ((unsigned char)s[p] & 0xC0) == 0x80) p--;
    return p;
}

size_t yamd_grapheme_prev(const char *s, size_t len, size_t at) {
    size_t base, p;
    int rounds = 0;

    if (at == 0) return 0;
    if (at > len) at = len;
    base = at;
    for (;;) {
        size_t e;
        int first = 1;
        p = base;
        while (p < at) {
            e = yamd_grapheme_next(s, len, p);
            if (e == at) return p;
            if (e > at) {
                /* p is a boundary and the cluster starting there contains
                 * `at`; a `p` reached from an earlier cluster is exactly the
                 * start we want. */
                if (!first) return p;
                break;
            }
            p = e;
            first = 0;
        }
        if (base == 0) return 0;
        {
            int k;
            for (k = 0; k < 64 && base > 0; k++) base = prev_code_point(s, base);
        }
        if (++rounds > 64) return p;
    }
}

int yamd_grapheme_is_boundary(const char *s, size_t len, size_t at) {
    size_t base, p;
    int rounds;

    if (at > len) return 0;
    if (at == 0 || at == len) return 1;
    base = at;
    for (rounds = 0; rounds < 64; rounds++) {
        int k, first = 1;
        p = base;
        while (p < at) {
            size_t e = yamd_grapheme_next(s, len, p);
            if (e == at) return 1;
            if (e > at) {
                /* p was reached as a cluster end, so at is inside p's cluster;
                 * when p is still the arbitrary base, move the window back. */
                if (!first) return 0;
                break;
            }
            p = e;
            first = 0;
        }
        if (base == 0) return 0;
        for (k = 0; k < 64 && base > 0; k++) base = prev_code_point(s, base);
    }
    return 0;
}
