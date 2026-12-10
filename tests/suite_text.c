/* Text kernel cases for M0: what the minimum flow and the editor canvas
 * already need — UTF-8 validity, stepping by character, line counting and
 * newline style. The buffer, grapheme and transaction cases are M1's
 * (docs/06 §6.5.2).
 */
#include "test.h"

#include "fixtures/fixture_clock.h"
#include "fixtures/fixture_random.h"

#include "core/doc.h"
#include "core/text_util.h"
#include "core/utf8.h"
#include "shell/editor_view.h"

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
    yamd_doc_free(&doc);
}

/* TC-TXT-006: two edits in one transaction; undo and redo restore both the
 * bytes and the selection. */
static void case_transaction_undo(void) {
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

static const yamd_test_case k_cases[] = {
    { "TC-TXT-M0-001", "插入：向空缓冲区插入 abc 后读到 abc", 1, case_insert },
    { "TC-TXT-M0-002", "多处编辑：插入、删除、移动后的内容正确", 1, case_multi_edit },
    { "TC-TXT-M0-003", "换行符识别：三种换行符与混用时的多数风格", 1, case_newline_detection },
    { "TC-TXT-M0-004", "行数统计：末尾换行不额外产生一行", 1, case_line_count },
    { "TC-TXT-M0-005", "行列换算：列按字符计数而不是字节", 1, case_line_col },
    { "TC-TXT-M0-006", "退格：删除一个多字节字符后缓冲区仍是合法 UTF-8", 1, case_backspace_utf8 },
    { "TC-TXT-M0-007", "UTF-8 校验：截断、代理项、过长编码都被拒绝", 1, case_utf8_validation },
    { "TC-TXT-M0-008", "前一个字符：多字节字符的边界正确", 1, case_utf8_prev },
    { "TC-TXT-003", "行索引：LF、CRLF、CR 混用时的行数与各行起点", 1, case_line_index },
    { "TC-TXT-005", "偏移合法性：落在多字节字符中间的偏移被拒绝", 1, case_offset_validity },
    { "TC-TXT-006", "事务撤销：一个事务两处修改，撤销与重做逐字节恢复", 1, case_transaction_undo },
    { "TC-TXT-007", "输入合并：100 毫秒内输入 5 个字符，撤销一次全部消失", 1, case_input_merge },
    { "TC-TXT-008", "位置映射：选区之前插入 3 个字节，两个端点各加 3", 1, case_position_mapping },
    { "TC-TXT-009", "撤销上限：超过上限时最早的事务被丢弃，撤销仍正确", 1, case_undo_limit },
    { "TC-TXT-010-SMOKE", "随机编辑对照：2 万次编辑后与朴素实现逐字节一致", 2, case_random_edits }
};

const yamd_test_suite yamd_suite_text = { "text", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
