/* Text kernel cases for M0: what the minimum flow and the editor canvas
 * already need — UTF-8 validity, stepping by character, line counting and
 * newline style. The buffer, grapheme and transaction cases are M1's
 * (docs/06 §6.5.2).
 */
#include "test.h"

#include "core/doc.h"
#include "core/text_util.h"
#include "core/utf8.h"
#include "shell/editor_view.h"

#include <string.h>

static void case_insert(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "abc", 3));
    YAMD_CHECK_INT(doc.len, 3);
    YAMD_CHECK_STR(doc.buf, "abc");
    YAMD_CHECK_INT(doc.caret, 3);
    yamd_doc_free(&doc);
}

static void case_multi_edit(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "abc", 3));
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(doc.buf, "ab");
    YAMD_CHECK(yamd_doc_insert(&doc, "d", 1));
    YAMD_CHECK_STR(doc.buf, "abd");
    yamd_doc_left(&doc);
    YAMD_CHECK_INT(doc.caret, 2);
    YAMD_CHECK(yamd_doc_backspace(&doc));
    YAMD_CHECK_STR(doc.buf, "ad");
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
    YAMD_CHECK_STR(doc.buf, "你");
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

static const yamd_test_case k_cases[] = {
    { "TC-TXT-M0-001", "插入：向空缓冲区插入 abc 后读到 abc", 1, case_insert },
    { "TC-TXT-M0-002", "多处编辑：插入、删除、移动后的内容正确", 1, case_multi_edit },
    { "TC-TXT-M0-003", "换行符识别：三种换行符与混用时的多数风格", 1, case_newline_detection },
    { "TC-TXT-M0-004", "行数统计：末尾换行不额外产生一行", 1, case_line_count },
    { "TC-TXT-M0-005", "行列换算：列按字符计数而不是字节", 1, case_line_col },
    { "TC-TXT-M0-006", "退格：删除一个多字节字符后缓冲区仍是合法 UTF-8", 1, case_backspace_utf8 },
    { "TC-TXT-M0-007", "UTF-8 校验：截断、代理项、过长编码都被拒绝", 1, case_utf8_validation },
    { "TC-TXT-M0-008", "前一个字符：多字节字符的边界正确", 1, case_utf8_prev }
};

const yamd_test_suite yamd_suite_text = { "text", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
