/* Multi-cursor core cases (FR-WYS-024, plan Step 01): the cursor set model,
 * the one-batch replacement with its cursor mapping, undo/redo with cursor
 * snapshots, the multi-cursor typing merge, allocation-failure atomicity,
 * incremental parse equivalence and the single-cursor non-drift oracle.
 */
#include "test.h"

#include "fixtures/fixture_clock.h"
#include "fixtures/fixture_random.h"

#include "core/caret_set.h"
#include "core/doc.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/utf8.h"
#include "shell/app.h"
#include "shell/editor_view.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"
#include "service/i18n.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- helpers ---- */

/* Builds a cursor set from explicit anchor/caret arrays. */
static void build_set(yamd_caret_set *set, const size_t *anchors, const size_t *carets, size_t n) {
    size_t i;
    yamd_caret_set_init(set);
    YAMD_CHECK(yamd_caret_set_reserve(set, n));
    for (i = 0; i < n; i++) {
        set->items[i].anchor = anchors[i];
        set->items[i].caret = carets[i];
    }
    set->count = n;
}

static void check_cursor(const yamd_doc *doc, size_t idx, size_t anchor, size_t caret) {
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    if (!cs || idx >= cs->count) {
        YAMD_CHECK(0);
        return;
    }
    YAMD_CHECK_INT(cs->items[idx].anchor, anchor);
    YAMD_CHECK_INT(cs->items[idx].caret, caret);
}

/* ---- TC-MC-001: the cursor set model ---- */

/* FR-WYS-024: clamping, snap-to-boundary, stable sort, dedupe, empty -> (0,0)
 * and the primary-preserving mode. */
static void case_caret_model(void) {
    yamd_caret_set set;
    static const char text[] = "0123456789";
    size_t a[6] = { 5, 3, 1, 3, 50, 0 };
    size_t c[6] = { 5, 3, 1, 3, 51, 4 };
    static const char zh[] = "\xE4\xBD\xA0\xE5\xA5\xBD"; /* 你好, 6 bytes */
    size_t a2[2] = { 2, 5 };
    size_t c2[2] = { 2, 5 };
    size_t a3[4] = { 9, 1, 9, 2 };
    size_t c3[4] = { 9, 1, 9, 2 };

    build_set(&set, a, c, 6);
    YAMD_CHECK_INT(yamd_caret_set_normalize(&set, text, 10, 0), 1);
    YAMD_CHECK_INT(set.count, 5);
    YAMD_CHECK_INT(set.items[0].anchor, 0);
    YAMD_CHECK_INT(set.items[0].caret, 4);
    YAMD_CHECK_INT(set.items[1].caret, 1);
    YAMD_CHECK_INT(set.items[2].caret, 3);
    YAMD_CHECK_INT(set.items[3].caret, 5);
    YAMD_CHECK_INT(set.items[4].caret, 10);
    YAMD_CHECK_INT(set.items[4].anchor, 10);
    yamd_caret_set_free(&set);

    /* An offset inside a UTF-8 sequence moves back to the sequence start. */
    build_set(&set, a2, c2, 2);
    YAMD_CHECK_INT(yamd_caret_set_normalize(&set, zh, 6, 0), 1);
    YAMD_CHECK_INT(set.count, 2);
    YAMD_CHECK_INT(set.items[0].caret, 0);
    YAMD_CHECK_INT(set.items[1].caret, 3);
    yamd_caret_set_free(&set);

    /* An empty set becomes the single cursor at the start. */
    yamd_caret_set_init(&set);
    YAMD_CHECK_INT(yamd_caret_set_normalize(&set, text, 10, 0), 1);
    YAMD_CHECK_INT(set.count, 1);
    YAMD_CHECK_INT(set.items[0].caret, 0);
    yamd_caret_set_free(&set);

    /* Primary preservation: items[0] stays first, the rest sort and a
     * duplicate of the primary is dropped. */
    build_set(&set, a3, c3, 4);
    YAMD_CHECK_INT(yamd_caret_set_normalize(&set, text, 10, 1), 1);
    YAMD_CHECK_INT(set.count, 3);
    YAMD_CHECK_INT(set.items[0].caret, 9);
    YAMD_CHECK_INT(set.items[1].caret, 1);
    YAMD_CHECK_INT(set.items[2].caret, 2);
    yamd_caret_set_free(&set);
}

/* ---- TC-MC-002: batch replacement and cursor mapping ---- */

/* FR-WYS-024: three selections replaced in one batch, applied right-to-left,
 * cursors collapse after their own replacement, primary keeps slot 0. */
static void case_batch_replace(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[3] = { 0, 2, 6 };
    size_t c[3] = { 2, 3, 5 };
    const char *texts[3] = { "X", "YY", "Z" };
    size_t lens[3] = { 1, 2, 1 };

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    build_set(&ranges, a, c, 3);
    YAMD_CHECK_INT(yamd_doc_replace_many(&doc, &ranges, texts, lens), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "XYYdeZ");
    YAMD_CHECK_INT(doc.len, 6);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 3, 3);
    check_cursor(&doc, 2, 6, 6);
    YAMD_CHECK_INT(doc.caret, 1);
    YAMD_CHECK_INT(doc.anchor, 1);
    YAMD_CHECK_INT(doc.undo_count, 1);
    YAMD_CHECK_INT(doc.edit_incremental, 1);
    YAMD_CHECK_INT(doc.edit_start, 0);
    YAMD_CHECK_INT(doc.edit_end_old, 6);
    YAMD_CHECK_INT(doc.edit_new_end, 6);
    yamd_caret_set_free(&ranges);

    /* A reversed selection (anchor > caret) is the same range. */
    a[0] = 3;
    c[0] = 1;
    build_set(&ranges, a, c, 1);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    YAMD_CHECK_INT(yamd_doc_replace_many(&doc, &ranges, &texts[1], &lens[1]), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aYYdef");
    check_cursor(&doc, 0, 3, 3);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);
    yamd_caret_set_free(&ranges);
    yamd_doc_free(&doc);
}

/* ---- TC-MC-003: validation, overlap and boundary rules ---- */

/* FR-WYS-024: overlapping ranges and a point inside a selection are refused
 * with the document untouched; touching ranges, boundary points and identical
 * duplicates are accepted; invalid UTF-8 and mid-character offsets fail. */
static void case_batch_reject(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[2], c[2];
    const char *texts[2];
    size_t lens[2];
    static const char zh[] = "\xE4\xBD\xA0\xE5\xA5\xBD";

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));

    /* Overlap. */
    a[0] = 0; c[0] = 3; a[1] = 2; c[1] = 5;
    build_set(&ranges, a, c, 2);
    texts[0] = "X"; texts[1] = "Y"; lens[0] = 1; lens[1] = 1;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    YAMD_CHECK_INT(doc.undo_count, 0);
    yamd_caret_set_free(&ranges);

    /* An insertion point strictly inside another selection. */
    a[0] = 0; c[0] = 4; a[1] = 2; c[1] = 2;
    build_set(&ranges, a, c, 2);
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    YAMD_CHECK_INT(doc.undo_count, 0);
    yamd_caret_set_free(&ranges);

    /* Out of range. */
    a[0] = 6; c[0] = 7;
    build_set(&ranges, a, c, 1);
    texts[0] = "X"; lens[0] = 1;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    yamd_caret_set_free(&ranges);

    /* Invalid UTF-8 and a missing text pointer. */
    a[0] = 0; c[0] = 1;
    build_set(&ranges, a, c, 1);
    texts[0] = "\xFF"; lens[0] = 1;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    texts[0] = NULL; lens[0] = 2;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    yamd_caret_set_free(&ranges);

    /* An offset inside a multi-byte character is refused. */
    YAMD_CHECK(yamd_doc_set_text(&doc, zh, 6));
    a[0] = 2; c[0] = 2;
    build_set(&ranges, a, c, 1);
    texts[0] = "x"; lens[0] = 1;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_INT(doc.len, 6);
    yamd_caret_set_free(&ranges);

    /* Touching ranges, a point at the selection's end and a point at its
     * start are all allowed. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    a[0] = 0; c[0] = 2; a[1] = 2; c[1] = 4;
    build_set(&ranges, a, c, 2);
    texts[0] = "X"; texts[1] = "Y"; lens[0] = 1; lens[1] = 1;
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "XYef");
    yamd_caret_set_free(&ranges);

    a[0] = 0; c[0] = 2; a[1] = 2; c[1] = 2;
    build_set(&ranges, a, c, 2);
    texts[0] = "Q"; texts[1] = "!"; lens[0] = 1; lens[1] = 1;
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "Q!cdef");
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 2, 2);
    yamd_caret_set_free(&ranges);

    a[0] = 0; c[0] = 0; a[1] = 0; c[1] = 2;
    build_set(&ranges, a, c, 2);
    texts[0] = "!"; texts[1] = "Q"; lens[0] = 1; lens[1] = 1;
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "!Qcdef");
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 2, 2);
    yamd_caret_set_free(&ranges);

    /* Identical ranges collapse; the first text wins and the cursors merge. */
    a[0] = 1; c[0] = 1; a[1] = 1; c[1] = 1;
    build_set(&ranges, a, c, 2);
    texts[0] = "A"; texts[1] = "B"; lens[0] = 1; lens[1] = 1;
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aAbcdef");
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);
    check_cursor(&doc, 0, 2, 2);
    yamd_caret_set_free(&ranges);

    /* Null arguments and an empty set. */
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, NULL, texts, lens));
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, NULL, lens));
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, NULL));
    ranges.count = 0;
    YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    yamd_doc_free(&doc);
}

/* ---- TC-MC-004: undo/redo restore the text and the cursor set ---- */

/* FR-WYS-024: one batch is one undo step; undo puts back the text and every
 * cursor as it was before, redo restores the text and the after-cursors. */
static void case_undo_redo(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[2] = { 0, 2 };
    size_t c[2] = { 0, 2 };
    const char *texts[2] = { "X", "Y" };
    size_t lens[2] = { 1, 1 };

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcd", 4));
    build_set(&ranges, a, c, 2);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    YAMD_CHECK_INT(doc.caret, 0);
    YAMD_CHECK_INT(doc.anchor, 0);

    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    yamd_caret_set_free(&ranges);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "XabYcd");
    YAMD_CHECK_INT(doc.undo_count, 1);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 2);
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 4, 4);

    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcd");
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 2);
    check_cursor(&doc, 0, 0, 0);
    check_cursor(&doc, 1, 2, 2);
    YAMD_CHECK_INT(doc.caret, 0);
    YAMD_CHECK_INT(doc.anchor, 0);
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
    YAMD_CHECK(yamd_doc_can_redo(&doc));

    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "XabYcd");
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 2);
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 4, 4);
    YAMD_CHECK_INT(doc.caret, 1);
    YAMD_CHECK(yamd_doc_can_undo(&doc));
    YAMD_CHECK_FALSE(yamd_doc_can_redo(&doc));
    yamd_doc_free(&doc);
}

/* ---- TC-MC-005: consecutive multi-cursor typing merges ---- */

/* FR-WYS-024: five bursts of one character over three cursors within 100 ms
 * each fold into a single undo step; a pause past the window starts a new one;
 * undo and redo restore text and cursors. */
static void case_typing_merge(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[3] = { 0, 3, 6 };
    size_t c[3] = { 0, 3, 6 };
    const char *one[3] = { "z", "z", "z" };
    const char *two[3] = { "z", "z", "z" };
    const char *last[3] = { "q", "q", "q" };
    size_t lens[3] = { 1, 1, 1 };
    const char *expected1 = "zzzzzab\nzzzzzcd\nzzzzzef";
    const char *expected2 = "zzzzzqab\nzzzzzqcd\nzzzzzqef";
    int i;

    yamd_fixture_clock_install();
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "ab\ncd\nef", 8));
    build_set(&ranges, a, c, 3);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    yamd_caret_set_free(&ranges);

    for (i = 0; i < 5; i++) {
        yamd_fixture_clock_advance(0.1);
        YAMD_CHECK(yamd_doc_replace_many(&doc, yamd_doc_cursors(&doc), one, lens));
    }
    YAMD_CHECK_STR(yamd_doc_text(&doc), expected1);
    YAMD_CHECK_INT(doc.undo_count, 1);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
    check_cursor(&doc, 0, 5, 5);
    check_cursor(&doc, 1, 13, 13);
    check_cursor(&doc, 2, 21, 21);

    /* A pause longer than the window opens a new undo step. */
    yamd_fixture_clock_advance(1.5);
    YAMD_CHECK(yamd_doc_replace_many(&doc, yamd_doc_cursors(&doc), last, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), expected2);
    YAMD_CHECK_INT(doc.undo_count, 2);
    (void)two;

    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), expected1);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
    check_cursor(&doc, 0, 5, 5);
    check_cursor(&doc, 1, 13, 13);
    check_cursor(&doc, 2, 21, 21);
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab\ncd\nef");
    YAMD_CHECK_INT(doc.undo_count, 0);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
    check_cursor(&doc, 0, 0, 0);
    check_cursor(&doc, 1, 3, 3);
    check_cursor(&doc, 2, 6, 6);
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), expected1);
    check_cursor(&doc, 0, 5, 5);
    check_cursor(&doc, 1, 13, 13);
    check_cursor(&doc, 2, 21, 21);
    yamd_doc_free(&doc);
    yamd_fixture_clock_uninstall();
}

/* ---- TC-MC-006: deletions and inputs do not merge together ---- */

/* FR-WYS-024: a multi-cursor deletion between typing bursts is its own undo
 * step; the following three inputs merge into one step of their own. */
static void case_merge_boundaries(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[2] = { 1, 4 };
    size_t c[2] = { 1, 4 };
    const char *x[2] = { "x", "x" };
    const char *y[2] = { "y", "y" };
    const char *del[2] = { "", "" };
    size_t one[2] = { 1, 1 };
    size_t zero[2] = { 0, 0 };
    size_t del_a[2], del_c[2];
    int i;

    yamd_fixture_clock_install();
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    build_set(&ranges, a, c, 2);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    yamd_caret_set_free(&ranges);

    for (i = 0; i < 5; i++) {
        yamd_fixture_clock_advance(0.1);
        YAMD_CHECK(yamd_doc_replace_many(&doc, yamd_doc_cursors(&doc), x, one));
    }
    YAMD_CHECK_STR(yamd_doc_text(&doc), "axxxxxbcdxxxxxef");
    YAMD_CHECK_INT(doc.undo_count, 1);
    check_cursor(&doc, 0, 6, 6);
    check_cursor(&doc, 1, 14, 14);

    /* Backspace-like batch: remove the 'x' before each caret. */
    del_a[0] = 5; del_c[0] = 6;
    del_a[1] = 13; del_c[1] = 14;
    build_set(&ranges, del_a, del_c, 2);
    yamd_fixture_clock_advance(0.1);
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, del, zero));
    yamd_caret_set_free(&ranges);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "axxxxbcdxxxxef");
    YAMD_CHECK_INT(doc.undo_count, 2);
    check_cursor(&doc, 0, 5, 5);
    check_cursor(&doc, 1, 12, 12);

    for (i = 0; i < 3; i++) {
        yamd_fixture_clock_advance(0.1);
        YAMD_CHECK(yamd_doc_replace_many(&doc, yamd_doc_cursors(&doc), y, one));
    }
    YAMD_CHECK_STR(yamd_doc_text(&doc), "axxxxyyybcdxxxxyyyef");
    YAMD_CHECK_INT(doc.undo_count, 3);
    check_cursor(&doc, 0, 8, 8);
    check_cursor(&doc, 1, 18, 18);

    /* Undo once: only the three y inputs go. */
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "axxxxbcdxxxxef");
    check_cursor(&doc, 0, 5, 5);
    check_cursor(&doc, 1, 12, 12);
    YAMD_CHECK_INT(doc.undo_count, 2);
    /* Undo again: only the deletion goes. */
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "axxxxxbcdxxxxxef");
    check_cursor(&doc, 0, 6, 6);
    check_cursor(&doc, 1, 14, 14);
    YAMD_CHECK_INT(doc.undo_count, 1);
    /* Undo again: the five x inputs go in one step. */
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    check_cursor(&doc, 0, 1, 1);
    check_cursor(&doc, 1, 4, 4);
    yamd_doc_free(&doc);
    yamd_fixture_clock_uninstall();
}

/* ---- TC-MC-007: allocation failures leave the batch atomic ---- */

/* FR-WYS-024: injecting a failure at every allocation the batch makes either
 * completes the whole batch (same text, length, cursors and undo count as an
 * uninjected run) or leaves the document, cursor set and history byte-for-byte
 * as before. */
static void case_alloc_failure_atomic(void) {
    yamd_doc ref;
    yamd_caret_set ranges;
    size_t a[3] = { 0, 3, 5 };
    size_t c[3] = { 2, 4, 5 };
    const char *texts[3] = { "XX", "ZZZ", "Y" };
    size_t lens[3] = { 2, 3, 1 };
    char ref_text[32];
    size_t ref_cursors_anchor[3], ref_cursors_caret[3];
    size_t ref_count;
    int k, saw_fail = 0, saw_ok = 0;
    const int scan = 48;

    yamd_doc_init(&ref);
    YAMD_CHECK(yamd_doc_set_text(&ref, "abcdef", 6));
    build_set(&ranges, a, c, 3);
    YAMD_CHECK(yamd_doc_set_cursors(&ref, &ranges));
    YAMD_CHECK(yamd_doc_replace_many(&ref, &ranges, texts, lens));
    snprintf(ref_text, sizeof ref_text, "%s", yamd_doc_text(&ref));
    ref_count = yamd_doc_cursors(&ref)->count;
    {
        size_t i;
        for (i = 0; i < ref_count && i < 3; i++) {
            ref_cursors_anchor[i] = yamd_doc_cursors(&ref)->items[i].anchor;
            ref_cursors_caret[i] = yamd_doc_cursors(&ref)->items[i].caret;
        }
    }
    YAMD_CHECK_INT(ref.undo_count, 1);
    yamd_doc_free(&ref);

    for (k = 0; k < scan; k++) {
        yamd_doc doc;
        int ok;
        yamd_doc_init(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
        YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
        yamd_doc_test_fail_alloc_after(k);
        ok = yamd_doc_replace_many(&doc, &ranges, texts, lens);
        yamd_doc_test_fail_alloc_after(-1);
        if (ok) {
            saw_ok = 1;
            YAMD_CHECK_STR(yamd_doc_text(&doc), ref_text);
            YAMD_CHECK_INT(doc.len, (long long)strlen(ref_text));
            YAMD_CHECK(doc.undo_count <= 1);
            YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, ref_count);
            {
                size_t i;
                for (i = 0; i < ref_count && i < 3; i++) {
                    check_cursor(&doc, i, ref_cursors_anchor[i], ref_cursors_caret[i]);
                }
            }
        } else {
            saw_fail = 1;
            YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
            YAMD_CHECK_INT(doc.len, 6);
            YAMD_CHECK_INT(doc.undo_count, 0);
            YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
            check_cursor(&doc, 0, 0, 2);
            check_cursor(&doc, 1, 3, 4);
            check_cursor(&doc, 2, 5, 5);
        }
        yamd_doc_free(&doc);
    }
    YAMD_CHECK(saw_fail);
    YAMD_CHECK(saw_ok);
    yamd_caret_set_free(&ranges);
}

/* ---- TC-MC-008: single-cursor random oracle ---- */

#define MC_MODEL_CAP 1024
#define MC_MODEL_STEPS 1500

typedef struct mc_snap {
    char text[MC_MODEL_CAP];
    size_t len, caret, anchor;
} mc_snap;

/* One committed edit: the state before it and the state right after it. Undo
 * puts `before` back, redo puts `after` back - matching yamd_doc, whose redo
 * restores the caret as it was right after the edit, not where it was when
 * undo was pressed. */
typedef struct mc_hist {
    mc_snap before, after;
} mc_hist;

typedef struct mc_model {
    mc_snap cur;
    mc_hist *undo;
    mc_hist *redo;
    int undo_n, redo_n;
} mc_model;

/* FR-WYS-024: a fixed-seed random sequence of the legacy single-cursor calls
 * matches a naive string/caret model at every step, for edits, deletion,
 * navigation and undo/redo - the single-cursor behaviour does not drift when
 * the cursor set exists underneath. */
static void case_single_cursor_oracle(void) {
    static const char *const inserts[] = { "a", "bc", "XYZ", " ", "\n", "q?", "!?", "w0" };
    yamd_doc doc;
    yamd_random rng;
    mc_model m;
    int step;
    int undo_cap = MC_MODEL_STEPS + 8;
    static unsigned char pick_log[MC_MODEL_STEPS];

    yamd_fixture_clock_install();
    yamd_random_seed(&rng, 20270102ull);
    memset(&m, 0, sizeof m);
    m.undo = (mc_hist *)malloc((size_t)undo_cap * sizeof *m.undo);
    m.redo = (mc_hist *)malloc((size_t)undo_cap * sizeof *m.redo);
    YAMD_CHECK(m.undo != NULL && m.redo != NULL);
    if (!m.undo || !m.redo) {
        free(m.undo);
        free(m.redo);
        return;
    }
    memcpy(m.cur.text, "hello", 5);
    m.cur.text[5] = '\0';
    m.cur.len = 5;
    m.cur.caret = 0;
    m.cur.anchor = 0;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, m.cur.text, m.cur.len));
    yamd_doc_set_undo_limit(&doc, 100000, 0);

    for (step = 0; step < MC_MODEL_STEPS; step++) {
        uint32_t pick = yamd_random_below(&rng, 100u);
        mc_snap before = m.cur;
        int did_edit = 0;
        pick_log[step] = (unsigned char)pick;

        yamd_fixture_clock_advance(2.0); /* every edit is its own undo step */

        if (pick < 33 && m.cur.len < 800) {
            size_t idx = (size_t)yamd_random_below(&rng, (uint32_t)(sizeof inserts / sizeof inserts[0]));
            const char *s = inserts[idx];
            size_t n = strlen(s), lo, hi;
            YAMD_CHECK(yamd_doc_insert(&doc, s, n));
            lo = m.cur.anchor < m.cur.caret ? m.cur.anchor : m.cur.caret;
            hi = m.cur.anchor < m.cur.caret ? m.cur.caret : m.cur.anchor;
            memmove(m.cur.text + lo, m.cur.text + hi, m.cur.len - hi + 1);
            m.cur.len -= hi - lo;
            memmove(m.cur.text + lo + n, m.cur.text + lo, m.cur.len - lo + 1);
            memcpy(m.cur.text + lo, s, n);
            m.cur.len += n;
            m.cur.caret = m.cur.anchor = lo + n;
            did_edit = 1;
        } else if (pick < 55) {
            size_t lo = m.cur.anchor < m.cur.caret ? m.cur.anchor : m.cur.caret;
            size_t hi = m.cur.anchor < m.cur.caret ? m.cur.caret : m.cur.anchor;
            if (lo == hi && m.cur.caret == 0) {
                YAMD_CHECK_FALSE(yamd_doc_backspace(&doc));
            } else {
                YAMD_CHECK(yamd_doc_backspace(&doc));
                if (lo == hi) lo = m.cur.caret - 1;
                memmove(m.cur.text + lo, m.cur.text + hi, m.cur.len - hi + 1);
                m.cur.len -= hi - lo;
                m.cur.caret = m.cur.anchor = lo;
                did_edit = 1;
            }
        } else if (pick < 70) {
            size_t lo = m.cur.anchor < m.cur.caret ? m.cur.anchor : m.cur.caret;
            size_t hi = m.cur.anchor < m.cur.caret ? m.cur.caret : m.cur.anchor;
            if (lo == hi && m.cur.caret >= m.cur.len) {
                YAMD_CHECK_FALSE(yamd_doc_delete(&doc));
            } else {
                YAMD_CHECK(yamd_doc_delete(&doc));
                if (lo == hi) hi = m.cur.caret + 1;
                memmove(m.cur.text + lo, m.cur.text + hi, m.cur.len - hi + 1);
                m.cur.len -= hi - lo;
                m.cur.caret = m.cur.anchor = lo;
                did_edit = 1;
            }
        } else if (pick < 78) {
            yamd_doc_left(&doc);
            if (m.cur.anchor != m.cur.caret) {
                size_t lo = m.cur.anchor < m.cur.caret ? m.cur.anchor : m.cur.caret;
                m.cur.caret = m.cur.anchor = lo;
            } else if (m.cur.caret > 0) {
                m.cur.caret--;
                m.cur.anchor = m.cur.caret;
            }
        } else if (pick < 86) {
            yamd_doc_right(&doc);
            if (m.cur.anchor != m.cur.caret) {
                size_t hi = m.cur.anchor < m.cur.caret ? m.cur.caret : m.cur.anchor;
                m.cur.caret = m.cur.anchor = hi;
            } else if (m.cur.caret < m.cur.len) {
                m.cur.caret++;
                m.cur.anchor = m.cur.caret;
            }
        } else if (pick < 91) {
            yamd_doc_to_end(&doc);
            m.cur.caret = m.cur.anchor = m.cur.len;
        } else if (pick < 96) {
            if (m.undo_n > 0) {
                mc_hist h = m.undo[--m.undo_n];
                YAMD_CHECK(yamd_doc_undo(&doc));
                m.redo[m.redo_n++] = h;
                m.cur = h.before;
            } else {
                YAMD_CHECK_FALSE(yamd_doc_undo(&doc));
            }
        } else {
            if (m.redo_n > 0) {
                mc_hist h = m.redo[--m.redo_n];
                YAMD_CHECK(yamd_doc_redo(&doc));
                m.undo[m.undo_n++] = h;
                m.cur = h.after;
            } else {
                YAMD_CHECK_FALSE(yamd_doc_redo(&doc));
            }
        }

        if (did_edit) {
            m.undo[m.undo_n].before = before;
            m.undo[m.undo_n].after = m.cur;
            m.undo_n++;
            m.redo_n = 0;
        }

        if (strcmp(yamd_doc_text(&doc), m.cur.text) != 0 || doc.caret != m.cur.caret ||
            doc.anchor != m.cur.anchor || doc.undo_count != (size_t)m.undo_n ||
            doc.redo_count != (size_t)m.redo_n) {
            YAMD_CHECK(0);
            yamd_test_note("step %d pick %u", step, (unsigned)pick);
            {
                int back;
                yamd_test_note("recent picks:");
                for (back = (step > 14 ? step - 14 : 0); back <= step; back++) {
                    yamd_test_note("  step %d pick %u", back, (unsigned)pick_log[back]);
                }
            }
            yamd_test_note("model  len=%lu text=[%s] caret=%lu anchor=%lu undo=%d redo=%d",
                           (unsigned long)m.cur.len, m.cur.text, (unsigned long)m.cur.caret,
                           (unsigned long)m.cur.anchor, m.undo_n, m.redo_n);
            yamd_test_note("doc    len=%lu text=[%s] caret=%lu anchor=%lu undo=%lu redo=%lu",
                           (unsigned long)doc.len, yamd_doc_text(&doc), (unsigned long)doc.caret,
                           (unsigned long)doc.anchor, (unsigned long)doc.undo_count,
                           (unsigned long)doc.redo_count);
            break;
        }
        YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);
    }
    yamd_doc_free(&doc);
    free(m.undo);
    free(m.redo);
    yamd_fixture_clock_uninstall();
}

/* ---- TC-MC-009: incremental parse equivalence over the combined dirty span ---- */

/* FR-WYS-024: a multi-cursor batch reports one dirty span; feeding that span
 * to yamd_md_update yields the same tree as a full parse of the new text. */
static void case_incremental_md(void) {
    static const char src[] =
        "# Title\n"
        "\n"
        "alpha beta gamma\n"
        "\n"
        "- item one\n"
        "- item two\n"
        "\n"
        "> quote here\n"
        "\n"
        "para delta\n";
    yamd_md_options opts;
    yamd_md_document *inc, *full;
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t len = sizeof src - 1;
    size_t a[3], c[3], lens[3] = { 3, 2, 1 };
    const char *texts[3] = { "ABC", "XY", "Z" };
    const char *p1, *p2, *p3;
    yamd_md_buf d_inc, d_full;
    const char *text;
    size_t old_len;

    p1 = strstr(src, "alpha");
    p2 = strstr(src, "one");
    p3 = strstr(src, "quote");
    YAMD_CHECK(p1 != NULL && p2 != NULL && p3 != NULL);
    if (!p1 || !p2 || !p3) return;
    a[0] = c[0] = (size_t)(p1 - src) + 2;
    a[1] = c[1] = (size_t)(p2 - src) + 1;
    a[2] = c[2] = (size_t)(p3 - src) + 2;

    yamd_md_options_gfm(&opts);
    inc = yamd_md_parse(src, len, &opts);
    YAMD_CHECK(inc != NULL);
    if (!inc) return;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, len));
    build_set(&ranges, a, c, 3);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    old_len = doc.len;
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    yamd_caret_set_free(&ranges);

    text = yamd_doc_text(&doc);
    YAMD_CHECK_INT(doc.edit_incremental, 1);
    YAMD_CHECK_INT(doc.edit_start, a[0]);
    YAMD_CHECK_INT(doc.edit_end_old, a[2]);
    YAMD_CHECK_INT(old_len - (doc.edit_end_old - doc.edit_start) +
                       (doc.edit_new_end - doc.edit_start),
                   doc.len);
    YAMD_CHECK(yamd_md_update(inc, text, doc.len, doc.edit_start, doc.edit_end_old) == 1);
    YAMD_CHECK(yamd_md_root_const(inc)->end == doc.len);

    full = yamd_md_parse(text, doc.len, &opts);
    YAMD_CHECK(full != NULL);
    if (full) {
        yamd_md_settle(inc);
        yamd_md_settle(full);
        yamd_md_buf_init(&d_inc);
        yamd_md_buf_init(&d_full);
        yamd_md_dump(inc, &d_inc);
        yamd_md_dump(full, &d_full);
        YAMD_CHECK_INT(d_inc.len, d_full.len);
        YAMD_CHECK(d_inc.data && d_full.data &&
                   d_inc.len == d_full.len && memcmp(d_inc.data, d_full.data, d_inc.len) == 0);
        yamd_md_buf_free(&d_inc);
        yamd_md_buf_free(&d_full);
        yamd_md_free(full);
    }
    yamd_md_free(inc);
    yamd_doc_free(&doc);
}

/* ---- TC-MC-010: the cursor-count cap ---- */

/* FR-WYS-024: 4096 cursors are accepted end to end; 4097 are refused by the
 * reserve, the normaliser, set_cursors and replace_many alike. */
static void case_max_cursors(void) {
    yamd_caret_set set;
    yamd_doc doc;
    char *text;
    size_t i, n = YAMD_MULTI_CARET_MAX;
    const char *one = "y";
    size_t one_len = 1;

    yamd_caret_set_init(&set);
    YAMD_CHECK(yamd_caret_set_reserve(&set, n));
    YAMD_CHECK_FALSE(yamd_caret_set_reserve(&set, n + 1));
    set.count = n + 1;
    YAMD_CHECK_FALSE(yamd_caret_set_normalize(&set, "x", 1, 0));
    yamd_caret_set_free(&set);

    text = (char *)malloc(n + 1);
    YAMD_CHECK(text != NULL);
    if (!text) return;
    memset(text, 'x', n);
    text[n] = '\0';

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, text, n));
    YAMD_CHECK(yamd_caret_set_reserve(&set, n));
    for (i = 0; i < n; i++) {
        set.items[i].anchor = i;
        set.items[i].caret = i;
    }
    set.count = n;
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &set));
    {
        const char **texts = (const char **)malloc(n * sizeof *texts);
        size_t *lens = (size_t *)malloc(n * sizeof *lens);
        YAMD_CHECK(texts != NULL && lens != NULL);
        if (!texts || !lens) {
            free(texts);
            free(lens);
            yamd_caret_set_free(&set);
            yamd_doc_free(&doc);
            free(text);
            return;
        }
        for (i = 0; i < n; i++) {
            texts[i] = "y";
            lens[i] = 1;
        }
        YAMD_CHECK(yamd_doc_replace_many(&doc, &set, texts, lens));
        YAMD_CHECK_INT(doc.len, n * 2);
        YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, n);
        YAMD_CHECK(yamd_doc_undo(&doc));
        YAMD_CHECK_INT(doc.len, n);
        YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, n);
        YAMD_CHECK_STR(yamd_doc_text(&doc), text);
        YAMD_CHECK(yamd_doc_redo(&doc));
        YAMD_CHECK_INT(doc.len, n * 2);
        YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, n);
        free(texts);
        free(lens);
    }

    /* One past the cap is refused without touching the document. */
    {
        yamd_caret_range *big = (yamd_caret_range *)malloc((n + 1) * sizeof *big);
        YAMD_CHECK(big != NULL);
        if (big) {
            memset(big, 0, (n + 1) * sizeof *big);
            yamd_caret_set over;
            over.items = big;
            over.count = n + 1;
            over.cap = n + 1;
            YAMD_CHECK_FALSE(yamd_doc_set_cursors(&doc, &over));
            YAMD_CHECK_FALSE(yamd_doc_replace_many(&doc, &over, &one, &one_len));
            YAMD_CHECK_INT(doc.len, n * 2);
            free(big);
        }
    }
    yamd_caret_set_free(&set);
    yamd_doc_free(&doc);
    free(text);
}

/* ---- TC-MC-011: cursor snapshot failure and a large set across undo/redo ---- */

/* FR-WYS-024: with failures injected around the cursor snapshot allocation
 * the batch still either completes or stays untouched, and undoing a batch over
 * a large cursor set restores the text and every cursor without crashing. */
static void case_snapshot_failure(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[3] = { 0, 2, 4 };
    size_t c[3] = { 0, 2, 4 };
    const char *xs[3] = { "p", "q", "r" };
    size_t one[3] = { 1, 1, 1 };
    int k, ok_seen = 0, ok;

    /* Every failure point around the snapshot: clean completion or clean abort. */
    build_set(&ranges, a, c, 3);
    for (k = 0; k < 36; k++) {
        yamd_doc_init(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
        YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
        yamd_doc_test_fail_alloc_after(k);
        ok = yamd_doc_replace_many(&doc, &ranges, xs, one);
        yamd_doc_test_fail_alloc_after(-1);
        if (ok) {
            ok_seen = 1;
            YAMD_CHECK_STR(yamd_doc_text(&doc), "pabqcdref");
            YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
            /* The commit (undo push) can itself be the allocation that failed:
             * then the edit stands without an undo step, like the single-cursor
             * commit path. When the step exists, undo restores the text; the
             * before-cursor snapshot may be the allocation that failed, in
             * which case undo falls back to the single primary cursor. */
            if (doc.undo_count == 1) {
                YAMD_CHECK(yamd_doc_undo(&doc));
                YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
                YAMD_CHECK(yamd_doc_cursors(&doc)->count >= 1);
                YAMD_CHECK(yamd_doc_cursors(&doc)->count <= 3);
            } else {
                YAMD_CHECK_INT(doc.undo_count, 0);
            }
        } else {
            YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
            YAMD_CHECK_INT(doc.undo_count, 0);
            YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
            check_cursor(&doc, 0, 0, 0);
            check_cursor(&doc, 1, 2, 2);
            check_cursor(&doc, 2, 4, 4);
        }
        yamd_doc_free(&doc);
    }
    yamd_caret_set_free(&ranges);
    YAMD_CHECK(ok_seen);

    /* A large cursor set (a line per cursor) survives batch, undo and redo. */
    {
        enum { LINES = 2048 };
        char *text = (char *)malloc((size_t)LINES * 2 + 1);
        size_t i;
        YAMD_CHECK(text != NULL);
        if (!text) return;
        for (i = 0; i < LINES; i++) {
            text[i * 2] = 'a';
            text[i * 2 + 1] = '\n';
        }
        text[LINES * 2] = '\0';
        yamd_doc_init(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, text, (size_t)LINES * 2));
        yamd_caret_set_init(&ranges);
        YAMD_CHECK(yamd_caret_set_reserve(&ranges, LINES));
        for (i = 0; i < LINES; i++) {
            ranges.items[i].anchor = i * 2;
            ranges.items[i].caret = i * 2;
        }
        ranges.count = LINES;
        YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
        {
            const char **texts = (const char **)malloc((size_t)LINES * sizeof *texts);
            size_t *lens = (size_t *)malloc((size_t)LINES * sizeof *lens);
            YAMD_CHECK(texts != NULL && lens != NULL);
            if (texts && lens) {
                for (i = 0; i < LINES; i++) {
                    texts[i] = "*";
                    lens[i] = 1;
                }
                YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
                YAMD_CHECK_INT(doc.len, (size_t)LINES * 3);
                YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, LINES);
                YAMD_CHECK(yamd_doc_undo(&doc));
                YAMD_CHECK_INT(doc.len, (size_t)LINES * 2);
                YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, LINES);
                YAMD_CHECK_STR(yamd_doc_text(&doc), text);
                YAMD_CHECK(yamd_doc_redo(&doc));
                YAMD_CHECK_INT(doc.len, (size_t)LINES * 3);
                YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, LINES);
            }
            free(texts);
            free(lens);
        }
        yamd_caret_set_free(&ranges);
        yamd_doc_free(&doc);
        free(text);
    }
}

/* ---- TC-MC-012: aliased texts, adjacent ranges, legacy API collapse ---- */

/* FR-WYS-024: replacement texts pointing into the document buffer are copied
 * before any edit, so each range gets the bytes it named before the batch;
 * a legacy single-cursor edit or navigation collapses the set to the primary
 * cursor. */
static void case_alias_and_collapse(void) {
    yamd_doc doc;
    yamd_caret_set ranges;
    size_t a[2], c[2];
    const char *texts[2];
    size_t lens[2];
    const char *text;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    text = yamd_doc_text(&doc);
    texts[0] = text + 0; /* "ab", aliases the live buffer */
    texts[1] = text + 4; /* "ef" */
    lens[0] = 2;
    lens[1] = 2;
    a[0] = 1; c[0] = 2; a[1] = 4; c[1] = 5;
    build_set(&ranges, a, c, 2);
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    /* [0,1)="a" + "ab" + [2,4)="cd" + "ef" + [5,6)="f" */
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aabcdeff");
    yamd_caret_set_free(&ranges);

    /* Aliased selection texts (anchor != caret) collapse to the new end. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello world", 11));
    text = yamd_doc_text(&doc);
    texts[0] = text + 0;
    lens[0] = 5;
    a[0] = 6; c[0] = 11;
    build_set(&ranges, a, c, 1);
    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello hello");
    check_cursor(&doc, 0, 11, 11);
    yamd_caret_set_free(&ranges);

    /* A multi-cursor set collapses on any legacy single-cursor call. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    a[0] = 0; c[0] = 0; a[1] = 3; c[1] = 3; a[2] = 5; c[2] = 5;
    build_set(&ranges, a, c, 3);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    yamd_caret_set_free(&ranges);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 3);
    yamd_doc_right(&doc);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);
    check_cursor(&doc, 0, 1, 1);

    build_set(&ranges, a, c, 3);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
    yamd_caret_set_free(&ranges);
    doc.caret = doc.anchor = 6;
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcde");
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);
    check_cursor(&doc, 0, 5, 5);
    yamd_doc_free(&doc);
}

/* ---- TC-MC-013: mixed CRLF + Chinese + emoji, five-cursor batch ---- */

/* FR-WYS-024: 在 CRLF + 中文 + emoji 混合文档上，5 个分散在不同行/选区的光标
 * 一次批量替换：文本逐字节精确、每个光标落在各自替换文本末尾、eol 保持 CRLF、
 * 合并脏区满足长度恒等式（edit_end_old <= 旧长度），撤销重做完整恢复文本与光标集。 */
static void case_mixed_crlf_five(void) {
    yamd_doc doc;
    const char *src = "第一行\r\n第二行 abc\r\n😀 emoji 行\r\n末行\r\n";
    size_t src_len = strlen(src);
    size_t p_abc = (size_t)(strstr(src, "abc") - src);
    size_t p_emoji = (size_t)(strstr(src, "\xF0\x9F\x98\x80") - src);
    size_t p_last = (size_t)(strstr(src, "末行") - src);
    size_t anchors[5], carets[5];
    const char *texts[5] = { "甲", "✅", "🌟", "尾", "!" };
    size_t lens[5];
    size_t expect_cur[5] = { 3, 27, 33, 52, 56 };
    const char *expect = "甲一行\r\n第二行 abc✅\r\n🌟😀 emoji 行\r\n尾行!\r\n";
    yamd_caret_set ranges;
    int i;

    YAMD_CHECK_INT(src_len, 50);
    YAMD_CHECK_INT(p_abc, 21);
    YAMD_CHECK_INT(p_emoji, 26);
    YAMD_CHECK_INT(p_last, 42);
    for (i = 0; i < 5; i++) lens[i] = strlen(texts[i]);
    YAMD_CHECK_INT(lens[0], 3);
    YAMD_CHECK_INT(lens[1], 3);
    YAMD_CHECK_INT(lens[2], 4);
    YAMD_CHECK_INT(lens[3], 3);
    YAMD_CHECK_INT(lens[4], 1);

    anchors[0] = 0;
    carets[0] = 3; /* 选“第” */
    anchors[1] = p_abc + 3;
    carets[1] = p_abc + 3; /* “abc”之后 */
    anchors[2] = p_emoji;
    carets[2] = p_emoji; /* emoji 之前 */
    anchors[3] = p_last;
    carets[3] = p_last + 3; /* 选“末” */
    anchors[4] = src_len - 2;
    carets[4] = src_len - 2; /* 末尾 CRLF 之前 */

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, src_len));
    doc.eol = YAMD_EOL_CRLF;
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 1);

    build_set(&ranges, anchors, carets, 5);
    YAMD_CHECK_INT(yamd_caret_set_normalize(&ranges, src, src_len, 1), 1);
    YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));

    YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&doc), expect);
    YAMD_CHECK_INT(doc.len, 58);
    YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK_INT(doc.edit_incremental, 1);
    YAMD_CHECK_INT(doc.edit_start, 0);
    YAMD_CHECK_INT(doc.edit_end_old, 48);
    YAMD_CHECK_INT(doc.edit_new_end, 56);
    YAMD_CHECK_INT(src_len - (doc.edit_end_old - doc.edit_start) +
                       (doc.edit_new_end - doc.edit_start),
                   doc.len);
    YAMD_CHECK(doc.edit_end_old <= src_len);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 5);
    for (i = 0; i < 5; i++) check_cursor(&doc, (size_t)i, expect_cur[i], expect_cur[i]);

    /* One undo restores the exact original bytes and the pre-batch cursor set. */
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);
    YAMD_CHECK_INT(doc.len, src_len);
    YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 5);
    for (i = 0; i < 5; i++) check_cursor(&doc, (size_t)i, anchors[i], carets[i]);
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), expect);
    YAMD_CHECK_INT(yamd_doc_cursors(&doc)->count, 5);
    for (i = 0; i < 5; i++) check_cursor(&doc, (size_t)i, expect_cur[i], expect_cur[i]);

    yamd_caret_set_free(&ranges);
    yamd_doc_free(&doc);
}

/* ---- TC-MC-014: two documents + legacy single-cursor API guard ---- */

static void check_single_mirror(const yamd_doc *doc) {
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    YAMD_CHECK(cs != NULL);
    if (!cs) return;
    YAMD_CHECK_INT(cs->count, 1);
    YAMD_CHECK_INT(cs->items[0].anchor, doc->anchor);
    YAMD_CHECK_INT(cs->items[0].caret, doc->caret);
}

/* FR-WYS-024: 两个 yamd_doc 实例交叉编辑光标集互不影响；单光标旧接口
 * （insert/backspace/delete/replace/left/right/to_end/select_all/extend/undo/redo）
 * 后光标集恒为单元素且与主镜像一致；多光标状态下调用旧接口折叠为主光标。 */
static void case_two_docs_and_legacy(void) {
    yamd_doc a, b;
    yamd_caret_set sa, sb;
    size_t aa[3] = { 1, 4, 7 };
    size_t ac[3] = { 1, 4, 7 };
    size_t ba[2] = { 0, 3 };
    size_t bc[2] = { 0, 3 };
    const char *texts[3] = { "X", "Y", "Z" };
    size_t lens[3] = { 1, 1, 1 };

    yamd_doc_init(&a);
    yamd_doc_init(&b);
    YAMD_CHECK(yamd_doc_set_text(&a, "0123456789", 10));
    YAMD_CHECK(yamd_doc_set_text(&b, "abcdef", 6));
    build_set(&sa, aa, ac, 3);
    build_set(&sb, ba, bc, 2);
    YAMD_CHECK(yamd_doc_set_cursors(&a, &sa));
    YAMD_CHECK(yamd_doc_set_cursors(&b, &sb));

    YAMD_CHECK(yamd_doc_replace_many(&a, &sa, texts, lens));
    YAMD_CHECK_STR(yamd_doc_text(&a), "0X123Y456Z789");
    check_cursor(&a, 0, 2, 2);
    check_cursor(&a, 1, 6, 6);
    check_cursor(&a, 2, 10, 10);

    /* b is untouched by a's batch. */
    YAMD_CHECK_STR(yamd_doc_text(&b), "abcdef");
    YAMD_CHECK_INT(yamd_doc_cursors(&b)->count, 2);
    check_cursor(&b, 0, 0, 0);
    check_cursor(&b, 1, 3, 3);
    YAMD_CHECK_INT(yamd_doc_can_undo(&b), 0);

    /* Legacy single-cursor APIs on a document whose cursor set is single. */
    YAMD_CHECK(yamd_doc_set_text(&a, "hello", 5));
    check_single_mirror(&a);
    YAMD_CHECK(yamd_doc_insert(&a, "XY", 2));
    check_single_mirror(&a);
    YAMD_CHECK_STR(yamd_doc_text(&a), "XYhello");
    YAMD_CHECK(yamd_doc_backspace(&a));
    check_single_mirror(&a);
    YAMD_CHECK_STR(yamd_doc_text(&a), "Xhello");
    YAMD_CHECK(yamd_doc_delete(&a));
    check_single_mirror(&a);
    YAMD_CHECK_STR(yamd_doc_text(&a), "Xello");
    YAMD_CHECK(yamd_doc_replace(&a, 0, 1, "Z", 1));
    check_single_mirror(&a);
    YAMD_CHECK_STR(yamd_doc_text(&a), "Zello");
    yamd_doc_left(&a);
    check_single_mirror(&a);
    yamd_doc_right(&a);
    check_single_mirror(&a);
    yamd_doc_to_end(&a);
    check_single_mirror(&a);
    yamd_doc_select_all(&a);
    check_single_mirror(&a);
    yamd_doc_extend(&a, -1);
    check_single_mirror(&a);
    YAMD_CHECK(yamd_doc_undo(&a));
    check_single_mirror(&a);
    YAMD_CHECK(yamd_doc_redo(&a));
    check_single_mirror(&a);

    /* A legacy edit while several cursors are present collapses to the primary. */
    YAMD_CHECK(yamd_doc_set_text(&a, "0123456789", 10));
    YAMD_CHECK(yamd_doc_set_cursors(&a, &sa));
    YAMD_CHECK_INT(yamd_doc_cursors(&a)->count, 3);
    YAMD_CHECK(yamd_doc_insert(&a, "Q", 1));
    YAMD_CHECK_INT(yamd_doc_cursors(&a)->count, 1);
    check_single_mirror(&a);
    YAMD_CHECK_STR(yamd_doc_text(&a), "0Q123456789");

    yamd_caret_set_free(&sa);
    yamd_caret_set_free(&sb);
    yamd_doc_free(&a);
    yamd_doc_free(&b);
}

/* ---- TC-MC-015: fixed-seed multi-cursor differential fuzz ---- */

#define MC_FUZZ_CAP 2048
#define MC_FUZZ_HIST 512

typedef struct mc_fuzz_range {
    size_t anchor, caret;
} mc_fuzz_range;

typedef struct mc_fuzz_state {
    char text[MC_FUZZ_CAP];
    size_t len;
    mc_fuzz_range cs[8];
    int n;
} mc_fuzz_state;

typedef struct mc_fuzz_hist {
    mc_fuzz_state before, after;
} mc_fuzz_hist;

static size_t mcf_lo(size_t a, size_t c) { return a < c ? a : c; }
static size_t mcf_hi(size_t a, size_t c) { return a < c ? c : a; }

/* Naive mirror of the primary-preserving normalise. */
static void mcf_norm(mc_fuzz_state *s) {
    int i, j, w;
    for (i = 2; i < s->n; i++) {
        mc_fuzz_range key = s->cs[i];
        j = i;
        while (j > 1 &&
               (mcf_lo(key.anchor, key.caret) < mcf_lo(s->cs[j - 1].anchor, s->cs[j - 1].caret) ||
                (mcf_lo(key.anchor, key.caret) == mcf_lo(s->cs[j - 1].anchor, s->cs[j - 1].caret) &&
                 mcf_hi(key.anchor, key.caret) < mcf_hi(s->cs[j - 1].anchor, s->cs[j - 1].caret)))) {
            s->cs[j] = s->cs[j - 1];
            j--;
        }
        s->cs[j] = key;
    }
    w = 1;
    for (i = 1; i < s->n; i++) {
        size_t lo = mcf_lo(s->cs[i].anchor, s->cs[i].caret);
        size_t hi = mcf_hi(s->cs[i].anchor, s->cs[i].caret);
        size_t plo = mcf_lo(s->cs[0].anchor, s->cs[0].caret);
        size_t phi = mcf_hi(s->cs[0].anchor, s->cs[0].caret);
        if (lo == plo && hi == phi) continue;
        if (w > 1 && lo == mcf_lo(s->cs[w - 1].anchor, s->cs[w - 1].caret) &&
            hi == mcf_hi(s->cs[w - 1].anchor, s->cs[w - 1].caret))
            continue;
        s->cs[w] = s->cs[i];
        w++;
    }
    s->n = w;
}

/* Naive mirror of replace_many over a plain byte buffer: the input ranges are
 * already distinct, non-overlapping and at grapheme boundaries. */
static void mcf_apply(mc_fuzz_state *s, const char *const *texts, const size_t *lens) {
    struct mcf_e {
        size_t lo, hi, idx, out_end;
    } e[8], key;
    char buf[MC_FUZZ_CAP];
    size_t pos = 0, out = 0, end_of[8];
    ptrdiff_t delta = 0;
    int i, j, k, m = s->n;

    for (i = 0; i < m; i++) {
        e[i].lo = mcf_lo(s->cs[i].anchor, s->cs[i].caret);
        e[i].hi = mcf_hi(s->cs[i].anchor, s->cs[i].caret);
        e[i].idx = (size_t)i;
        e[i].out_end = 0;
        end_of[i] = 0;
    }
    for (i = 1; i < m; i++) {
        key = e[i];
        j = i;
        while (j > 0 && key.lo < e[j - 1].lo) {
            e[j] = e[j - 1];
            j--;
        }
        e[j] = key;
    }
    for (k = 0; k < m; k++) {
        e[k].out_end = e[k].lo + (size_t)delta + lens[e[k].idx];
        delta += (ptrdiff_t)lens[e[k].idx] - (ptrdiff_t)(e[k].hi - e[k].lo);
    }
    for (k = 0; k < m; k++) {
        memcpy(buf + out, s->text + pos, e[k].lo - pos);
        out += e[k].lo - pos;
        memcpy(buf + out, texts[e[k].idx], lens[e[k].idx]);
        out += lens[e[k].idx];
        pos = e[k].hi;
        end_of[e[k].idx] = e[k].out_end;
    }
    memcpy(buf + out, s->text + pos, s->len - pos);
    out += s->len - pos;
    buf[out] = '\0';
    memcpy(s->text, buf, out + 1);
    s->len = out;
    for (i = 0; i < m; i++) {
        s->cs[i].anchor = end_of[i];
        s->cs[i].caret = end_of[i];
    }
    mcf_norm(s);
}

static void mcf_compare(const yamd_doc *doc, const mc_fuzz_state *s) {
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    int i;
    YAMD_CHECK_STR(yamd_doc_text(doc), s->text);
    YAMD_CHECK_INT(doc->len, s->len);
    YAMD_CHECK(yamd_utf8_valid(yamd_doc_text(doc), doc->len));
    YAMD_CHECK_INT(cs->count, (size_t)s->n);
    if (cs->count != (size_t)s->n) return;
    for (i = 0; i < s->n; i++) {
        YAMD_CHECK_INT(cs->items[i].anchor, s->cs[i].anchor);
        YAMD_CHECK_INT(cs->items[i].caret, s->cs[i].caret);
    }
}

/* FR-WYS-024: L2 固定种子随机差分（300 轮）：随机做多光标批量替换、单光标旧接口
 * 输入、撤销/重做，每轮与朴素字符数组 + 光标列表模型逐字节、逐光标对照；
 * 全程文档是合法 UTF-8 且每个光标 offset 都在字素边界上。 */
static void case_multi_cursor_fuzz(void) {
    yamd_doc doc;
    yamd_random rng;
    mc_fuzz_state cur;
    mc_fuzz_hist *hist = (mc_fuzz_hist *)calloc(MC_FUZZ_HIST, sizeof *hist);
    mc_fuzz_hist *redo = (mc_fuzz_hist *)calloc(MC_FUZZ_HIST, sizeof *redo);
    int hist_n = 0, redo_n = 0;
    int round;
    static const char *vocab[6] = { "", "x", "ab", "中", "😀", "xyz" };

    YAMD_CHECK(hist != NULL && redo != NULL);
    if (!hist || !redo) {
        free(hist);
        free(redo);
        return;
    }
    yamd_random_seed(&rng, 0x4D43F024u);
    yamd_fixture_clock_install();
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    memset(&cur, 0, sizeof cur);
    cur.n = 1;
    cur.cs[0].anchor = cur.cs[0].caret = 0;
    mcf_compare(&doc, &cur);

    for (round = 0; round < 300; round++) {
        uint32_t op;
        yamd_fixture_clock_advance(2.0); /* every edit is its own undo step */
        op = yamd_random_below(&rng, 100u);
        if (op < 55) {
            /* multi-cursor batch */
            size_t bounds[64];
            int nb = 0, i, n, pick[8];
            size_t bi = 0;
            const char *texts[8];
            size_t lens[8];
            size_t anchors[8], carets[8];
            mc_fuzz_state before;
            yamd_caret_set ranges;
            int changed = 0;

            bounds[nb++] = 0;
            while (bi < cur.len && nb < 63) {
                bi = yamd_grapheme_next(cur.text, cur.len, bi);
                if (bi > 0 && bi <= cur.len) bounds[nb++] = bi;
            }
            n = 2 + (int)yamd_random_below(&rng, 2u);
            if (n > nb) n = nb;
            if (n < 2) continue;
            {
                int got = 0, guard = 0;
                while (got < n && guard < 200) {
                    int cand = (int)yamd_random_below(&rng, (uint32_t)nb);
                    int dup = 0, j;
                    guard++;
                    for (j = 0; j < got; j++)
                        if (pick[j] == cand) dup = 1;
                    if (!dup) pick[got++] = cand;
                }
                if (got < n) continue;
                for (i = 1; i < n; i++) {
                    int key = pick[i], j = i;
                    while (j > 0 && key < pick[j - 1]) {
                        pick[j] = pick[j - 1];
                        j--;
                    }
                    pick[j] = key;
                }
            }
            for (i = 0; i < n; i++) {
                anchors[i] = bounds[pick[i]];
                carets[i] = bounds[pick[i]];
            }
            if (yamd_random_below(&rng, 2u)) {
                int which = (int)yamd_random_below(&rng, (uint32_t)n);
                int hi_idx = (which + 1 < n ? pick[which + 1] - 1 : nb - 1);
                int target = pick[which] + 1 + (int)yamd_random_below(&rng, 2u);
                if (target > hi_idx) target = hi_idx;
                if (target > pick[which]) carets[which] = bounds[target];
            }
            for (i = 0; i < n; i++) {
                uint32_t v = yamd_random_below(&rng, 6u);
                if (cur.len + 64 > MC_FUZZ_CAP - 64) v = 0;
                texts[i] = vocab[v];
                lens[i] = strlen(texts[i]);
                if (lens[i] > 0) changed = 1;
                if (mcf_hi(anchors[i], carets[i]) > mcf_lo(anchors[i], carets[i])) changed = 1;
            }
            build_set(&ranges, anchors, carets, (size_t)n);
            cur.n = n;
            for (i = 0; i < n; i++) {
                cur.cs[i].anchor = anchors[i];
                cur.cs[i].caret = carets[i];
            }
            if (!changed) {
                /* A batch of nothing is a no-op: no undo step, cursor set kept. */
                mcf_norm(&cur);
                YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
                yamd_caret_set_free(&ranges);
                mcf_compare(&doc, &cur);
                continue;
            }
            before = cur;
            YAMD_CHECK(yamd_doc_set_cursors(&doc, &ranges));
            YAMD_CHECK(yamd_doc_replace_many(&doc, &ranges, texts, lens));
            mcf_apply(&cur, texts, lens);
            if (hist_n < MC_FUZZ_HIST) {
                hist[hist_n].before = before;
                hist[hist_n].after = cur;
                hist_n++;
                redo_n = 0;
            }
            yamd_caret_set_free(&ranges);
        } else if (op < 72) {
            /* legacy single insert at the primary cursor */
            if (cur.len + 4 < MC_FUZZ_CAP) {
                mc_fuzz_state before = cur, next;
                size_t lo = mcf_lo(cur.cs[0].anchor, cur.cs[0].caret);
                size_t hi = mcf_hi(cur.cs[0].anchor, cur.cs[0].caret);
                next = cur;
                memcpy(next.text, cur.text, lo);
                next.text[lo] = 'q';
                memcpy(next.text + lo + 1, cur.text + hi, cur.len - hi);
                next.len = cur.len - (hi - lo) + 1;
                next.text[next.len] = '\0';
                next.n = 1;
                next.cs[0].anchor = next.cs[0].caret = lo + 1;
                YAMD_CHECK(yamd_doc_insert(&doc, "q", 1));
                cur = next;
                if (hist_n < MC_FUZZ_HIST) {
                    hist[hist_n].before = before;
                    hist[hist_n].after = cur;
                    hist_n++;
                    redo_n = 0;
                }
            }
        } else if (op < 88) {
            if (hist_n > 0 && yamd_doc_can_undo(&doc)) {
                YAMD_CHECK(yamd_doc_undo(&doc));
                hist_n--;
                redo[redo_n++] = hist[hist_n];
                cur = hist[hist_n].before;
            }
        } else {
            if (redo_n > 0 && yamd_doc_can_redo(&doc)) {
                mc_fuzz_hist e = redo[--redo_n];
                YAMD_CHECK(yamd_doc_redo(&doc));
                hist[hist_n++] = e;
                cur = e.after;
            }
        }
        mcf_compare(&doc, &cur);
        {
            const yamd_caret_set *cs = yamd_doc_cursors(&doc);
            size_t k;
            for (k = 0; k < cs->count; k++) {
                YAMD_CHECK(yamd_grapheme_is_boundary(yamd_doc_text(&doc), doc.len,
                                                     cs->items[k].anchor));
                YAMD_CHECK(yamd_grapheme_is_boundary(yamd_doc_text(&doc), doc.len,
                                                     cs->items[k].caret));
            }
        }
    }
    yamd_fixture_clock_uninstall();
    yamd_doc_free(&doc);
    free(hist);
    free(redo);
}

/* ---- Step 02 unit cases: paste plan, column maps, pure Alt+drag mapping ---- */

/* FR-WYS-024: paste distribution planner (plan D7) - per-line when line count
 * equals cursor count after dropping one trailing EOL, else broadcast. */
static void case_paste_plan(void) {
    yamd_mc_paste_plan plan;

    YAMD_CHECK(yamd_multicaret_paste_plan("one\ntwo\nthree\n", 14, "\n", 1, 3, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_PER_LINE);
    YAMD_CHECK_INT(plan.count, 3);
    YAMD_CHECK_INT(plan.lines[0].len, 3);
    YAMD_CHECK(memcmp(plan.lines[0].ptr, "one", 3) == 0);
    YAMD_CHECK_INT(plan.lines[1].len, 3);
    YAMD_CHECK(memcmp(plan.lines[1].ptr, "two", 3) == 0);
    YAMD_CHECK_INT(plan.lines[2].len, 5);
    YAMD_CHECK(memcmp(plan.lines[2].ptr, "three", 5) == 0);
    yamd_mc_paste_plan_free(&plan);

    /* Trailing newline is not an extra empty line. */
    YAMD_CHECK(yamd_multicaret_paste_plan("a\n\n", 3, "\n", 1, 2, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_PER_LINE);
    YAMD_CHECK_INT(plan.count, 2);
    YAMD_CHECK_INT(plan.lines[0].len, 1);
    YAMD_CHECK_INT(plan.lines[1].len, 0);
    yamd_mc_paste_plan_free(&plan);

    /* CRLF breaks. */
    YAMD_CHECK(yamd_multicaret_paste_plan("a\r\nb\r\n", 6, "\r\n", 2, 2, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_PER_LINE);
    YAMD_CHECK_INT(plan.lines[0].len, 1);
    YAMD_CHECK(memcmp(plan.lines[0].ptr, "a", 1) == 0);
    YAMD_CHECK_INT(plan.lines[1].len, 1);
    YAMD_CHECK(memcmp(plan.lines[1].ptr, "b", 1) == 0);
    yamd_mc_paste_plan_free(&plan);

    /* No trailing EOL: still per-line when counts match. */
    YAMD_CHECK(yamd_multicaret_paste_plan("x\ny", 3, "\n", 1, 2, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_PER_LINE);
    YAMD_CHECK_INT(plan.count, 2);
    YAMD_CHECK(memcmp(plan.lines[1].ptr, "y", 1) == 0);
    yamd_mc_paste_plan_free(&plan);

    /* Count mismatch, one cursor, no line break or empty text: broadcast. */
    YAMD_CHECK(yamd_multicaret_paste_plan("one\ntwo\nthree\n", 14, "\n", 1, 4, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_BROADCAST);
    YAMD_CHECK_INT(plan.count, 1);
    YAMD_CHECK_INT(plan.lines[0].len, 14);
    yamd_mc_paste_plan_free(&plan);
    YAMD_CHECK(yamd_multicaret_paste_plan("one\ntwo\n", 8, "\n", 1, 1, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_BROADCAST);
    YAMD_CHECK_INT(plan.lines[0].len, 8);
    yamd_mc_paste_plan_free(&plan);
    YAMD_CHECK(yamd_multicaret_paste_plan("solo", 4, "\n", 1, 3, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_BROADCAST);
    YAMD_CHECK_INT(plan.lines[0].len, 4);
    yamd_mc_paste_plan_free(&plan);
    YAMD_CHECK(yamd_multicaret_paste_plan("", 0, "\n", 1, 3, &plan));
    YAMD_CHECK_INT(plan.mode, YAMD_MC_PASTE_BROADCAST);
    YAMD_CHECK_INT(plan.lines[0].len, 0);
    yamd_mc_paste_plan_free(&plan);

    /* Refused: over the cursor limit or bad arguments, plan stays empty. */
    YAMD_CHECK_INT(yamd_multicaret_paste_plan("a\n", 2, "\n", 1, YAMD_MULTI_CARET_MAX + 1, &plan),
                   0);
    YAMD_CHECK_INT(plan.count, 0);
    YAMD_CHECK(plan.lines == NULL);
    YAMD_CHECK_INT(yamd_multicaret_paste_plan("a", 1, NULL, 0, 2, &plan), 0);
    YAMD_CHECK_INT(yamd_multicaret_paste_plan(NULL, 1, "\n", 1, 2, &plan), 0);
}

/* FR-WYS-024: yamd_doc_view_column_offset maps a target x on a source line to
 * the closest character boundary without touching any view state (plan D6). */
static void case_column_offset_rendered(void) {
    yamd_ui *ui = yamd_ui_create(520, 460, 1.0f);
    yamd_doc_view view;
    const char *src =
        "# 标题\n"
        "正文 abc\n"
        "\n"
        "😀😀\n"
        "很短\n"
        "longlonglong line here\n";
    size_t len = strlen(src), off = 0;
    double x = 0.0, y = 0.0, h = 0.0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, len), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 8.0f, 8.0f, 504.0f, 444.0f), 0);

    /* Every line: the x of its own content end maps back to that end. */
    {
        /* Line starts: 0, 9, 20, 21, 30, 37; content ends before '\n'. */
        static const size_t line_content_end_off[] = { 8, 19, 20, 29, 36, 59 };
        static const size_t line_start_off[] = { 0, 9, 20, 21, 30, 37 };
        int line;
        for (line = 1; line <= 6; line++) {
            size_t want = line_content_end_off[line - 1];
            if (yamd_doc_view_caret(&view, want, &x, &y, &h) == 0) {
                off = (size_t)-1;
                YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, line, x, &off), 0);
                YAMD_CHECK_INT(off, want);
            }
            /* Far right and far left clamp to the same content end / start. */
            off = (size_t)-1;
            YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, line, 5000.0, &off), 0);
            YAMD_CHECK_INT(off, want);
            off = (size_t)-1;
            YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, line, -5000.0, &off), 0);
            YAMD_CHECK_INT(off, line_start_off[line - 1]);
        }
    }

    /* A CJK character boundary (after the first ideograph of line 2). */
    if (yamd_doc_view_caret(&view, 12, &x, &y, &h) == 0) {
        off = (size_t)-1;
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, 2, x, &off), 0);
        YAMD_CHECK_INT(off, 12);
    }
    /* Emoji boundary on line 4 (after the first emoji). */
    if (yamd_doc_view_caret(&view, 25, &x, &y, &h) == 0) {
        off = (size_t)-1;
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, 4, x, &off), 0);
        YAMD_CHECK_INT(off, 25);
    }
    /* A short line clamps even when the target is the x of a longer line. */
    if (yamd_doc_view_caret(&view, 50, &x, &y, &h) == 0) {
        off = (size_t)-1;
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, 3, x, &off), 0);
        YAMD_CHECK_INT(off, 20);
        off = (size_t)-1;
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&view, 5, x, &off), 0);
        YAMD_CHECK_INT(off, 36);
    }

    /* Non-mutating: caret, selection, scroll and goal stay untouched. */
    {
        yamd_doc_view v2;
        size_t back = (size_t)-1;
        yamd_doc_view_init(&v2);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&v2, "# 标题\nabc def\n", 16), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&v2, ui, 8.0f, 8.0f, 504.0f, 444.0f), 0);
        v2.caret = 5;
        v2.sel_start = 2;
        v2.sel_end = 4;
        v2.goal_x = 1.25;
        {
            double before_scroll = v2.scroll_y;
            YAMD_CHECK_INT(yamd_doc_view_column_offset(&v2, 1, 5000.0, &back), 0);
            YAMD_CHECK(back <= 8); /* content end of "# 标题" (8 bytes) */
            YAMD_CHECK_INT((int)back, 8);
            YAMD_CHECK_INT((int)v2.caret, 5);
            YAMD_CHECK_INT((int)v2.sel_start, 2);
            YAMD_CHECK_INT((int)v2.sel_end, 4);
            YAMD_CHECK(v2.scroll_y == before_scroll);
            YAMD_CHECK(v2.goal_x == 1.25);
        }
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&v2, 99, 10.0, &back), 1);
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&v2, 0, 10.0, &back), -1);
        YAMD_CHECK_INT(yamd_doc_view_column_offset(NULL, 1, 10.0, &back), -1);
        YAMD_CHECK_INT(yamd_doc_view_column_offset(&v2, 1, 10.0, NULL), -1);
        yamd_doc_view_free(&v2);
    }
    /* Rendered list items hide their "- " marker. The line-start offset of a
     * short item used to snap to the previous block's line end, so a far-right
     * Alt+drag goal picked the end of the line above. Every item must clamp to
     * its own content end. */
    {
        yamd_doc_view lv;
        const char *list =
            "- 中文第一行 short\n"
            "- English second line longer than first\n"
            "- four\n"
            "- 七 short\n"
            "- 第五行这是一个相对比较长的中文句子用来测试夹取\n";
        int item;
        yamd_doc_view_init(&lv);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&lv, list, strlen(list)), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&lv, ui, 8.0f, 8.0f, 504.0f, 444.0f), 0);
        {
            size_t ls = 0;
            for (item = 1; item <= 5; item++) {
                size_t le = ls;
                while (list[le] != '\0' && list[le] != '\n') le++;
                off = 0;
                YAMD_CHECK_INT(yamd_doc_view_column_offset(&lv, item, 5000.0, &off), 0);
                YAMD_CHECK_INT(off, le);
                if (item == 3) {
                    /* Short item "- four": a mid-content x stays inside it. */
                    off = 0;
                    YAMD_CHECK_INT(yamd_doc_view_column_offset(&lv, 3, 120.0, &off), 0);
                    YAMD_CHECK(off >= ls + 2 && off <= le);
                }
                ls = le + 1;
            }
        }
        yamd_doc_view_free(&lv);
    }
    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: Ctrl+S (SAVE) must not collapse the caret set; a command outside
 * the whitelist still does. */
static void case_save_keeps_multi(void) {
    YAMD_CHECK(yamd_app_command_preserves_multi(YAMD_CMD_SAVE));
    YAMD_CHECK(yamd_app_command_preserves_multi(YAMD_CMD_UNDO));
    YAMD_CHECK(yamd_app_command_preserves_multi(YAMD_CMD_SOURCE_MODE));
    YAMD_CHECK(!yamd_app_command_preserves_multi(YAMD_CMD_BOLD));
}

/* FR-WYS-024: source-mode column helpers - yamd_editor_column_offset and
 * yamd_editor_offset_rect, the primitives the source view's Alt+drag uses. */
static void case_column_offset_source(void) {
    yamd_ui *ui = yamd_ui_create(520, 460, 1.0f);
    yamd_doc doc;
    yamd_editor_view ev;
    const char *src = "ab\n中文123\n\nxy\n";
    size_t len = strlen(src);
    float rx = 0.0f, ry = 0.0f, rh = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, len));
    yamd_editor_init(&ev);
    /* Document lines: 1 "ab" (0), 2 "中文123" (3), 3 "" (12), 4 "xy" (13). */
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 4);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 1, 1), 0);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 1, 2), 1);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 1, 3), 2);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 1, 99), 2); /* clamp, no break */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 1), 3);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 2), 6);  /* after 中 */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 3), 9);  /* after 文 */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 4), 10); /* after '1' */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 5), 11); /* after '2' */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 2, 99), 12);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 3, 5), 13); /* empty line: its start */
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 4, 2), 15);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 4, 3), 16);
    YAMD_CHECK_INT(yamd_editor_column_offset(&doc, 4, 99), 16);
    YAMD_CHECK_INT(yamd_editor_column_offset(NULL, 1, 1), 0);

    doc.caret = doc.anchor = 6;
    yamd_editor_paint(&ev, ui, &doc, 8.0f, 8.0f, 504.0f, 444.0f);
    YAMD_CHECK_INT(yamd_editor_offset_rect(&ev, yamd_ui_ctx(ui), &doc, 6, &rx, &ry, &rh), 0);
    YAMD_CHECK_NEAR((double)rx, (double)ev.caret_x, 0.01);
    YAMD_CHECK_NEAR((double)ry, (double)ev.caret_y, 0.01);
    YAMD_CHECK_NEAR((double)rh, (double)ev.caret_h, 0.01);
    YAMD_CHECK_INT(yamd_editor_offset_rect(NULL, yamd_ui_ctx(ui), &doc, 6, &rx, &ry, &rh), -1);
    YAMD_CHECK_INT(yamd_editor_offset_rect(&ev, NULL, &doc, 6, &rx, &ry, &rh), -1);
    yamd_doc_free(&doc);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: pure Alt+drag mapping (plan D6, compute_alt_drag_carets) driven
 * through the source-column resolver: vertical drag gives one point cursor per
 * line, horizontal drag gives each line its own selection, CRLF never crosses
 * its line break, and spans over the limit fail without a partial set. */
static int tc_col_resolver(void *user, int line, double target, size_t *out) {
    const yamd_doc *doc = (const yamd_doc *)user;
    int col = (int)(target + 0.5);
    if (col < 1) col = 1;
    *out = yamd_editor_column_offset(doc, line, col);
    return 0;
}

static int tc_fail_resolver(void *user, int line, double target, size_t *out) {
    (void)user;
    (void)line;
    (void)target;
    (void)out;
    return 1;
}

static void case_drag_pure(void) {
    const char *src =
        "一二三四五六\n"
        "ab中文cd\n"
        "😀x\n"
        "\n"
        "short\n"
        "最后一行很长很长\n";
    yamd_doc doc;
    yamd_caret_set out;
    size_t len = strlen(src);
    int line;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, len));
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 6);

    /* 1) Line 1 col 3 -> line 6 col 3: six point cursors, primary on line 6. */
    yamd_caret_set_init(&out);
    YAMD_CHECK_INT(yamd_mc_drag_carets(&doc, 1, 6, 3.0, 3.0, tc_col_resolver, &doc, &out), 1);
    YAMD_CHECK_INT(out.count, 6);
    {
        size_t want6 = yamd_editor_column_offset(&doc, 6, 3);
        size_t want[5];
        int i;
        YAMD_CHECK_INT(out.items[0].anchor, want6);
        YAMD_CHECK_INT(out.items[0].caret, want6);
        for (line = 1; line <= 5; line++) want[line - 1] = yamd_editor_column_offset(&doc, line, 3);
        /* rest sorted ascending by lo, each a point cursor */
        {
            int k;
            size_t tmp[5];
            for (i = 0; i < 5; i++) tmp[i] = want[i];
            for (i = 1; i < 5; i++) {
                size_t key = tmp[i];
                int j = i;
                while (j > 0 && key < tmp[j - 1]) {
                    tmp[j] = tmp[j - 1];
                    j--;
                }
                tmp[j] = key;
            }
            for (k = 0; k < 5; k++) {
                YAMD_CHECK_INT(out.items[k + 1].anchor, tmp[k]);
                YAMD_CHECK_INT(out.items[k + 1].caret, tmp[k]);
            }
        }
    }
    yamd_caret_set_free(&out);

    /* 2) Horizontal drag col 2 -> col 4 across lines 1..6: per-line selection. */
    yamd_caret_set_init(&out);
    YAMD_CHECK_INT(yamd_mc_drag_carets(&doc, 1, 6, 2.0, 4.0, tc_col_resolver, &doc, &out), 1);
    YAMD_CHECK_INT(out.count, 6);
    {
        size_t a6 = yamd_editor_column_offset(&doc, 6, 2);
        size_t b6 = yamd_editor_column_offset(&doc, 6, 4);
        YAMD_CHECK_INT(out.items[0].anchor, a6);
        YAMD_CHECK_INT(out.items[0].caret, b6);
        for (line = 1; line <= 5; line++) {
            size_t a = yamd_editor_column_offset(&doc, line, 2);
            size_t b = yamd_editor_column_offset(&doc, line, 4);
            size_t lo = a < b ? a : b, hi = a < b ? b : a;
            int i, found = 0;
            for (i = 1; i < (int)out.count; i++) {
                size_t ilo = out.items[i].anchor < out.items[i].caret ? out.items[i].anchor
                                                                      : out.items[i].caret;
                size_t ihi = out.items[i].anchor < out.items[i].caret ? out.items[i].caret
                                                                      : out.items[i].anchor;
                if (ilo == lo && ihi == hi) found = 1;
            }
            YAMD_CHECK(found);
        }
    }
    yamd_caret_set_free(&out);

    /* 3) CRLF document: no endpoint lands inside or past a line break. */
    {
        yamd_doc crlf;
        const char *s = "aa\r\nbbbb\r\ncc\r\n";
        size_t cols[3];
        yamd_doc_init(&crlf);
        YAMD_CHECK(yamd_doc_set_text(&crlf, s, strlen(s)));
        cols[0] = 2;  /* content end of "aa" */
        cols[1] = 6;  /* "bbbb" content end: 3+4 */
        cols[2] = 12; /* "cc" content end: 9+2 */
        yamd_caret_set_init(&out);
        YAMD_CHECK_INT(yamd_mc_drag_carets(&crlf, 1, 3, 3.0, 3.0, tc_col_resolver, &crlf, &out),
                       1);
        YAMD_CHECK_INT(out.count, 3);
        {
            size_t i;
            for (i = 0; i < out.count; i++) {
                size_t pts[2];
                int k;
                pts[0] = out.items[i].anchor;
                pts[1] = out.items[i].caret;
                for (k = 0; k < 2; k++) {
                    int touched_break = 0;
                    if (pts[k] > 0 && (s[pts[k] - 1] == '\r' || s[pts[k] - 1] == '\n'))
                        touched_break = 1;
                    if (pts[k] < strlen(s) && (s[pts[k]] == '\n'))
                        touched_break = 1;
                    YAMD_CHECK(!touched_break);
                }
                YAMD_CHECK(pts[0] == cols[0] || pts[0] == cols[1] || pts[0] == cols[2]);
            }
        }
        yamd_caret_set_free(&out);
        yamd_doc_free(&crlf);
    }

    /* 4) Resolver failure: fails cleanly with no partial set. */
    yamd_caret_set_init(&out);
    YAMD_CHECK(yamd_caret_set_reserve(&out, 3));
    out.items[0].anchor = out.items[0].caret = 7;
    out.count = 1;
    YAMD_CHECK_INT(yamd_mc_drag_carets(&doc, 1, 6, 1.0, 1.0, tc_fail_resolver, &doc, &out), 0);
    YAMD_CHECK_INT(out.count, 0);
    YAMD_CHECK_INT(yamd_mc_drag_carets(&doc, 1, 6, 1.0, 1.0, NULL, &doc, &out), 0);
    YAMD_CHECK_INT(out.count, 0);
    yamd_caret_set_free(&out);

    /* 5) Span over YAMD_MULTI_CARET_MAX: refused, never truncated. */
    {
        yamd_doc big;
        size_t i, cap = (size_t)YAMD_MULTI_CARET_MAX + 8;
        char *buf = (char *)malloc(cap * 2 + 1);
        YAMD_CHECK(buf != NULL);
        if (buf) {
            for (i = 0; i < cap; i++) {
                buf[i * 2] = 'a';
                buf[i * 2 + 1] = '\n';
            }
            buf[cap * 2] = '\0';
            yamd_doc_init(&big);
            YAMD_CHECK(yamd_doc_set_text(&big, buf, cap * 2));
            if (yamd_doc_line_count(&big) > YAMD_MULTI_CARET_MAX) {
                yamd_caret_set_init(&out);
                YAMD_CHECK_INT(yamd_mc_drag_carets(&big, 1, yamd_doc_line_count(&big), 1.0, 1.0,
                                                   tc_col_resolver, &big, &out),
                               0);
                YAMD_CHECK_INT(out.count, 0);
                yamd_caret_set_free(&out);
            }
            yamd_doc_free(&big);
            free(buf);
        }
    }
    yamd_doc_free(&doc);
}

/* ---- Step 02 UI cases (TC-MC-1xx): real app frames driven through CUI ---- */

static void mc_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    if (cmd != YAMD_CMD_NONE) (void)yamd_app_command(app, cmd);
}

static void mc_frames(yamd_app *app, yamd_ui *ui, int n) {
    while (n-- > 0) mc_frame(app, ui);
}

static void mc_tap_key(yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    cui_input_key(ctx, key, false, mods);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
}

/* Chord keys that route through the shell command table (Ctrl+Z, Ctrl+B) need
 * the key held across a frame: down -> frame -> up -> frame. */
static void mc_chord(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    mc_frame(app, ui);
    cui_input_key(ctx, key, false, mods);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    mc_frame(app, ui);
}

/* Window-space point at the centre of `offset`'s caret in the rendered view. */
static void mc_render_point(const yamd_app *app, size_t offset, float *wx, float *wy) {
    double x = 0.0, y = 0.0, h = 0.0;
    if (yamd_doc_view_caret(&app->shell.view, offset, &x, &y, &h) != 0) {
        *wx = *wy = -1.0f;
        return;
    }
    *wx = app->shell.canvas_x + (float)x;
    *wy = app->shell.canvas_y + (float)(y - yamd_doc_view_scroll_y(&app->shell.view) + h * 0.5);
}

/* Window-space point at the centre of `offset`'s caret in the source view. */
static void mc_source_point(yamd_app *app, yamd_ui *ui, size_t offset, float *wx, float *wy) {
    float x = 0.0f, y = 0.0f, h = 0.0f;
    if (yamd_editor_offset_rect(&app->shell.editor, yamd_ui_ctx(ui), &app->doc, offset, &x, &y,
                                &h) != 0) {
        *wx = *wy = -1.0f;
        return;
    }
    *wx = app->shell.canvas_x + x;
    *wy = app->shell.canvas_y + y + h * 0.5f;
}

/* Press Alt, press the left button at (x0,y0), drag to (x1,y1), release. */
static void mc_alt_drag(yamd_app *app, yamd_ui *ui, float x0, float y0, float x1, float y1) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_ALT);
    cui_input_mouse_move(ctx, x0, y0);
    mc_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    mc_frame(app, ui);
    cui_input_mouse_move(ctx, x0 + (x1 - x0) * 0.5f, y0 + (y1 - y0) * 0.5f);
    mc_frame(app, ui);
    cui_input_mouse_move(ctx, x1, y1);
    mc_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    mc_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    mc_frame(app, ui);
}

static int mc_has_point(const yamd_doc *doc, size_t off) {
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    size_t i;
    for (i = 0; i < cs->count; i++)
        if (cs->items[i].anchor == off && cs->items[i].caret == off) return 1;
    return 0;
}

static int mc_has_range(const yamd_doc *doc, size_t lo, size_t hi) {
    const yamd_caret_set *cs = yamd_doc_cursors(doc);
    size_t i;
    for (i = 0; i < cs->count; i++) {
        size_t a = cs->items[i].anchor, c = cs->items[i].caret;
        size_t ilo = a < c ? a : c, ihi = a < c ? c : a;
        if (ilo == lo && ihi == hi) return 1;
    }
    return 0;
}

/* Sets a multi-cursor set directly on the document and runs a frame. */
static void mc_set_points(yamd_app *app, yamd_ui *ui, const size_t *offsets, size_t n) {
    yamd_caret_set set;
    size_t i;
    yamd_caret_set_init(&set);
    if (yamd_caret_set_reserve(&set, n)) {
        for (i = 0; i < n; i++) {
            set.items[i].anchor = offsets[i];
            set.items[i].caret = offsets[i];
        }
        set.count = n;
        (void)yamd_doc_set_cursors(&app->doc, &set);
    }
    mc_frame(app, ui);
    yamd_caret_set_free(&set);
}

/* FR-WYS-024: rendered-view Alt+drag places a point cursor on every source
 * line it crosses (blank separator lines included) with the moving end as
 * primary; the text is not edited and no undo entry is created. */
static void case_alt_drag_rendered_vertical(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src =
        "alpha one\n\n"      /* line 1: start 0,  blank line 2 at 10 */
        "bravo two\n\n"      /* line 3: start 11, blank line 4 at 21 */
        "charlie three\n\n"  /* line 5: start 22, blank line 6 at 36 */
        "delta four\n\n"     /* line 7: start 37, blank line 8 at 48 */
        "echo five\n\n"      /* line 9: start 49, blank line 10 at 59 */
        "foxtrot six\n";     /* line 11: start 60 */
    float wx0 = 0.0f, wy0 = 0.0f, wx1 = 0.0f, wy1 = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);

    /* Paragraph lines carry col 3 (start + 2): 2, 13, 24, 39, 51, 62. */
    mc_render_point(&app, 2, &wx0, &wy0);
    mc_render_point(&app, 62, &wx1, &wy1);
    YAMD_CHECK(wx0 > 0.0f && wy1 > wy0);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);

    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 11);
    YAMD_CHECK_INT(app.doc.caret, 62); /* primary = the moving end */
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 62);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 13));
    YAMD_CHECK(mc_has_point(&app.doc, 24));
    YAMD_CHECK(mc_has_point(&app.doc, 39));
    YAMD_CHECK(mc_has_point(&app.doc, 51));
    YAMD_CHECK(mc_has_point(&app.doc, 62));
    /* Blank separator lines clamp to their own (empty) content start. */
    YAMD_CHECK(mc_has_point(&app.doc, 10));
    YAMD_CHECK(mc_has_point(&app.doc, 21));
    YAMD_CHECK(mc_has_point(&app.doc, 36));
    YAMD_CHECK(mc_has_point(&app.doc, 48));
    YAMD_CHECK(mc_has_point(&app.doc, 59));
    YAMD_CHECK_INT(yamd_doc_can_undo(&app.doc), 0); /* not an edit */
    YAMD_CHECK_INT(app.shell.alt_drag_active, 0);

    /* Upward drag from paragraph 4 back to paragraph 1: primary is the top
     * line (the moving end); lines 1..7 all get a cursor. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_render_point(&app, 39, &wx0, &wy0);
    mc_render_point(&app, 2, &wx1, &wy1);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 7);
    YAMD_CHECK_INT(app.doc.caret, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 10));
    YAMD_CHECK(mc_has_point(&app.doc, 13));
    YAMD_CHECK(mc_has_point(&app.doc, 21));
    YAMD_CHECK(mc_has_point(&app.doc, 24));
    YAMD_CHECK(mc_has_point(&app.doc, 36));
    YAMD_CHECK(mc_has_point(&app.doc, 39));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: horizontal drift under one glyph keeps point cursors (dead
 * zone); a real horizontal drag gives every crossed line its own selection
 * from the press column to the moving column. */
static void case_alt_drag_rendered_horizontal(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha one\n\nbravo two\n\ncharlie three\n\n";
    const char *cjk = "春夏秋冬\n\n东西南北\n\n风雨雷电\n\n";
    float wx0 = 0.0f, wy0 = 0.0f, wx1 = 0.0f, wy1 = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;

    /* Dead zone: press at offset 2, move to the third paragraph's row but
     * only 2pt right. Lines 1..5 all stay point cursors. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_render_point(&app, 2, &wx0, &wy0);
    mc_render_point(&app, 24, &wx1, &wy1);
    mc_alt_drag(&app, ui, wx0, wy0, wx1 + 2.0f, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 5);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 10));
    YAMD_CHECK(mc_has_point(&app.doc, 13));
    YAMD_CHECK(mc_has_point(&app.doc, 21));
    YAMD_CHECK(mc_has_point(&app.doc, 24));

    /* Real horizontal drag over three full-width CJK paragraphs (equal glyph
     * widths): press at col 2 of line 1 (offset 3), release at col 4 of the
     * third paragraph's line (offset 37) -> each paragraph selects cols 2..4
     * while blank separator lines stay points. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, cjk, strlen(cjk)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_render_point(&app, 3, &wx0, &wy0);
    mc_render_point(&app, 37, &wx1, &wy1);
    YAMD_CHECK(wx1 > wx0 + 20.0f);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 5);
    YAMD_CHECK(mc_has_range(&app.doc, 3, 9));   /* line 1: 春夏 */
    YAMD_CHECK(mc_has_range(&app.doc, 17, 23)); /* line 3: 东西 */
    YAMD_CHECK(mc_has_range(&app.doc, 31, 37)); /* line 5: 风雨 */
    YAMD_CHECK(mc_has_point(&app.doc, 13));     /* blank line 2 */
    YAMD_CHECK(mc_has_point(&app.doc, 27));     /* blank line 4 */
    /* Primary is the moving end's range (line 5). */
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].anchor, 31);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 37);
    /* FR-WYS-024: no selection toolbar in multi-cursor mode. */
    mc_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: source mode places multi-cursors with the same Alt+drag, using
 * grapheme columns per line. */
static void case_alt_drag_source(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha\nbravo\ncharlie\ndelta\n";
    float wx0 = 0.0f, wy0 = 0.0f, wx1 = 0.0f, wy1 = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 0;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);

    mc_source_point(&app, ui, 2, &wx0, &wy0);
    mc_source_point(&app, ui, 22, &wx1, &wy1);
    YAMD_CHECK(wx0 > 0.0f && wy1 > wy0);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 4);
    YAMD_CHECK_INT(app.doc.caret, 22);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 8));
    YAMD_CHECK(mc_has_point(&app.doc, 14));

    /* Horizontal selection in source mode: cols 3..6 of lines 1..3. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_source_point(&app, ui, 2, &wx0, &wy0);
    mc_source_point(&app, ui, 17, &wx1, &wy1);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_range(&app.doc, 2, 5));
    YAMD_CHECK(mc_has_range(&app.doc, 8, 11));
    YAMD_CHECK(mc_has_range(&app.doc, 14, 17));
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].anchor, 14);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 17);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: the cursor set survives idle frames, ESC folds to the primary
 * with nothing edited, and an ordinary click collapses and places the caret. */
static void case_escape_and_click_collapse(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha\nbravo\ncharlie\n";
    size_t pts[3] = { 2, 8, 14 };
    float wx = 0.0f, wy = 0.0f;
    cui_ctx *ctx;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    mc_set_points(&app, ui, pts, 3);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);

    /* Idle frames keep the set. */
    mc_frames(&app, ui, 3);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* ESC folds to the primary cursor. */
    mc_tap_key(ui, CUI_KEY_ESCAPE, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 1);
    YAMD_CHECK_INT(app.doc.caret, 2);
    YAMD_CHECK_INT(app.doc.anchor, 2);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_can_undo(&app.doc), 0);

    /* Ordinary click: collapses to a single caret at the clicked byte. */
    mc_set_points(&app, ui, pts, 3);
    mc_render_point(&app, 5, &wx, &wy);
    cui_input_mouse_move(ctx, wx, wy);
    mc_frame(&app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    mc_frames(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 1);
    YAMD_CHECK_INT(app.doc.caret, 5);
    YAMD_CHECK_INT(app.doc.anchor, 5);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 5);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: typed text goes to every cursor in one undoable batch, and
 * Ctrl+Z / Ctrl+Shift+Z restore the cursor set with the text. */
static void case_multi_typing_undo(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "a\nb\nc\n";
    size_t pts[3] = { 0, 2, 4 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    mc_set_points(&app, ui, pts, 3);

    cui_input_text(yamd_ui_ctx(ui), "Z");
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Za\nZb\nZc\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 4));
    YAMD_CHECK(mc_has_point(&app.doc, 7));
    YAMD_CHECK(app.doc.modified != 0);

    mc_chord(&app, ui, CUI_KEY_Z, CUI_MOD_PRIMARY);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 0));
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 4));

    mc_chord(&app, ui, CUI_KEY_Z, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Za\nZb\nZc\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 4));
    YAMD_CHECK(mc_has_point(&app.doc, 7));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: Backspace/Delete across cursors - selections are removed, point
 * cursors eat one grapheme; an offset-0 Backspace keeps its cursor. */
static void case_multi_delete(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "abc\ndef\nghi\n";
    size_t anchors[3] = { 1, 5, 9 };
    size_t carets[3] = { 2, 5, 10 };
    yamd_caret_set set;
    size_t i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;

    /* Ranges [1,2) "b", point 5 (after "d"), [9,10) "h": Backspace removes
     * "b", "d", "h". */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    yamd_caret_set_init(&set);
    YAMD_CHECK(yamd_caret_set_reserve(&set, 3));
    for (i = 0; i < 3; i++) {
        set.items[i].anchor = anchors[i];
        set.items[i].caret = carets[i];
    }
    set.count = 3;
    YAMD_CHECK(yamd_doc_set_cursors(&app.doc, &set));
    mc_frame(&app, ui);
    mc_tap_key(ui, CUI_KEY_BACKSPACE, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ac\nef\ngi\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 3));
    YAMD_CHECK(mc_has_point(&app.doc, 7));

    /* One undo restores the bytes and the three original ranges; redo re-applies. */
    (void)yamd_app_command(&app, YAMD_CMD_UNDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_range(&app.doc, 1, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 5));
    YAMD_CHECK(mc_has_range(&app.doc, 9, 10));
    (void)yamd_app_command(&app, YAMD_CMD_REDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ac\nef\ngi\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);

    /* Delete (forward) on the same shape: sel "b", sel "h", point 4 (before
     * "d") removes "b", "d", "h" as well. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    carets[1] = 4;
    for (i = 0; i < 3; i++) {
        set.items[i].anchor = anchors[i];
        set.items[i].caret = carets[i];
    }
    set.count = 3;
    YAMD_CHECK(yamd_doc_set_cursors(&app.doc, &set));
    mc_frame(&app, ui);
    mc_tap_key(ui, CUI_KEY_DELETE, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "ac\nef\ngi\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);

    /* Backspace at offset 0 is a no-op that keeps its cursor; the other
     * cursor deletes the newline before it. */
    {
        size_t zero_pts[2] = { 0, 3 };
        YAMD_CHECK(yamd_doc_set_text(&app.doc, "ab\ncd\n", 6));
        mc_set_points(&app, ui, zero_pts, 2);
        mc_tap_key(ui, CUI_KEY_BACKSPACE, 0);
        mc_frame(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abcd\n");
        YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
        YAMD_CHECK(mc_has_point(&app.doc, 0));
        YAMD_CHECK(mc_has_point(&app.doc, 2));
    }
    yamd_caret_set_free(&set);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: Enter inserts the document's EOL at every cursor (LF and CRLF). */
static void case_multi_enter_eol(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    size_t pts[2] = { 0, 2 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;

    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\nb\n", 4));
    mc_set_points(&app, ui, pts, 2);
    mc_tap_key(ui, CUI_KEY_ENTER, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "\na\n\nb\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 4));

    /* CRLF document: Enter inserts \r\n at each cursor. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\r\nb\r\n", 6));
    app.doc.eol = YAMD_EOL_CRLF;
    pts[0] = 0;
    pts[1] = 3;
    mc_set_points(&app, ui, pts, 2);
    mc_tap_key(ui, CUI_KEY_ENTER, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "\r\na\r\n\r\nb\r\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 7));

    /* One undo removes both inserted breaks and restores the cursors. */
    (void)yamd_app_command(&app, YAMD_CMD_UNDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a\r\nb\r\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 0));
    YAMD_CHECK(mc_has_point(&app.doc, 3));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: arrows move every cursor (Shift extends), and a non-cursor
 * command (Ctrl+B) folds to the primary first. */
static void case_multi_move_and_whitelist(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "abcdef\n";
    size_t pts[3] = { 0, 2, 4 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    mc_set_points(&app, ui, pts, 3);

    mc_tap_key(ui, CUI_KEY_RIGHT, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 3));
    YAMD_CHECK(mc_has_point(&app.doc, 5));

    mc_tap_key(ui, CUI_KEY_RIGHT, CUI_MOD_SHIFT);
    mc_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_range(&app.doc, 1, 2));
    YAMD_CHECK(mc_has_range(&app.doc, 3, 4));
    YAMD_CHECK(mc_has_range(&app.doc, 5, 6));

    /* Ctrl+B is not on the whitelist: fold to the primary selection first. */
    mc_chord(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: Paste with several cursors - per-line distribution when line
 * count matches (one trailing EOL ignored), broadcast otherwise; single
 * cursor uses the unchanged insert. */
static void case_multi_paste(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    size_t pts[3] = { 0, 2, 4 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;

    /* 3 cursors, 3 clipboard lines -> one line each. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\nb\nc\n", 6));
    mc_set_points(&app, ui, pts, 3);
    yamd_ui_clipboard_set(ui, "1\n2\n3");
    (void)yamd_app_command(&app, YAMD_CMD_PASTE);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1a\n2b\n3c\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 1));
    YAMD_CHECK(mc_has_point(&app.doc, 4));
    YAMD_CHECK(mc_has_point(&app.doc, 7));

    /* Trailing EOL is not an extra line: 3 lines for 3 cursors. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\nb\nc\n", 6));
    mc_set_points(&app, ui, pts, 3);
    yamd_ui_clipboard_set(ui, "x\ny\nz\n");
    (void)yamd_app_command(&app, YAMD_CMD_PASTE);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xa\nyb\nzc\n");

    /* One clipboard line for 3 cursors -> broadcast to every cursor. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\nb\nc\n", 6));
    mc_set_points(&app, ui, pts, 3);
    yamd_ui_clipboard_set(ui, "XYZ");
    (void)yamd_app_command(&app, YAMD_CMD_PASTE);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "XYZa\nXYZb\nXYZc\n");

    /* Two clipboard lines for 3 cursors -> whole text at every cursor. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "a\nb\nc\n", 6));
    mc_set_points(&app, ui, pts, 3);
    yamd_ui_clipboard_set(ui, "p\nq\n");
    (void)yamd_app_command(&app, YAMD_CMD_PASTE);
    mc_frame(&app, ui);
    /* Two lines for three cursors: the whole text is broadcast at each. */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "p\nq\na\np\nq\nb\np\nq\nc\n");

    /* Single cursor: plain insert, unchanged. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "ab\n", 3));
    app.doc.caret = app.doc.anchor = 1;
    (void)yamd_caret_set_clear_to_single(&app.doc.cursors, 1, 1);
    yamd_ui_clipboard_set(ui, "Q\nR");
    (void)yamd_app_command(&app, YAMD_CMD_PASTE);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "aQ\nRb\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: Copy joins the non-empty selections in document order; Cut also
 * deletes them in one batch and shifts the remaining cursors. With no
 * selection at all, Copy keeps the single-cursor whole-line behaviour. */
static void case_multi_copy_cut(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "aa bb\ncc dd\n";
    size_t anchors[2] = { 0, 6 };
    size_t carets[2] = { 2, 8 };
    yamd_caret_set set;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    mc_frame(&app, ui);

    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    yamd_caret_set_init(&set);
    YAMD_CHECK(yamd_caret_set_reserve(&set, 2));
    for (i = 0; i < 2; i++) {
        set.items[i].anchor = anchors[i];
        set.items[i].caret = carets[i];
    }
    set.count = 2;
    YAMD_CHECK(yamd_doc_set_cursors(&app.doc, &set));
    mc_frame(&app, ui);

    YAMD_CHECK(yamd_app_command(&app, YAMD_CMD_COPY));
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "aa\ncc");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].anchor, 0);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[1].anchor, 6);

    YAMD_CHECK(yamd_app_command(&app, YAMD_CMD_CUT));
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "aa\ncc");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), " bb\n dd\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 0));
    YAMD_CHECK(mc_has_point(&app.doc, 4));

    /* One undo brings both cut selections back with their cursor ranges. */
    (void)yamd_app_command(&app, YAMD_CMD_UNDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_range(&app.doc, 0, 2));
    YAMD_CHECK(mc_has_range(&app.doc, 6, 8));

    /* Only point cursors: Copy falls back to the primary line, set kept. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "abc\ndef\n", 8));
    {
        size_t pts[2] = { 1, 6 };
        mc_set_points(&app, ui, pts, 2);
    }
    YAMD_CHECK(yamd_app_command(&app, YAMD_CMD_COPY));
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "abc\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);

    yamd_caret_set_free(&set);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: a drag ending on a selection still hides the selection toolbar,
 * and dragging past the last line clamps; a drag inside one line is one
 * selection. */
static void case_alt_drag_clamp_and_toolbar(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha one\n\nbravo two\n\ncharlie three\n";
    float wx0 = 0.0f, wy0 = 0.0f, wx1 = 0.0f, wy1 = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;

    /* Drag well below the window: the line clamps to the last one. Paragraph
     * lines (1, 3, 5) plus the two blank separators (10, 13, 21, 24...). */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_render_point(&app, 2, &wx0, &wy0);
    mc_render_point(&app, 24, &wx1, &wy1);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, app.shell.canvas_y + app.shell.canvas_h + 200.0f);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 5);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 10));
    YAMD_CHECK(mc_has_point(&app.doc, 13));
    YAMD_CHECK(mc_has_point(&app.doc, 21));
    YAMD_CHECK(mc_has_point(&app.doc, 24));
    mc_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.toolbar_visible, 0);

    /* One-line horizontal drag: exactly one selection, no extra cursors. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    app.doc.caret = app.doc.anchor = 0;
    mc_frames(&app, ui, 2);
    mc_render_point(&app, 2, &wx0, &wy0);
    mc_render_point(&app, 5, &wx1, &wy1);
    mc_alt_drag(&app, ui, wx0, wy0, wx1, wy1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 1);
    YAMD_CHECK(mc_has_range(&app.doc, 2, 5));
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].anchor, 2);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->items[0].caret, 5);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: IME-style multi-character commit inserts the whole string at
 * every cursor, and undo/redo restore text and cursors in the rendered view. */
static void case_multi_ime_commit(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    size_t pts[2] = { 0, 2 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "x\ny\n", 4));
    mc_set_points(&app, ui, pts, 2);

    cui_input_text(yamd_ui_ctx(ui), "中文");
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "中文x\n中文y\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 6));
    YAMD_CHECK(mc_has_point(&app.doc, 14));

    (void)yamd_app_command(&app, YAMD_CMD_UNDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "x\ny\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 0));
    YAMD_CHECK(mc_has_point(&app.doc, 2));

    (void)yamd_app_command(&app, YAMD_CMD_REDO);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "中文x\n中文y\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, 6));
    YAMD_CHECK(mc_has_point(&app.doc, 14));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: the caret-limit message has a Chinese translation and switches
 * with the UI language. */
static void case_mc_i18n_limit_message(void) {
    yamd_i18n_set_language("en");
    YAMD_CHECK_STR(YAMD_T("Too many carets (limit %d)"), "Too many carets (limit %d)");
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK_STR(YAMD_T("Too many carets (limit %d)"), "光标数量过多（上限 %d）");
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
}

/* FR-WYS-024: switching views keeps the cursor set; ESC without cursors and
 * single-cursor editing still behave exactly as before. */
static void case_multi_view_switch(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    size_t pts[3] = { 2, 8, 14 };

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "alpha\nbravo\ncharlie\n", 20));
    mc_set_points(&app, ui, pts, 3);

    YAMD_CHECK(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE));
    mc_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.render, 0);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);

    YAMD_CHECK(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE));
    mc_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    YAMD_CHECK(mc_has_point(&app.doc, 2));
    YAMD_CHECK(mc_has_point(&app.doc, 8));
    YAMD_CHECK(mc_has_point(&app.doc, 14));

    /* Single cursor regression: ESC does nothing, typing inserts once. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "hello\n", 6));
    app.doc.caret = app.doc.anchor = 5;
    (void)yamd_caret_set_clear_to_single(&app.doc.cursors, 5, 5);
    mc_frame(&app, ui);
    mc_tap_key(ui, CUI_KEY_ESCAPE, 0);
    mc_frame(&app, ui);
    cui_input_text(yamd_ui_ctx(ui), "!");
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello!\n");
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* FR-WYS-024: idle frames do not re-render or scroll, and a read-only
 * document keeps its cursor set while TEXT, Backspace, Paste and Cut leave
 * every byte and cursor untouched. */
static void case_multi_idle_and_readonly(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "alpha\nbravo\ncharlie\n";
    size_t pts[3] = { 2, 8, 14 };
    size_t rev_before;
    double scroll_before;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    mc_set_points(&app, ui, pts, 3);

    rev_before = app.doc.revision;
    scroll_before = yamd_doc_view_scroll_y(&app.shell.view);
    mc_frames(&app, ui, 20);
    YAMD_CHECK_INT(app.doc.revision, rev_before);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) == scroll_before);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);

    /* Read-only: the set exists, but no input edits the document. */
    app.doc.readonly_user = 1;
    cui_input_text(yamd_ui_ctx(ui), "Z");
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    mc_tap_key(ui, CUI_KEY_BACKSPACE, 0);
    mc_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    yamd_ui_clipboard_set(ui, "p\nq\nr\n");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PASTE), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CUT), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 3);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-MC-117: full rendered-window regression in a document containing a link,
 * a table, a Mermaid fence and a GitHub Alert. Two-cursor insertion followed
 * by one Ctrl+Z restores the exact source bytes, cursor snapshots and HTML. */
static char *mc_render_html_copy(const char *src) {
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_buf html;
    char *out = NULL;
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    md = yamd_md_parse(src, strlen(src), &opt);
    YAMD_CHECK(md != NULL);
    if (!md) return NULL;
    yamd_md_buf_init(&html);
    yamd_md_render_html(md, &html);
    if (html.data) {
        size_t n = strlen(html.data);
        out = (char *)malloc(n + 1);
        if (out) memcpy(out, html.data, n + 1);
    } else {
        out = (char *)malloc(1);
        if (out) out[0] = '\0';
    }
    yamd_md_buf_free(&html);
    yamd_md_free(md);
    return out;
}

static void case_multi_rich_doc_undo(void) {
    static const char *src =
        "# Title\n\n"
        "[link](https://example.com)\n\n"
        "| a | b |\n"
        "| --- | --- |\n"
        "| 1 | 2 |\n\n"
        "```mermaid\n"
        "graph TD\n"
        "A-->B\n"
        "```\n\n"
        "> [!NOTE]\n"
        "> note text\n\n"
        "alpha\n"
        "bravo\n";
    yamd_ui *ui = yamd_ui_create(900, 700, 1.0f);
    yamd_app app;
    size_t pts[2];
    char *before;
    char *after;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    pts[0] = (size_t)(strstr(src, "alpha") - src);
    pts[1] = (size_t)(strstr(src, "bravo") - src);
    before = mc_render_html_copy(src);
    YAMD_CHECK(before != NULL);
    yamd_app_init(&app);
    app.shell.render = 1;
    YAMD_CHECK(yamd_doc_set_text(&app.doc, src, strlen(src)));
    mc_frames(&app, ui, 2);
    mc_set_points(&app, ui, pts, 2);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    yamd_ui_push_text(ui, "X");
    mc_frames(&app, ui, 3);
    YAMD_CHECK(strcmp(yamd_doc_text(&app.doc), src) != 0);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "Xalpha") != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "Xbravo") != NULL);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    mc_frames(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
    YAMD_CHECK_INT(yamd_doc_cursors(&app.doc)->count, 2);
    YAMD_CHECK(mc_has_point(&app.doc, pts[0]));
    YAMD_CHECK(mc_has_point(&app.doc, pts[1]));
    after = mc_render_html_copy(yamd_doc_text(&app.doc));
    YAMD_CHECK(after != NULL);
    if (before && after) YAMD_CHECK_STR(after, before);
    free(before);
    free(after);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static const yamd_test_case k_cases[] = {
    { "TC-MC-001", "多光标模型（FR-WYS-024）：归一化钳制到字边界、稳定排序、去重与主光标保留", 1,
      case_caret_model },
    { "TC-MC-002", "批量替换（FR-WYS-024）：三处选区一次替换，文本与光标映射正确且主光标在首位", 1,
      case_batch_replace },
    { "TC-MC-003", "批量替换（FR-WYS-024）：重叠区间与选区内插入点被拒绝，相邻区间与边界插入点被接受", 1,
      case_batch_reject },
    { "TC-MC-004", "批量替换（FR-WYS-024）：撤销重做恢复文本与前后光标集合", 1, case_undo_redo },
    { "TC-MC-005", "多光标输入合并（FR-WYS-024）：窗口内连续输入合并为一步，超时另起一步", 1,
      case_typing_merge },
    { "TC-MC-006", "多光标输入合并（FR-WYS-024）：删除与输入不合并，各自成独立撤销步", 1,
      case_merge_boundaries },
    { "TC-MC-007", "批量替换分配失败（FR-WYS-024）：任一预分配点失败时文档、光标与历史保持原子不变", 1,
      case_alloc_failure_atomic },
    { "TC-MC-008", "单光标随机对照（FR-WYS-024）：固定种子编辑、删除、导航、撤销重做与朴素模型逐步一致", 2,
      case_single_cursor_oracle },
    { "TC-MC-009", "增量解析等价（FR-WYS-024）：多光标批次的合并脏区交给增量更新后与全量解析一致", 1,
      case_incremental_md },
    { "TC-MC-010", "光标上限（FR-WYS-024）：4096 个光标全链路可用，4097 个被拒绝", 1, case_max_cursors },
    { "TC-MC-011", "快照分配失败与大光标集（FR-WYS-024）：注入失败仍原子，大批次撤销重做恢复全部光标", 1,
      case_snapshot_failure },
    { "TC-MC-012", "别名文本与旧接口折叠（FR-WYS-024）：替换文本引用文档缓冲区仍正确，旧接口调用后只剩主光标", 1,
      case_alias_and_collapse },
    { "TC-MC-013", "混合文档五光标（FR-WYS-024）：CRLF+中文+emoji 五行五光标批量替换逐字节精确、CRLF 保持、脏区恒等式成立、撤销重做完整恢复", 1,
      case_mixed_crlf_five },
    { "TC-MC-014", "双文档与旧接口守卫（FR-WYS-024）：两实例光标集互不影响，旧接口后恒为单光标且与主镜像一致", 1,
      case_two_docs_and_legacy },
    { "TC-MC-015", "多光标差分随机（FR-WYS-024）：固定种子 300 轮批量/单光标/撤销重做与朴素模型逐字节逐光标一致", 2,
      case_multi_cursor_fuzz },
    { "TC-MC-016", "渲染视图列映射（FR-WYS-024）：CJK/emoji/短行/空行/隐藏标记目标 x→最近字边界、夹取不跨换行、不改视图状态", 1,
      case_column_offset_rendered },
    { "TC-MC-116", "多光标命令白名单（FR-WYS-024）：Ctrl+S 保存、撤销、源码模式切换保留光标集；加粗等编辑命令折叠", 1,
      case_save_keeps_multi },
    { "TC-MC-117", "富文档多光标撤销集成（FR-WYS-024）：含链接/表格/Mermaid/GitHub Alert 的文档双光标输入后一次 Ctrl+Z 逐字节恢复原文、光标快照与 HTML 树一致", 2,
      case_multi_rich_doc_undo },
    { "TC-MC-017", "源码视图列映射（FR-WYS-024）：字素列→字节偏移含中文与夹取、offset_rect 与主光标矩形一致", 1,
      case_column_offset_source },
    { "TC-MC-018", "Alt 拖拽纯映射（FR-WYS-024）：竖拖每行一个点光标主光标在终点行、横拖每行选区、CRLF 不跨换行、超限与失败不部分提交", 1,
      case_drag_pure },
    { "TC-MC-091", "多光标粘贴分发（FR-WYS-024）：光标数=行数按行分发、尾换行忽略、CRLF、数量不等/单光标/空文本广播、超限拒绝", 1,
      case_paste_plan },
    { "TC-MC-101", "渲染态 Alt 拖动放置多光标（FR-WYS-024）：竖拖 6 行 6 个点光标、主光标在拖动终点行、文本不变且不产生撤销项，上拖主光标在顶行", 2,
      case_alt_drag_rendered_vertical },
    { "TC-MC-102", "渲染态 Alt 横向拖动（FR-WYS-024）：一字宽死区内仍为点光标，横向拉出选区每行各自非空选区并保留主光标", 2,
      case_alt_drag_rendered_horizontal },
    { "TC-MC-103", "源码态 Alt 拖动放置多光标（FR-WYS-024）：竖拖/横选与渲染态同样映射到每行偏移", 2,
      case_alt_drag_source },
    { "TC-MC-104", "ESC 与普通点击折叠（FR-WYS-024）：空闲帧保留光标集，ESC 折叠到主光标且文档不变，普通点击折叠并把光标放到点击处", 2,
      case_escape_and_click_collapse },
    { "TC-MC-105", "多光标输入与撤销（FR-WYS-024）：键入字符一次写入所有光标，Ctrl+Z 一步恢复文本与光标集，Ctrl+Shift+Z 重做", 2,
      case_multi_typing_undo },
    { "TC-MC-106", "多光标 Backspace/Delete（FR-WYS-024）：选区逐个删除、点光标删前一/后一字素、偏移 0 退格不删且光标保留", 2,
      case_multi_delete },
    { "TC-MC-107", "多光标 Enter（FR-WYS-024）：LF 文档逐光标插入换行，CRLF 文档逐光标插入 \\r\\n，光标落在插入文本之后", 2,
      case_multi_enter_eol },
    { "TC-MC-108", "多光标方向键与命令白名单（FR-WYS-024）：方向键逐光标移动、Shift+方向逐光标扩展选区、Ctrl+B 先折叠到主光标", 2,
      case_multi_move_and_whitelist },
    { "TC-MC-109", "多光标粘贴（FR-WYS-024）：多行剪贴板按行分发、尾换行不计行、单行广播、行数不等广播、单光标保持原行为", 2,
      case_multi_paste },
    { "TC-MC-110", "多光标复制剪切（FR-WYS-024）：Copy 以文档 EOL 连接非空选区、Cut 一次批量删除并平移光标、无选区 Copy 退回主光标整行", 2,
      case_multi_copy_cut },
    { "TC-MC-111", "Alt 拖动边界与选择工具栏（FR-WYS-024）：拖出窗口底边夹取到末行、单行横拖只产生一个选区、多光标下不弹选择工具栏", 2,
      case_alt_drag_clamp_and_toolbar },
    { "TC-MC-112", "多光标 IME 提交与撤销（FR-WYS-024）：一次提交多个中文字符写入每个光标，撤销/重做恢复文本与光标集", 2,
      case_multi_ime_commit },
    { "TC-MC-113", "多光标视图切换与单光标回归（FR-WYS-024）：源码/渲染切换保留光标集，单光标 ESC 与输入行为不变", 2,
      case_multi_view_switch },
    { "TC-MC-114", "多光标空闲与只读（FR-WYS-024）：20 帧空闲 revision 与 scroll 不变，只读下 TEXT/Backspace/Paste/Cut 不改文档字节", 2,
      case_multi_idle_and_readonly },
    { "TC-MC-115", "多光标上限提示词条中文化（FR-WYS-024）：语言切换时提示文案返回中文/英文译文", 1,
      case_mc_i18n_limit_message }
};

const yamd_test_suite yamd_suite_caret = { "caret", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
