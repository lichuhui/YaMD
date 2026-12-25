/* Text kernel cases for M0: what the minimum flow and the editor canvas
 * already need — UTF-8 validity, stepping by character, line counting and
 * newline style. The buffer, grapheme and transaction cases are M1's
 * (docs/06 §6.5.2).
 */
#include "test.h"

#include "fixtures/fixture_clock.h"
#include "fixtures/fixture_random.h"

#include "core/doc.h"
#include "core/grapheme.h"
#include "core/text_util.h"
#include "core/utf8.h"
#include "shell/editor_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void case_insert(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "abc", 3));
    YAMD_CHECK_INT(doc.len, 3);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
    YAMD_CHECK_INT(doc.caret, 3);
    yamd_doc_free(&doc);
}

static void case_multi_edit(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "abc", 3));
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");
    YAMD_CHECK(yamd_doc_insert(&doc, "d", 1));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abd");
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ad");
    yamd_doc_free(&doc);
}

static void case_newline_detection(void) {
    YAMD_CHECK_INT(yamd_text_detect_eol("a\nb\nc\n", 6), YAMD_EOL_LF);
    YAMD_CHECK_INT(yamd_text_detect_eol("a\r\nb\r\nc\r\n", 9), YAMD_EOL_CRLF);
    YAMD_CHECK_INT(yamd_text_detect_eol("a\rb\rc\r", 6), YAMD_EOL_CR);
    /* Mixed: the most frequent wins; a tie goes to LF. */
    YAMD_CHECK_INT(yamd_text_detect_eol("a\nb\r\nc\r\n", 8), YAMD_EOL_CRLF);
    YAMD_CHECK_INT(yamd_text_detect_eol("a\nb\r\n", 5), YAMD_EOL_LF);
    YAMD_CHECK_INT(yamd_text_detect_eol("abc", 3), YAMD_EOL_LF);
}

static void case_line_count(void) {
    YAMD_CHECK_INT(yamd_text_line_count("", 0), 1);
    YAMD_CHECK_INT(yamd_text_line_count("abc", 3), 1);
    YAMD_CHECK_INT(yamd_text_line_count("abc\n", 4), 1);
    YAMD_CHECK_INT(yamd_text_line_count("a\nb", 3), 2);
    YAMD_CHECK_INT(yamd_text_line_count("a\nb\n", 4), 2);
    YAMD_CHECK_INT(yamd_text_line_count("a\n\nb", 4), 3);
}

static void case_line_col(void) {
    int line = 0, col = 0;
    yamd_text_line_col("abc\ndef", 7, 0, &line, &col);
    YAMD_CHECK_INT(line, 1);
    YAMD_CHECK_INT(col, 1);
    yamd_text_line_col("abc\ndef", 7, 5, &line, &col);
    YAMD_CHECK_INT(line, 2);
    YAMD_CHECK_INT(col, 2);
    /* The column counts characters, not bytes: 你好 is two columns. */
    yamd_text_line_col("你好", 6, 6, &line, &col);
    YAMD_CHECK_INT(line, 1);
    YAMD_CHECK_INT(col, 3);
}

/* A caret never lands inside a multi-byte character: deleting 你 leaves the
 * rest whole (docs/04 §4.4.1). */
static void case_backspace_utf8(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    yamd_doc_insert(&doc, "你好", 6);
    YAMD_CHECK_INT(doc.caret, 6);
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_INT(doc.len, 3);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "你");
    YAMD_CHECK(yamd_utf8_valid(doc.buf, doc.len));
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_INT(doc.len, 0);
    YAMD_CHECK_FALSE(yamd_doc_backspace(&doc));   /* nothing left to delete */
    yamd_doc_free(&doc);
}

static void case_utf8_validation(void) {
    YAMD_CHECK(yamd_utf8_valid("abc", 3));
    YAMD_CHECK(yamd_utf8_valid("你好", 6));
    YAMD_CHECK_FALSE(yamd_utf8_valid("\xff", 1));
    YAMD_CHECK_FALSE(yamd_utf8_valid("\xe4\xbd", 2));      /* truncated */
    YAMD_CHECK_FALSE(yamd_utf8_valid("\xed\xa0\x80", 3));  /* surrogate */
    YAMD_CHECK_FALSE(yamd_utf8_valid("\xc0\x80", 2));      /* overlong */
    YAMD_CHECK_FALSE(yamd_doc_insert(&(yamd_doc){ 0 }, "\xff", 1));
}

static void case_utf8_prev(void) {
    YAMD_CHECK_INT(yamd_utf8_prev("abc", 3, 3), 1);
    YAMD_CHECK_INT(yamd_utf8_prev("你好", 6, 6), 3);
    YAMD_CHECK_INT(yamd_utf8_prev("你好", 6, 3), 3);
    YAMD_CHECK_INT(yamd_utf8_prev("a", 1, 0), 0);
}


/* ---- M1: line index, transactions and undo (docs/06 §6.5.2) ---- */

/* TC-TXT-003: mixed newline styles, and the index agrees with them. */
static void case_line_index(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "a\nb\r\nc\rd", strlen("a\nb\r\nc\rd")));
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 4);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 1), 0);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 2), 2);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 3), 5);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 4), 7);
    {
        int line = 0, col = 0;
        yamd_doc_line_col(&doc, 5, &line, &col);
        YAMD_CHECK_INT(line, 3);
        YAMD_CHECK_INT(col, 1);
        yamd_doc_line_col(&doc, 8, &line, &col);
        YAMD_CHECK_INT(line, 4);
        YAMD_CHECK_INT(col, 2);
    }
    /* The free helpers use the same definition of a break. */
    YAMD_CHECK_INT(yamd_text_line_count("a\rb", 3), 2);
    YAMD_CHECK_INT(yamd_text_line_count("a\r\nb", 4), 2);
    YAMD_CHECK_INT(yamd_text_line_count("a\r\n", 3), 1);

    /* Incremental patching of a built index: removing a whole line moves the
     * suffix starts left, and the copy must not clobber a slot it still has to
     * read (the overlap that TC-WYS-019 fuzzing found, making END underflow). */
    YAMD_CHECK(yamd_doc_set_text(&doc, "a\nbb\nccc\ndddd\neeeee\nffffff",
                                 strlen("a\nbb\nccc\ndddd\neeeee\nffffff")));
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 6);
    YAMD_CHECK(yamd_doc_replace(&doc, 2, 5, "", 0));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "a\nccc\ndddd\neeeee\nffffff");
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 5);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 1), 0);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 2), 2);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 3), 6);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 4), 11);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 5), 17);
    /* Insertion is the other direction: the suffix moves right and still has
     * to keep every start. */
    YAMD_CHECK(yamd_doc_replace(&doc, 2, 2, "XX\nYY\n", 6));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "a\nXX\nYY\nccc\ndddd\neeeee\nffffff");
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 7);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 2), 2);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 3), 5);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 4), 8);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 5), 12);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 6), 17);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 7), 23);
    yamd_doc_free(&doc);
}

/* TC-TXT-006: two edits in one transaction; undo and redo restore both the
 * bytes and the selection. */
static void case_transaction_undo(void) {
    /* FR-WYS-008 */
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    doc.caret = 2;
    doc.anchor = 4;
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_replace(&doc, 1, 2, "XY", 2));
    YAMD_CHECK(yamd_doc_replace(&doc, 4, 5, "", 0));
    yamd_doc_end_transaction(&doc);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aXYcef");
    YAMD_CHECK(yamd_doc_can_undo(&doc));
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK_INT(doc.anchor, 4);
    YAMD_CHECK(yamd_doc_can_redo(&doc));
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aXYcef");
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 4);
    yamd_doc_free(&doc);
}

/* TC-TXT-007: five characters typed 100 ms apart are one undo step. */
static void case_input_merge(void) {
    /* FR-WYS-008 */
    yamd_doc doc;
    int i;
    yamd_fixture_clock_install();
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    for (i = 0; i < 5; i++) {
        char c = (char)('a' + i);
        yamd_fixture_clock_advance(0.1);
        YAMD_CHECK(yamd_doc_insert(&doc, &c, 1));
    }
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcde");
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_INT(doc.len, 0);
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcde");
    yamd_doc_free(&doc);
    yamd_fixture_clock_uninstall();
}

/* TC-TXT-008: an insertion before the selection shifts both endpoints. */
static void case_position_mapping(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    doc.caret = 4;
    doc.anchor = 4;
    YAMD_CHECK(yamd_doc_replace(&doc, 1, 1, "XYZ", 3));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aXYZbcdef");
    YAMD_CHECK_INT(doc.caret, 7);
    YAMD_CHECK_INT(doc.anchor, 7);
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcdef");
    YAMD_CHECK_INT(doc.caret, 4);
    yamd_doc_free(&doc);
}

/* TC-TXT-009: the oldest transaction is dropped at the limit; the rest still
 * undo in order. */
static void case_undo_limit(void) {
    /* FR-WYS-008 */
    yamd_doc doc;
    int i;
    yamd_fixture_clock_install();
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    yamd_doc_set_undo_limit(&doc, 3, 0);
    for (i = 0; i < 5; i++) {
        char c = (char)('a' + i);
        yamd_fixture_clock_advance(1.1);
        YAMD_CHECK(yamd_doc_insert(&doc, &c, 1));
    }
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abcde");
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");
    YAMD_CHECK_FALSE(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");
    yamd_doc_free(&doc);
    yamd_fixture_clock_uninstall();
}


/* TC-TXT-005: an offset inside a multi-byte character is refused; the buffer
 * does not change. */
static void case_offset_validity(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "你好", 6));
    YAMD_CHECK_FALSE(yamd_doc_replace(&doc, 1, 6, "x", 1));
    YAMD_CHECK_INT(doc.len, 6);
    YAMD_CHECK_MEM(yamd_doc_text(&doc), "你好", 6);
    YAMD_CHECK_FALSE(yamd_doc_replace(&doc, 0, 4, "x", 1));
    YAMD_CHECK_INT(doc.len, 6);
    YAMD_CHECK_MEM(yamd_doc_text(&doc), "你好", 6);
    YAMD_CHECK(yamd_doc_replace(&doc, 0, 3, "x", 1));
    YAMD_CHECK_INT(doc.len, 4);
    YAMD_CHECK_MEM(yamd_doc_text(&doc), "x好", 4);
    yamd_doc_free(&doc);
}


/* A small reference implementation: the same bytes in one array. It is the
 * oracle for the piece table; ASCII keeps every offset a character boundary. */
static void ref_replace(char *buf, size_t *len, size_t start, size_t end,
                        const char *text, size_t text_len) {
    memmove(buf + start + text_len, buf + end, *len - end);
    if (text_len) memcpy(buf + start, text, text_len);
    *len = *len - (end - start) + text_len;
    buf[*len] = '\0';
}

/* TC-TXT-010-SMOKE: 20 thousand random edits must leave the piece table
 * byte-for-byte equal to the naive array. The full 10-million-operation fuzz
 * (TC-TXT-010) is a later, longer run; this one is fast enough for every CI
 * job and still exercises splits, removals and materialization. */
static void case_random_edits(void) {
    enum { OPS = 20000, CAP = 200000 };
    static const char *const texts[] = { "a", "bc", "\n", "xyz", " " };
    yamd_doc doc;
    yamd_random r;
    char *ref = (char *)malloc(CAP);
    size_t ref_len = 0;
    int i, failed = 0;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    YAMD_CHECK(ref != NULL);
    if (!ref) {
        yamd_doc_free(&doc);
        return;
    }
    ref[0] = '\0';
    yamd_random_seed(&r, 20261210u);

    for (i = 0; i < OPS && !failed; i++) {
        int kind = yamd_random_range(&r, 0, 2);
        size_t start = yamd_random_below(&r, (uint32_t)(ref_len + 1));
        size_t end = start;
        const char *text = "";
        size_t text_len = 0;

        if (kind != 0)
            end = start + yamd_random_below(&r, (uint32_t)(ref_len - start + 1));
        if (kind != 1) {
            const char *pick = texts[yamd_random_below(&r, 5)];
            text = pick;
            text_len = strlen(pick);
        }
        if (!yamd_doc_replace(&doc, start, end, text, text_len)) {
            yamd_test_fail(__FILE__, __LINE__, "random edit",
                           "seed %llu op %d: replace [%lu,%lu) failed",
                           (unsigned long long)r.seed, i,
                           (unsigned long)start, (unsigned long)end);
            failed = 1;
            break;
        }
        ref_replace(ref, &ref_len, start, end, text, text_len);
        if ((i % 1000) == 0) {
            YAMD_CHECK_INT(doc.len, ref_len);
            if (doc.len != ref_len) {
                failed = 1;
                break;
            }
            YAMD_CHECK_MEM(yamd_doc_text(&doc), ref, ref_len);
        }
    }
    if (!failed) {
        YAMD_CHECK_INT(doc.len, ref_len);
        if (doc.len == ref_len) YAMD_CHECK_MEM(yamd_doc_text(&doc), ref, ref_len);
    }
    free(ref);
    yamd_doc_free(&doc);
}


/* TC-TXT-004: combining marks, emoji modifiers, ZWJ sequences, flags and the
 * Hangul/Prepend/SpacingMark classes each stay one cluster. */
static void case_graphemes(void) {
    const char *e_acute = "e\xCC\x81";
    const char *thumb = "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD";
    const char *family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7";
    const char *flags = "\xF0\x9F\x87\xA8\xF0\x9F\x87\xB3\xF0\x9F\x87\xBA\xF0\x9F\x87\xB8";
    const char *hangul = "\xEA\xB0\x80\xE1\x86\xA8";
    const char *prepend = "\xD8\x80" "1";
    const char *spacing = "\xE0\xA4\x95\xE0\xA4\xBE";
    const char *keycap = "1\xEF\xB8\x8F\xE2\x83\xA3";
    yamd_doc doc;

    YAMD_CHECK_INT(yamd_grapheme_next(e_acute, strlen(e_acute), 0), strlen(e_acute));
    YAMD_CHECK_INT(yamd_grapheme_prev(e_acute, strlen(e_acute), strlen(e_acute)), 0);
    YAMD_CHECK_INT(yamd_grapheme_next(thumb, strlen(thumb), 0), strlen(thumb));
    YAMD_CHECK_INT(yamd_grapheme_prev(thumb, strlen(thumb), strlen(thumb)), 0);
    YAMD_CHECK_INT(yamd_grapheme_next(family, strlen(family), 0), strlen(family));
    YAMD_CHECK_INT(yamd_grapheme_prev(family, strlen(family), strlen(family)), 0);
    YAMD_CHECK_INT(yamd_grapheme_next(flags, 8, 0), 8);
    YAMD_CHECK_INT(yamd_grapheme_next(flags, 16, 8), 16);
    YAMD_CHECK_INT(yamd_grapheme_prev(flags, 16, 16), 8);
    YAMD_CHECK_INT(yamd_grapheme_prev(flags, 16, 8), 0);
    YAMD_CHECK_INT(yamd_grapheme_next("\r\n", 2, 0), 2);
    YAMD_CHECK_INT(yamd_grapheme_prev("\r\n", 2, 2), 0);
    YAMD_CHECK_INT(yamd_grapheme_next(hangul, strlen(hangul), 0), strlen(hangul));
    YAMD_CHECK_INT(yamd_grapheme_prev(hangul, strlen(hangul), strlen(hangul)), 0);
    YAMD_CHECK_INT(yamd_grapheme_next(prepend, strlen(prepend), 0), strlen(prepend));
    YAMD_CHECK_INT(yamd_grapheme_next(spacing, strlen(spacing), 0), strlen(spacing));
    YAMD_CHECK_INT(yamd_grapheme_next(keycap, strlen(keycap), 0), strlen(keycap));
    YAMD_CHECK_INT(yamd_grapheme_next("a\x01", 2, 0), 1);
    YAMD_CHECK_INT(yamd_grapheme_prev("a\x01", 2, 2), 1);
    YAMD_CHECK(yamd_grapheme_is_boundary(flags, 16, 0));
    YAMD_CHECK(yamd_grapheme_is_boundary(flags, 16, 8));
    YAMD_CHECK(yamd_grapheme_is_boundary(flags, 16, 16));
    YAMD_CHECK_FALSE(yamd_grapheme_is_boundary(flags, 16, 4));
    YAMD_CHECK(yamd_grapheme_is_boundary(family, strlen(family), strlen(family)));
    YAMD_CHECK_FALSE(yamd_grapheme_is_boundary(family, strlen(family), 4));
    YAMD_CHECK(yamd_grapheme_is_boundary(e_acute, 3, 3));
    YAMD_CHECK_FALSE(yamd_grapheme_is_boundary(e_acute, 3, 1));

    /* The caret and Backspace use the same clusters. */
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "e\xCC\x81x", 4));
    doc.caret = doc.anchor = doc.len;
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 3);
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 0);
    yamd_doc_right(&doc);
    YAMD_CHECK_INT(doc.caret, 3);
    yamd_doc_right(&doc);
    YAMD_CHECK_INT(doc.caret, 4);
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "e\xCC\x81");
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_INT(doc.len, 0);

    YAMD_CHECK(yamd_doc_set_text(&doc, family, strlen(family)));
    doc.caret = doc.anchor = doc.len;
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_INT(doc.len, 0);

    YAMD_CHECK(yamd_doc_set_text(&doc, flags, 16));
    doc.caret = doc.anchor = doc.len;
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 8);
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 0);
    yamd_doc_free(&doc);
}


static size_t put_utf8(unsigned long cp, unsigned char *out) {
    if (cp < 0x80) {
        out[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (unsigned char)(0xC0 | (cp >> 6));
        out[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (unsigned char)(0xE0 | (cp >> 12));
        out[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (unsigned char)(0xF0 | (cp >> 18));
    out[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (unsigned char)(0x80 | (cp & 0x3F));
    return 4;
}

/* TC-TXT-004-UAX: every line of Unicode's GraphemeBreakTest.txt must produce
 * the boundaries the file records. One check covers the file; the first
 * mismatches are reported with their line numbers. */
static void case_uax29_file(void) {
    FILE *f = fopen(YAMD_TEST_DATA_DIR "/GraphemeBreakTest.txt", "rb");
    char line[4096];
    int line_no = 0, failures = 0;

    YAMD_CHECK(f != NULL);
    if (!f) return;
    while (fgets(line, (int)sizeof line, f)) {
        unsigned char text[512];
        size_t expect[256], actual[256];
        size_t len = 0, at = 0;
        int ne = 0, na = 0, bad = 0;
        char *p, *hash;

        line_no++;
        hash = strchr(line, '#');
        if (!hash) continue;        /* a comment or a wrapped tail */
        *hash = '\0';
        p = line;
        while (*p) {
            while (*p == ' ' || *p == '\t') p++;
            if (!*p) break;
            if ((unsigned char)p[0] == 0xC3 &&
                ((unsigned char)p[1] == 0xB7 || (unsigned char)p[1] == 0x97)) {
                if ((unsigned char)p[1] == 0xB7 && ne < (int)(sizeof expect / sizeof expect[0]))
                    expect[ne++] = len;   /* a break before the next code point */
                p += 2;
            } else {
                char *end;
                unsigned long cp = strtoul(p, &end, 16);
                if (end == p) break;
                if (len + 4 > sizeof text) break;
                len += put_utf8(cp, text + len);
                p = end;
            }
        }
        /* The final break marker is the end of the text, not a cluster start. */
        while (ne > 0 && expect[ne - 1] == len) ne--;
        if (ne == 0 || expect[0] != 0) { expect[0] = 0; ne = 1; }
        if (len) {
            actual[na++] = 0;
            while (at < len) {
                size_t next = yamd_grapheme_next((const char *)text, len, at);
                if (next <= at || next > len) {
                    bad = 1;
                    break;
                }
                at = next;
                if (at < len && na < (int)(sizeof actual / sizeof actual[0]))
                    actual[na++] = at;
            }
            if (at != len) bad = 1;
        } else {
            actual[na++] = 0;
        }
        if (na != ne || memcmp(actual, expect, (size_t)ne * sizeof *expect) != 0)
            bad = 1;
        if (bad) {
            size_t k = 0;
            while (k < (size_t)ne && k < (size_t)na && expect[k] == actual[k]) k++;
            if (failures < 20)
                yamd_test_fail(__FILE__, __LINE__, "GraphemeBreakTest.txt",
                               "line %d boundary %lu: expected %lu, got %lu",
                               line_no, (unsigned long)k,
                               k < (size_t)ne ? (unsigned long)expect[k] : 0,
                               k < (size_t)na ? (unsigned long)actual[k] : 0);
            failures++;
        }
    }
    fclose(f);
    YAMD_CHECK_INT(failures, 0);
}

/* Extra M1 kernel paths that the milestone cases do not need but the coverage
 * gate measures: the UTF-8 helpers and the document's edge paths. */
static void case_utf8_helpers(void) {
    char out[8];
    char bad[2];
    size_t used;

    bad[0] = 'a';
    bad[1] = (char)-1;
    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode('A', out, sizeof out, &used), 1);
    YAMD_CHECK_INT(used, 1);
    YAMD_CHECK_INT((unsigned char)out[0], 'A');

    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode(0x00E9, out, sizeof out, &used), 2);
    YAMD_CHECK_INT(used, 2);
    YAMD_CHECK_INT((unsigned char)out[0], 0xC3);
    YAMD_CHECK_INT((unsigned char)out[1], 0xA9);

    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode(0x4F60, out, sizeof out, &used), 3);
    YAMD_CHECK_INT((unsigned char)out[0], 0xE4);
    YAMD_CHECK_INT((unsigned char)out[1], 0xBD);
    YAMD_CHECK_INT((unsigned char)out[2], 0xA0);

    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode(0x1F600, out, sizeof out, &used), 4);
    YAMD_CHECK_INT((unsigned char)out[0], 0xF0);
    YAMD_CHECK_INT((unsigned char)out[1], 0x9F);
    YAMD_CHECK_INT((unsigned char)out[2], 0x98);
    YAMD_CHECK_INT((unsigned char)out[3], 0x80);

    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode(0xD800, out, sizeof out, &used), 0);
    YAMD_CHECK_INT(yamd_utf8_encode(0x110000, out, sizeof out, &used), 0);
    YAMD_CHECK_INT(yamd_utf8_encode('A', out, 1, &used), 0);
    used = 0;
    YAMD_CHECK_INT(yamd_utf8_encode('A', out, 2, &used), 1);
    YAMD_CHECK_INT(yamd_utf8_encode('A', out, sizeof out, NULL), 1);

    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, 0), 0);
    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, 1), 2);
    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, 2), 4);
    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, 3), 5);
    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, 4), 5);
    YAMD_CHECK_INT(yamd_utf8_line_start("a\nb\nc", 5, -1), 0);
    YAMD_CHECK_INT(yamd_utf8_prev(bad, 2, 2), 1);
}

static void case_doc_edges(void) {
    yamd_doc doc;
    char lines[200];
    size_t i;
    int line = 0, col = 0;

    yamd_doc_init(&doc);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "");
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 1);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 0), 0);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 2), 0);
    yamd_doc_line_col(&doc, 99, &line, &col);
    YAMD_CHECK_INT(line, 1);
    YAMD_CHECK_INT(col, 1);
    YAMD_CHECK_FALSE(yamd_doc_insert(&doc, NULL, 1));
    YAMD_CHECK_FALSE(yamd_doc_undo(&doc));
    YAMD_CHECK_FALSE(yamd_doc_redo(&doc));
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
    YAMD_CHECK_FALSE(yamd_doc_can_redo(&doc));
    yamd_doc_begin_transaction(&doc);
    yamd_doc_begin_transaction(&doc);
    yamd_doc_end_transaction(&doc);
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));

    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    YAMD_CHECK(yamd_doc_replace(&doc, 0, 0, "", 0));
    YAMD_CHECK_FALSE(yamd_doc_replace(&doc, 0, 0, NULL, 1));
    YAMD_CHECK_FALSE(yamd_doc_replace(&doc, 3, 1, "x", 1));
    yamd_doc_line_col(&doc, 0, NULL, &col);
    yamd_doc_line_col(&doc, 0, &line, NULL);
    yamd_text_line_col("abc", 3, 1, NULL, &col);
    yamd_text_line_col("abc", 3, 1, &line, NULL);
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK_FALSE(yamd_doc_undo(&doc));
    YAMD_CHECK_FALSE(yamd_doc_redo(&doc));
    yamd_doc_end_transaction(&doc);
    doc.caret = 5;
    doc.anchor = 2;
    YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abXf");
    doc.caret = 3;
    doc.anchor = 1;
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 1);
    YAMD_CHECK_INT(doc.anchor, 1);
    doc.caret = 1;
    doc.anchor = 3;
    yamd_doc_right(&doc);
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);

    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    doc.caret = 5;
    doc.anchor = 2;
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abf");

    YAMD_CHECK(yamd_doc_set_text(&doc, "abcdef", 6));
    doc.caret = 3;
    doc.anchor = 3;
    YAMD_CHECK(yamd_doc_replace(&doc, 1, 5, "XY", 2));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aXYf");
    YAMD_CHECK_INT(doc.caret, 3);
    YAMD_CHECK_INT(doc.anchor, 3);

    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_line_col(&doc, 99, &line, &col);
    YAMD_CHECK_INT(line, 1);
    YAMD_CHECK_INT(col, 4);

    yamd_doc_set_undo_limit(&doc, 1, 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "a", 1));
    yamd_doc_end_transaction(&doc);
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "b", 1));
    yamd_doc_end_transaction(&doc);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "a");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");

    /* A byte-limited history trims even when the step count is unlimited. */
    yamd_doc_set_undo_limit(&doc, 0, 1);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "a", 1));
    yamd_doc_end_transaction(&doc);
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "b", 1));
    yamd_doc_end_transaction(&doc);
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "a");

    /* Grow the undo array past its initial capacity. */
    yamd_doc_set_undo_limit(&doc, 0, 0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    for (i = 0; i < 20; i++) {
        yamd_doc_begin_transaction(&doc);
        YAMD_CHECK(yamd_doc_insert(&doc, "a", 1));
        yamd_doc_end_transaction(&doc);
    }
    YAMD_CHECK(yamd_doc_can_undo(&doc));

    /* A new edit after undo clears the redo stack. */
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK(yamd_doc_can_redo(&doc));
    YAMD_CHECK(yamd_doc_insert(&doc, "b", 1));
    YAMD_CHECK_FALSE(yamd_doc_can_redo(&doc));

    /* A clock that goes backwards must not merge into the previous step. */
    yamd_fixture_clock_install();
    yamd_fixture_clock_set(0.0);
    YAMD_CHECK(yamd_doc_set_text(&doc, "", 0));
    YAMD_CHECK(yamd_doc_insert(&doc, "a", 1));
    yamd_fixture_clock_set(2.0);
    YAMD_CHECK(yamd_doc_insert(&doc, "b", 1));
    yamd_fixture_clock_set(1.0);
    YAMD_CHECK(yamd_doc_insert(&doc, "c", 1));
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ab");
    yamd_fixture_clock_uninstall();

    for (i = 0; i < 100; i++) {
        lines[2 * i] = 'a';
        lines[2 * i + 1] = '\n';
    }
    YAMD_CHECK(yamd_doc_set_text(&doc, lines, sizeof lines));
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 100);
    YAMD_CHECK_INT(yamd_doc_line_start(&doc, 100), 198);

    yamd_text_line_col("a\r\nb", 4, 2, &line, &col);
    YAMD_CHECK_INT(line, 1);
    YAMD_CHECK_INT(col, 3);
    yamd_text_line_col("a\r\nb", 4, 3, &line, &col);
    YAMD_CHECK_INT(line, 2);
    YAMD_CHECK_INT(col, 1);
    YAMD_CHECK(yamd_doc_set_path(&doc, NULL));
    yamd_doc_free(&doc);
}

static void oom_reset(yamd_doc *doc) {
    yamd_doc_test_fail_alloc_after(-1);
    yamd_doc_free(doc);
    yamd_doc_init(doc);
}

/* Allocation failures must not corrupt the document: every edit either
 * completes or leaves the old text and history intact. The seam fails the
 * allocation after `k` successes, so the loop walks each allocation site. */
static void case_alloc_failures(void) {
    yamd_doc doc;
    char big[201];
    char lines[81];
    size_t i;
    int k, ok, count;

    memset(big, 'x', 200);
    big[200] = '\0';
    for (i = 0; i < 80; i += 2) {
        lines[i] = 'a';
        lines[i + 1] = '\n';
    }
    lines[80] = '\0';

    yamd_doc_init(&doc);

    /* Growing the original buffer fails on an empty document. */
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_set_text(&doc, big, 200));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "");
    YAMD_CHECK_INT(doc.len, 0);

    /* The root piece fails while the old buffer still fits. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "old", 3));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_set_text(&doc, "new", 3));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "old");

    /* The buffer grows, then the root piece fails; the old text survives. */
    yamd_doc_test_fail_alloc_after(1);
    YAMD_CHECK_FALSE(yamd_doc_set_text(&doc, big, 200));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "old");

    /* An unedited document's text is its own buffer: there is no cache to
     * materialize, so a failed allocation cannot lose it (the shortcut
     * yamd_doc_text takes, TC-LAY-014). */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, big, 200));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), big);
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), big);

    /* The first edit seeds the cached buffer and later edits patch it in
     * place, so reading the text after an edit allocates nothing: a forced
     * allocation failure does not lose the edited document. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, big, 200));
    YAMD_CHECK(yamd_doc_insert(&doc, "Z", 1));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "Zxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "Zxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");

    /* A transaction allocation fails; no edit is recorded. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_insert(&doc, "X", 1));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));

    /* Backspace's transaction allocation fails the same way. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_to_end(&doc);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_backspace(&doc));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));

    /* A failed begin_transaction leaves the editor usable. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_test_fail_alloc_after(0);
    yamd_doc_begin_transaction(&doc);
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_FALSE(doc.txn_open);
    YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "Xabc");

    /* Walk every allocation in replace: transaction growth, the removed and
     * inserted copies, the three piece nodes and the added-buffer growth. */
    for (k = 0; k <= 8; k++) {
        oom_reset(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
        yamd_doc_begin_transaction(&doc);
        yamd_doc_test_fail_alloc_after(k);
        ok = yamd_doc_replace(&doc, 1, 2, "Z", 1);
        yamd_doc_test_fail_alloc_after(-1);
        if (ok) {
            YAMD_CHECK_STR(yamd_doc_text(&doc), "aZc");
        } else {
            YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
        }
        yamd_doc_end_transaction(&doc);
    }

    /* An implicit transaction fails before any piece is touched. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_replace(&doc, 0, 0, "X", 1));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));

    /* Committing fails: the edit stays, but it is not undoable. */
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    yamd_doc_begin_transaction(&doc);
    YAMD_CHECK(yamd_doc_replace(&doc, 1, 2, "Z", 1));
    yamd_doc_test_fail_alloc_after(0);
    yamd_doc_end_transaction(&doc);
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "aZc");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));

    /* Undo: two piece nodes, then the redo-stack growth. */
    for (k = 0; k <= 3; k++) {
        oom_reset(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
        YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
        yamd_doc_test_fail_alloc_after(k);
        ok = yamd_doc_undo(&doc);
        yamd_doc_test_fail_alloc_after(-1);
        if (k < 2) {
            YAMD_CHECK_FALSE(ok);
            YAMD_CHECK_STR(yamd_doc_text(&doc), "Xabc");
            YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
        } else if (k == 2) {
            YAMD_CHECK_FALSE(ok);
            YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
            YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
            YAMD_CHECK_FALSE(yamd_doc_can_redo(&doc));
        } else {
            YAMD_CHECK(ok);
            YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
            YAMD_CHECK(yamd_doc_can_redo(&doc));
        }
    }

    /* Redo: the two piece nodes and the inserted piece. */
    for (k = 0; k <= 2; k++) {
        oom_reset(&doc);
        YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
        YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
        YAMD_CHECK(yamd_doc_undo(&doc));
        yamd_doc_test_fail_alloc_after(k);
        ok = yamd_doc_redo(&doc);
        yamd_doc_test_fail_alloc_after(-1);
        YAMD_CHECK_FALSE(ok);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "abc");
        YAMD_CHECK_FALSE(yamd_doc_can_redo(&doc));
    }

    /* A clean redo restores the text and the undo entry. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "abc", 3));
    YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
    YAMD_CHECK(yamd_doc_undo(&doc));
    YAMD_CHECK(yamd_doc_redo(&doc));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "Xabc");
    YAMD_CHECK(yamd_doc_can_undo(&doc));

    /* The line index: cache growth, the initial table and its grow step. */
    oom_reset(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, lines, 80));
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 0);
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK_INT(yamd_doc_line_count(&doc), 40);

    /* Keep the cache, invalidate only the line table. */
    YAMD_CHECK(yamd_doc_set_text(&doc, lines, 80));
    YAMD_CHECK_STR(yamd_doc_text(&doc), lines);
    for (k = 0; k <= 2; k++) {
        yamd_doc_test_fail_alloc_after(k);
        count = yamd_doc_line_count(&doc);
        yamd_doc_test_fail_alloc_after(-1);
        if (k < 2) {
            YAMD_CHECK_INT(count, 0);
        } else {
            YAMD_CHECK_INT(count, 40);
        }
    }

    /* The path copy fails without clearing the current path. */
    yamd_doc_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_doc_set_path(&doc, "a.md"));
    yamd_doc_test_fail_alloc_after(-1);
    YAMD_CHECK(doc.path == NULL);
    YAMD_CHECK(yamd_doc_set_path(&doc, "a.md"));
    YAMD_CHECK_STR(doc.path, "a.md");

    yamd_doc_free(&doc);
}

/* TC-TXT-M1-SELECT: the selection API - the ordered range, select all, Shift's
 * extend, the word a double click picks, and Delete as the mirror of backspace.
 * Word rules: letters/digits/underscore and every non-ASCII code point are
 * word characters (a Chinese phrase is one word), spaces and tabs form their
 * own run, and anything else is one grapheme. */
static void case_selection_api(void) {
    yamd_doc doc;
    size_t a = 0, b = 0;
    yamd_doc_init(&doc);

    /* No selection: the call says so and leaves the outputs alone. */
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "hello world", 11), 1);
    a = 77; b = 88;
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &a, &b), 0);
    YAMD_CHECK_INT((int)a, 77);
    YAMD_CHECK_INT((int)b, 88);

    /* The range is ordered whichever end is the anchor. */
    doc.anchor = 2; doc.caret = 7;
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 7);
    doc.anchor = 7; doc.caret = 2;
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 7);

    /* Extend moves the caret and leaves the anchor. */
    doc.anchor = 5; doc.caret = 5;
    yamd_doc_extend(&doc, 1);
    yamd_doc_extend(&doc, 1);
    yamd_doc_extend(&doc, 1);
    YAMD_CHECK_INT((int)doc.caret, 8);
    YAMD_CHECK_INT((int)doc.anchor, 5);
    yamd_doc_extend(&doc, -1);
    YAMD_CHECK_INT((int)doc.caret, 7);
    YAMD_CHECK_INT((int)doc.anchor, 5);

    /* Select all, both ways are the same range. */
    yamd_doc_select_all(&doc);
    YAMD_CHECK_INT(yamd_doc_selection(&doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 11);

    /* Typing over a selection replaces it; so does backspace and Delete. */
    doc.anchor = 6; doc.caret = 11;
    YAMD_CHECK_INT(yamd_doc_insert(&doc, "there", 5), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello there");
    YAMD_CHECK_INT((int)doc.caret, 11);
    YAMD_CHECK_INT(yamd_doc_has_selection(&doc), 0);
    doc.anchor = 0; doc.caret = 6;
    YAMD_CHECK_INT(yamd_doc_backspace(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "there");
    YAMD_CHECK_INT((int)doc.caret, 0);
    doc.anchor = 0; doc.caret = 2;
    YAMD_CHECK_INT(yamd_doc_delete(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ere");
    /* Delete with no selection: the character after the caret. */
    doc.caret = doc.anchor = 3; /* the end */
    YAMD_CHECK_INT(yamd_doc_delete(&doc), 0);
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_doc_delete(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "ee");
    YAMD_CHECK_INT((int)doc.caret, 1);

    /* The word at a byte, for a double click. */
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "  foo_bar baz\nqux", 17), 1);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 3, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 9); /* "foo_bar" */
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 2, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 9);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 0, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 2); /* the spaces are a run of their own */
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 10, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 10);
    YAMD_CHECK_INT((int)b, 13); /* "baz" */
    /* A Chinese phrase has no spaces: the whole run is one word. */
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "\xe4\xbd\xa0\xe5\xa5\xbd\xe4\xb8\x96\xe7\x95\x8c ok", 15), 1);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 3, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 12);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 13, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 13);
    YAMD_CHECK_INT((int)b, 15);
    /* A Chinese character next to an ASCII letter is the same word: both are
     * word characters. */
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "\xe4\xbd\xa0\xe5\xa5\xbdok", 8), 1);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 0, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 8);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 4, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 8);
    /* Punctuation is a run of its own, like the spaces. */
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "a--b", 4), 1);
    YAMD_CHECK_INT(yamd_doc_word_at(&doc, 1, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 1);
    YAMD_CHECK_INT((int)b, 3);

    yamd_doc_free(&doc);
}

static const yamd_test_case k_cases[] = {
    { "TC-TXT-M0-001", "插入：向空缓冲区插入 abc 后读到 abc", 1, case_insert },
    { "TC-TXT-M0-002", "多处编辑：插入、删除、移动后的内容正确", 1, case_multi_edit },
    { "TC-TXT-M0-003", "换行符识别：三种换行符与混用时的多数风格", 1, case_newline_detection },
    { "TC-TXT-M0-004", "行数统计：末尾换行不额外产生一行", 1, case_line_count },
    { "TC-TXT-M0-005", "行列换算：列按字符计数而不是字节", 1, case_line_col },
    { "TC-TXT-M0-006", "退格：删除一个多字节字符后缓冲区仍是合法 UTF-8", 1, case_backspace_utf8 },
    { "TC-TXT-M0-007", "UTF-8 校验：截断、代理项、过长编码都被拒绝", 1, case_utf8_validation },
    { "TC-TXT-M0-008", "前一个字符：多字节字符的边界正确", 1, case_utf8_prev },
    /* AC-M1-1 wants the M1 numbers; these two behaviors are the ones the M0
     * cases above already prove, so the same functions are registered again
     * rather than copied. */
    { "TC-TXT-001", "插入：向空缓冲区插入 abc 后读到 abc", 1, case_insert },
    { "TC-TXT-002", "多处编辑：插入、删除、移动后的内容正确", 1, case_multi_edit },
    { "TC-TXT-003", "行索引：LF、CRLF、CR 混用时的行数与各行起点", 1, case_line_index },
    { "TC-TXT-004", "字素簇：组合字符、肤色修饰、ZWJ、旗帜、Hangul 与中文标点", 1, case_graphemes },
    { "TC-TXT-004-UAX", "UAX #29 官方测试：GraphemeBreakTest.txt 全部一致", 1, case_uax29_file },
    { "TC-TXT-005", "偏移合法性：落在多字节字符中间的偏移被拒绝", 1, case_offset_validity },
    { "TC-TXT-006", "事务撤销：一个事务两处修改，撤销与重做逐字节恢复", 1, case_transaction_undo },
    { "TC-TXT-007", "输入合并：100 毫秒内输入 5 个字符，撤销一次全部消失", 1, case_input_merge },
    { "TC-TXT-008", "位置映射：选区之前插入 3 个字节，两个端点各加 3", 1, case_position_mapping },
    { "TC-TXT-009", "撤销上限：超过上限时最早的事务被丢弃，撤销仍正确", 1, case_undo_limit },
    { "TC-TXT-010-SMOKE", "随机编辑对照：2 万次编辑后与朴素实现逐字节一致", 2, case_random_edits },
    { "TC-TXT-M1-UTF8", "UTF-8 辅助：编码、行起点与非法字节回退", 1, case_utf8_helpers },
    { "TC-TXT-M1-EDGE", "文档边界：空文档、选区反向、映射、撤销上限与行索引增长", 1, case_doc_edges },
    { "TC-TXT-M1-OOM", "内存分配失败：编辑、撤销、重做与索引保持文档一致", 1, case_alloc_failures },
    { "TC-TXT-M1-SELECT", "选区：范围有序、扩展保留锚点、全选、选词规则、替换与 Delete", 1, case_selection_api }
};

const yamd_test_suite yamd_suite_text = { "text", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
