#include "core/caret_set.h"

#include <stdlib.h>
#include <string.h>

static size_t range_lo(const yamd_caret_range *r) {
    return r->anchor < r->caret ? r->anchor : r->caret;
}

static size_t range_hi(const yamd_caret_range *r) {
    return r->anchor < r->caret ? r->caret : r->anchor;
}

static int range_less(const yamd_caret_range *a, const yamd_caret_range *b) {
    size_t alo = range_lo(a), blo = range_lo(b);
    if (alo != blo) return alo < blo;
    return range_hi(a) < range_hi(b);
}

static int range_same(const yamd_caret_range *a, const yamd_caret_range *b) {
    return range_lo(a) == range_lo(b) && range_hi(a) == range_hi(b);
}

/* Clamps `at` to the text and moves it back to the first byte of the character
 * it points into. A UTF-8 continuation byte is 10xxxxxx. */
static size_t snap_boundary(const char *text, size_t len, size_t at) {
    if (at > len) at = len;
    if (at == 0 || at >= len || !text) return at;
    while (at > 0 && (((unsigned char)text[at]) & 0xC0u) == 0x80u) at--;
    return at;
}

/* Stable insertion sort on items[start, count). Cursor sets are small (a
 * typical multi-cursor session has a handful of ranges, the cap is 4096), and
 * a stable sort keeps the user's cursor order among equal ranges. */
static void sort_part(yamd_caret_set *set, size_t start) {
    size_t i;
    for (i = start + 1; i < set->count; i++) {
        yamd_caret_range key = set->items[i];
        size_t j = i;
        while (j > start && range_less(&key, &set->items[j - 1])) {
            set->items[j] = set->items[j - 1];
            j--;
        }
        set->items[j] = key;
    }
}

void yamd_caret_set_init(yamd_caret_set *set) {
    if (!set) return;
    set->items = NULL;
    set->count = 0;
    set->cap = 0;
}

void yamd_caret_set_free(yamd_caret_set *set) {
    if (!set) return;
    free(set->items);
    set->items = NULL;
    set->count = 0;
    set->cap = 0;
}

int yamd_caret_set_reserve(yamd_caret_set *set, size_t need) {
    size_t cap;
    yamd_caret_range *items;
    if (!set) return 0;
    if (need > YAMD_MULTI_CARET_MAX) return 0;
    if (need <= set->cap) return 1;
    cap = set->cap ? set->cap : 4;
    while (cap < need) {
        if (cap > YAMD_MULTI_CARET_MAX / 2) {
            cap = YAMD_MULTI_CARET_MAX;
            break;
        }
        cap *= 2;
    }
    if (cap < need) cap = need;
    items = (yamd_caret_range *)realloc(set->items, cap * sizeof *items);
    if (!items) return 0;
    set->items = items;
    set->cap = cap;
    return 1;
}

int yamd_caret_set_clear_to_single(yamd_caret_set *set, size_t anchor, size_t caret) {
    if (!set) return 0;
    if (set->cap == 0 && !yamd_caret_set_reserve(set, 1)) return 0;
    set->items[0].anchor = anchor;
    set->items[0].caret = caret;
    set->count = 1;
    return 1;
}

int yamd_caret_set_clone(yamd_caret_set *dst, const yamd_caret_set *src) {
    yamd_caret_range *items;
    size_t n;
    if (!dst || !src) return 0;
    n = src->count;
    if (n > YAMD_MULTI_CARET_MAX) return 0;
    if (n == 0) {
        dst->count = 0;
        return 1;
    }
    if (!src->items) return 0;
    items = (yamd_caret_range *)malloc(n * sizeof *items);
    if (!items) return 0;
    memcpy(items, src->items, n * sizeof *items);
    free(dst->items);
    dst->items = items;
    dst->count = n;
    dst->cap = n;
    return 1;
}

int yamd_caret_set_sort_ranges(yamd_caret_set *set) {
    if (!set) return 0;
    if (set->count > YAMD_MULTI_CARET_MAX) return 0;
    if (set->count > 1) sort_part(set, 0);
    return 1;
}

int yamd_caret_set_normalize(yamd_caret_set *set, const char *text, size_t len,
                             int preserve_primary) {
    size_t i, start, w;
    if (!set) return 0;
    if (set->count > YAMD_MULTI_CARET_MAX) return 0;
    if (set->count == 0) return yamd_caret_set_clear_to_single(set, 0, 0);
    for (i = 0; i < set->count; i++) {
        set->items[i].anchor = snap_boundary(text, len, set->items[i].anchor);
        set->items[i].caret = snap_boundary(text, len, set->items[i].caret);
    }
    start = preserve_primary ? 1 : 0;
    if (set->count > start + 1) sort_part(set, start);
    w = start;
    for (i = start; i < set->count; i++) {
        if (preserve_primary && range_same(&set->items[i], &set->items[0])) continue;
        if (w > start && range_same(&set->items[i], &set->items[w - 1])) continue;
        if (w != i) set->items[w] = set->items[i];
        w++;
    }
    set->count = w;
    return 1;
}

/* ---- multi-cursor paste distribution (FR-WYS-024) ---- */

static int mc_match_eol(const char *text, size_t len, size_t at, const char *eol, size_t eol_len) {
    return at + eol_len <= len && memcmp(text + at, eol, eol_len) == 0;
}

void yamd_mc_paste_plan_free(yamd_mc_paste_plan *plan) {
    if (!plan) return;
    free(plan->lines);
    plan->lines = NULL;
    plan->count = 0;
    plan->mode = YAMD_MC_PASTE_BROADCAST;
}

int yamd_multicaret_paste_plan(const char *text, size_t len, const char *eol, size_t eol_len,
                               size_t cursor_count, yamd_mc_paste_plan *out) {
    size_t eff, i, lines;
    yamd_mc_paste_plan plan;

    if (!out) return 0;
    memset(&plan, 0, sizeof plan);
    *out = plan;
    if (!text && len > 0) return 0;
    if (!eol || eol_len == 0) return 0;
    if (cursor_count > YAMD_MULTI_CARET_MAX) return 0;
    if (cursor_count <= 1 || len == 0) {
        plan.lines = (yamd_mc_paste_line *)malloc(sizeof *plan.lines);
        if (!plan.lines) return 0;
        plan.lines[0].ptr = text ? text : "";
        plan.lines[0].len = len;
        plan.count = 1;
        plan.mode = YAMD_MC_PASTE_BROADCAST;
        *out = plan;
        return 1;
    }
    eff = len;
    if (eff >= eol_len && mc_match_eol(text, len, eff - eol_len, eol, eol_len))
        eff -= eol_len; /* drop exactly one trailing EOL */
    lines = 1;
    for (i = 0; i + eol_len <= eff;) {
        if (mc_match_eol(text, eff, i, eol, eol_len)) {
            lines++;
            i += eol_len;
        } else {
            i++;
        }
    }
    if (lines != cursor_count) {
        plan.lines = (yamd_mc_paste_line *)malloc(sizeof *plan.lines);
        if (!plan.lines) return 0;
        plan.lines[0].ptr = text;
        plan.lines[0].len = len;
        plan.count = 1;
        plan.mode = YAMD_MC_PASTE_BROADCAST;
        *out = plan;
        return 1;
    }
    plan.lines = (yamd_mc_paste_line *)malloc(cursor_count * sizeof *plan.lines);
    if (!plan.lines) return 0;
    {
        size_t start = 0, k = 0;
        for (i = 0; i + eol_len <= eff;) {
            if (mc_match_eol(text, eff, i, eol, eol_len)) {
                plan.lines[k].ptr = text + start;
                plan.lines[k].len = i - start;
                k++;
                i += eol_len;
                start = i;
            } else {
                i++;
            }
        }
        plan.lines[k].ptr = text + start;
        plan.lines[k].len = eff - start;
        k++;
    }
    plan.count = cursor_count;
    plan.mode = YAMD_MC_PASTE_PER_LINE;
    *out = plan;
    return 1;
}
