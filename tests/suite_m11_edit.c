/* M11 editing extensions: FR-TBL-008 table row/cell selection ranges,
 * FR-WYS-022 fenced code indentation / outdent and multi-line Tab, and
 * FR-FIND-004 word / character / line / reading-time statistics. */
#include "test.h"

#include "core/doc.h"
#include "core/edit_rules.h"
#include "core/md.h"
#include "core/table.h"
#include "core/text_util.h"
#include "core/utf8.h"

#include <stdlib.h>
#include <string.h>

static size_t off_of(const char *text, const char *needle) {
    const char *hit = text ? strstr(text, needle) : NULL;
    YAMD_CHECK(hit != NULL);
    return hit ? (size_t)(hit - text) : 0;
}

static void set_sel(yamd_doc *doc, size_t a, size_t b) {
    doc->anchor = a;
    doc->caret = b;
}

static void check_range_bytes(const char *text, size_t start, size_t end, const char *expected) {
    size_t text_len = text ? strlen(text) : 0;
    size_t want = strlen(expected);
    YAMD_CHECK(text != NULL);
    YAMD_CHECK(end >= start);
    YAMD_CHECK(end <= text_len);
    YAMD_CHECK_INT((long long)(end - start), (long long)want);
    if (text && end >= start && end <= text_len) {
        YAMD_CHECK_MEM(text + start, expected, want);
    }
}

/* TC-M11E-001: table row/cell selection ranges with escaped pipes, code pipes,
 * empty cells, delimiter-line and out-of-table refusals, and CRLF handling. */
static void case_table_row_cell_ranges(void) {
    /* FR-TBL-008 */
    static const char src[] =
        "Intro\n\n"
        "| H1 | H2 | H3 |\n"
        "| --- | --- | --- |\n"
        "| a\\|b | `x|y` |  |\n"
        "|  | p | q |\n"
        "\nTail\n";
    yamd_doc doc;
    const char *text;
    size_t s = 99, e = 99, hdr_ls, hdr_le, row1, row2;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    text = yamd_doc_text(&doc);
    YAMD_CHECK(text != NULL);
    if (!text) {
        yamd_doc_free(&doc);
        return;
    }

    /* Header row: [ls, le) contains outer pipes and spaces, no newline. */
    YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "H1"), &s, &e), 1);
    check_range_bytes(text, s, e, "| H1 | H2 | H3 |");
    hdr_ls = s;
    hdr_le = e;
    YAMD_CHECK_INT((int)hdr_ls, 7);
    YAMD_CHECK(text[hdr_le] == '\n');

    /* Header cell 2 and a delimiter pipe on its left edge. */
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "H2"), &s, &e), 1);
    check_range_bytes(text, s, e, "H2");

    /* Body row with an escaped pipe and a pipe inside a code span. */
    row1 = off_of(text, "| a\\|b");
    YAMD_CHECK_INT(yamd_table_row_range(&doc, row1 + 4, &s, &e), 1);
    check_range_bytes(text, s, e, "| a\\|b | `x|y` |  |");
    YAMD_CHECK(text[e] == '\n');

    /* Escaped pipe byte itself is inside cell 0, not a split point. */
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 4, &s, &e), 1);
    check_range_bytes(text, s, e, "a\\|b");
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 2, &s, &e), 1);
    check_range_bytes(text, s, e, "a\\|b");

    /* Pipe inside `x|y` belongs to cell 1 together with its backticks. */
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 11, &s, &e), 1);
    check_range_bytes(text, s, e, "`x|y`");
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 9, &s, &e), 1);
    check_range_bytes(text, s, e, "`x|y`");

    /* Pipe between cells belongs to the cell on its left. */
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 7, &s, &e), 1);
    check_range_bytes(text, s, e, "a\\|b");
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1, &s, &e), 1);
    check_range_bytes(text, s, e, "a\\|b");

    /* Third cell is two padding spaces: trimmed range is empty at closing |. */
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row1 + 17, &s, &e), 1);
    YAMD_CHECK_INT((long long)s, (long long)e);
    YAMD_CHECK_INT((long long)s, (long long)(row1 + 18));
    check_range_bytes(text, s, e, "");

    /* Another row: first cell empty, second cell has content. */
    row2 = off_of(text, "|  | p | q |");
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row2 + 1, &s, &e), 1);
    YAMD_CHECK_INT((long long)s, (long long)(row2 + 3));
    YAMD_CHECK_INT((long long)e, (long long)(row2 + 3));
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, row2 + 5, &s, &e), 1);
    check_range_bytes(text, s, e, "p");

    /* Delimiter row refuses both row and cell selection and writes zeros. */
    s = 55;
    e = 66;
    YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "---"), &s, &e), 0);
    YAMD_CHECK_INT((int)s, 0);
    YAMD_CHECK_INT((int)e, 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "---"), &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "| ---") + 1, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "| ---") + 5, &s, &e), 0);

    /* Outside the table (paragraphs before/after, beyond EOF) returns 0. */
    YAMD_CHECK_INT(yamd_table_row_range(&doc, 1, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, 1, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "Tail"), &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "Tail"), &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_row_range(&doc, doc.len + 3, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, doc.len + 3, &s, &e), 0);

    /* Pipe-less GFM table still yields exact row and trimmed cell ranges. */
    {
        static const char bare[] = "A | B\n- | -\n10 | 20\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, bare, sizeof bare - 1));
        text = yamd_doc_text(&doc);
        YAMD_CHECK(text != NULL);
        if (text) {
            YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "10"), &s, &e), 1);
            check_range_bytes(text, s, e, "10 | 20");
            YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "20"), &s, &e), 1);
            check_range_bytes(text, s, e, "20");
        }
    }

    /* CRLF: row range excludes CR/LF; offset between CR and LF is refused. */
    {
        static const char crlf[] = "| A | B |\r\n| - | - |\r\n| 1 | 2 |\r\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, crlf, sizeof crlf - 1));
        text = yamd_doc_text(&doc);
        YAMD_CHECK(text != NULL);
        if (text) {
            YAMD_CHECK_INT(yamd_table_row_range(&doc, off_of(text, "A"), &s, &e), 1);
            check_range_bytes(text, s, e, "| A | B |");
            YAMD_CHECK(text[e] == '\r');
            YAMD_CHECK_INT(yamd_table_row_range(&doc, e + 1, &s, &e), 0);
            YAMD_CHECK_INT(yamd_table_cell_range(&doc, off_of(text, "1"), &s, &e), 1);
            check_range_bytes(text, s, e, "1");
        }
    }

    /* NULL arguments are rejected without writes. */
    YAMD_CHECK_INT(yamd_table_row_range(NULL, 0, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_row_range(&doc, 0, NULL, &e), 0);
    YAMD_CHECK_INT(yamd_table_row_range(&doc, 0, &s, NULL), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(NULL, 0, &s, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, 0, NULL, &e), 0);
    YAMD_CHECK_INT(yamd_table_cell_range(&doc, 0, &s, NULL), 0);

    yamd_doc_free(&doc);
}

/* TC-M11E-002: whole-block and selection code auto-indent/outdent, single undo,
 * fence preservation, collapsed-caret line scope and non-code refusals. */
static void case_code_autoindent(void) {
    /* FR-WYS-022 */
    static const char src[] = "```c\nint a;\n    int b;\n  int c;\n```\n";
    static const char indented_all[] =
        "```c\n    int a;\n        int b;\n      int c;\n```\n";
    static const char out_src[] = "```c\n      a\n  b\nc\n\n```\n";
    static const char out_want[] = "```c\n  a\nb\nc\n\n```\n";
    yamd_doc doc;
    const char *text;

    yamd_doc_init(&doc);

    /* Whole block indent ignores a non-empty selection outside the block. */
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    set_sel(&doc, off_of(src, "int a") + 1, off_of(src, "int b") + 2);
    {
        size_t caret = off_of(src, "int c") + 1;
        /* Put caret inside the block, with anchor elsewhere, to prove the
         * selection is ignored for whole_block. */
        doc.caret = caret;
        doc.anchor = caret;
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 1);
    }
    text = yamd_doc_text(&doc);
    YAMD_CHECK(text != NULL);
    if (text) YAMD_CHECK_STR(text, indented_all);
    YAMD_CHECK(doc.caret <= doc.len);
    YAMD_CHECK(doc.anchor <= doc.len);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 1);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);
    YAMD_CHECK_INT(yamd_doc_redo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), indented_all);

    /* Whole block still works when caret is inside and a selection exists. */
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    doc.caret = off_of(src, "int a") + 2;
    doc.anchor = 1; /* on the opening fence line */
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), indented_all);

    /* Selection indent: partial line endpoints still select whole lines. */
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    set_sel(&doc, off_of(src, "int a") + 1, off_of(src, "int b") + 2);
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "```c\n    int a;\n        int b;\n  int c;\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);

    /* Half-open selection [line1_start, line2_start) touches line 1 only. */
    set_sel(&doc, 5, off_of(src, "    int b"));
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "```c\n    int a;\n    int b;\n  int c;\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);

    /* Collapsed selection indents only the caret's line. */
    doc.anchor = doc.caret = off_of(src, "int c") + 3;
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc),
                   "```c\nint a;\n    int b;\n      int c;\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);

    /* Whole-block outdent removes at most 4 spaces; blank line untouched. */
    YAMD_CHECK(yamd_doc_set_text(&doc, out_src, sizeof out_src - 1));
    doc.anchor = doc.caret = off_of(out_src, "b");
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 1, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), out_want);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), out_src);

    /* CRLF line breaks are preserved byte for byte. */
    {
        static const char crlf_src[] = "```\r\na\r\n    b\r\n```\r\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, crlf_src, sizeof crlf_src - 1));
        doc.eol = YAMD_EOL_CRLF;
        doc.anchor = doc.caret = off_of(crlf_src, "a");
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "```\r\n    a\r\n        b\r\n```\r\n");
        YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), crlf_src);
    }

    /* Nested blockquote fence: `> ` container prefix is not broken. */
    {
        static const char quoted[] = "> ```\n> a\n>   b\n> ```\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, quoted, sizeof quoted - 1));
        doc.anchor = doc.caret = off_of(quoted, "a");
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "> ```\n>     a\n>       b\n> ```\n");
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), quoted);
    }

    /* Refusals: not a fenced code block, caret on fence line with collapsed
     * selection, empty block, indented code and NULL doc. */
    {
        static const char plain[] = "plain paragraph\n";
        static const char indented_code[] = "    indented\n";
        static const char empty_code[] = "```\n```\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, plain, sizeof plain - 1));
        doc.anchor = doc.caret = 3;
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 0);
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 1, 0), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), plain);
        YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);

        YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
        doc.anchor = doc.caret = 1; /* opening fence */
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 0);
        doc.anchor = doc.caret = off_of(src, "\n```") + 2; /* closing fence */
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), src);
        YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);

        YAMD_CHECK(yamd_doc_set_text(&doc, empty_code, sizeof empty_code - 1));
        doc.anchor = doc.caret = 5;
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), empty_code);

        YAMD_CHECK(yamd_doc_set_text(&doc, indented_code, sizeof indented_code - 1));
        doc.anchor = doc.caret = 6;
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 0);
        YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 0);
        YAMD_CHECK_INT(yamd_edit_code_autoindent(NULL, 0, 1), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), indented_code);
    }
    doc.anchor = doc.caret = 6;
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 1), 0);
    YAMD_CHECK_INT(yamd_edit_code_autoindent(&doc, 0, 0), 0);
    YAMD_CHECK_INT(yamd_edit_code_autoindent(NULL, 0, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "    indented\n");

    yamd_doc_free(&doc);
}

/* TC-M11E-003: multi-line Tab / Shift+Tab inside fenced code block and legacy
 * collapsed-caret Tab behavior. */
static void case_code_tab_selection(void) {
    /* FR-WYS-022 */
    static const char src[] = "```\nalpha\nbeta\ngamma\n```\n";
    yamd_doc doc;
    size_t a, b;

    yamd_doc_init(&doc);

    /* Multi-line selection Tab indents covered lines, one undo restores. */
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    a = off_of(src, "alpha") + 1;
    b = off_of(src, "beta") + 2;
    set_sel(&doc, a, b);
    YAMD_CHECK_INT(yamd_edit_tab_md(&doc, 0, NULL), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "```\n    alpha\n    beta\ngamma\n```\n");
    YAMD_CHECK(doc.caret <= doc.len);
    YAMD_CHECK(doc.anchor <= doc.len);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);

    /* Pre-supplied parse tree via yamd_edit_tab_md works too. */
    {
        yamd_md_options opts;
        yamd_md_document *md;
        yamd_md_options_typora(&opts);
        opts.defer_inlines = 1;
        md = yamd_md_parse(src, sizeof src - 1, &opts);
        YAMD_CHECK(md != NULL);
        set_sel(&doc, a, b);
        YAMD_CHECK_INT(yamd_edit_tab_md(&doc, 0, md), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "```\n    alpha\n    beta\ngamma\n```\n");
        if (md) yamd_md_free(md);
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    }

    /* Reverse selection (caret before anchor) and half-open end at line start. */
    set_sel(&doc, off_of(src, "gamma"), off_of(src, "beta") + 2);
    /* Selection [beta+2, gamma_start) covers beta's tail and excludes gamma. */
    YAMD_CHECK_INT(yamd_edit_tab(&doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "```\nalpha\n    beta\ngamma\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);

    /* Shift+Tab removes at most 4 leading spaces on every covered line. */
    {
        static const char ind[] = "```\n    alpha\n  beta\ngamma\n```\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, ind, sizeof ind - 1));
        set_sel(&doc, off_of(ind, "alpha"), off_of(ind, "beta") + 1);
        YAMD_CHECK_INT(yamd_edit_tab_md(&doc, 1, NULL), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "```\nalpha\nbeta\ngamma\n```\n");
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), ind);
    }

    /* Shift+Tab where covered lines have no indent consumes key with no edit. */
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    set_sel(&doc, a, b);
    YAMD_CHECK_INT(yamd_edit_tab(&doc, 1), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), src);
    YAMD_CHECK_INT(yamd_doc_can_undo(&doc), 0);

    /* Collapsed-caret Tab behavior in code block is unchanged (TC-WYS-010). */
    {
        static const char t1[] = "```c\nint a;\n```\n";
        static const char t2[] = "```c\n  int a;\n```\n";
        static const char t3[] = "```\nabc\n```\n";
        YAMD_CHECK(yamd_doc_set_text(&doc, t1, sizeof t1 - 1));
        doc.anchor = doc.caret = 11;
        YAMD_CHECK_INT(yamd_edit_tab_md(&doc, 0, NULL), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "```c\nint a;  \n```\n");
        YAMD_CHECK_INT((long long)doc.caret, 13);

        YAMD_CHECK(yamd_doc_set_text(&doc, t2, sizeof t2 - 1));
        doc.anchor = doc.caret = 10;
        YAMD_CHECK_INT(yamd_edit_tab(&doc, 1), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "```c\nint a;\n```\n");
        YAMD_CHECK_INT((long long)doc.caret, 8);

        /* Collapsed Shift+Tab on an unindented line is a no-op returning 0. */
        YAMD_CHECK(yamd_doc_set_text(&doc, t3, sizeof t3 - 1));
        doc.anchor = doc.caret = 5;
        YAMD_CHECK_INT(yamd_edit_tab(&doc, 1), 0);
        YAMD_CHECK_STR(yamd_doc_text(&doc), t3);
    }

    yamd_doc_free(&doc);
}

/* TC-M11E-004: word, character, non-space character, line and reading time
 * statistics for CJK, mixed text, contractions/hyphens, whitespace and EOL. */
static void case_text_stats_basic(void) {
    /* FR-FIND-004 */
    yamd_text_stats st, st2;
    static const char mixed[] = "hello world 你好世界";
    static const char punct[] = "你好，世界。";
    static const char words[] = "don't state-of-the-art 2026";

    /* Pure Chinese: each Han character is one word and one character. */
    YAMD_CHECK_INT(yamd_text_count_stats("你好世界", strlen("你好世界"), 200, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 4);
    YAMD_CHECK_INT((long long)st.chars, 4);
    YAMD_CHECK_INT((long long)st.chars_no_space, 4);
    YAMD_CHECK_INT((long long)st.lines, 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.02, 1e-9);

    /* Kana and Hangul syllables are CJK words; punctuation never counts. */
    YAMD_CHECK_INT(yamd_text_count_stats("あア한글", strlen("あア한글"), 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 4);
    YAMD_CHECK_INT((long long)st.chars, 4);
    YAMD_CHECK_INT(yamd_text_count_stats(punct, strlen(punct), 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 4);
    YAMD_CHECK_INT((long long)st.chars, 6);
    YAMD_CHECK_INT((long long)st.chars_no_space, 6);

    /* Mixed Latin + CJK: "hello world 你好世界" = 2 + 4 = 6 words. */
    YAMD_CHECK_INT(yamd_text_count_stats(mixed, sizeof mixed - 1, 300, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 6);
    YAMD_CHECK_INT((long long)st.chars, 16);
    YAMD_CHECK_INT((long long)st.chars_no_space, 14);
    YAMD_CHECK_INT((long long)st.lines, 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.02, 1e-9);
    YAMD_CHECK_INT(yamd_text_count_stats("你好 world", strlen("你好 world"), 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 3);

    /* Contractions, internal hyphens and numbers form single Latin words. */
    YAMD_CHECK_INT(yamd_text_count_stats(words, sizeof words - 1, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 3);
    YAMD_CHECK_INT((long long)st.chars, (long long)(sizeof words - 1));
    YAMD_CHECK_INT((long long)st.chars_no_space, (long long)(sizeof words - 1) - 2);

    /* Standalone punctuation and quotes produce zero words. */
    YAMD_CHECK_INT(yamd_text_count_stats("' - -- ... ，。", strlen("' - -- ... ，。"), 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 0);

    /* Empty text: zero lines, zero words, zero characters. */
    YAMD_CHECK_INT(yamd_text_count_stats("", 0, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 0);
    YAMD_CHECK_INT((long long)st.chars, 0);
    YAMD_CHECK_INT((long long)st.chars_no_space, 0);
    YAMD_CHECK_INT((long long)st.lines, 0);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.0, 1e-12);

    /* Newline normalization: CRLF and CR each count as one '\n' code point. */
    YAMD_CHECK_INT(yamd_text_count_stats("a\r\nb\rc\n", 7, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.chars, 6);
    YAMD_CHECK_INT((long long)st.chars_no_space, 3);
    YAMD_CHECK_INT((long long)st.words, 3);
    YAMD_CHECK_INT((long long)st.lines, 3);

    YAMD_CHECK_INT(yamd_text_count_stats("a\nb", 3, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.lines, 2);
    YAMD_CHECK_INT(yamd_text_count_stats("a\n\n", 3, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.lines, 2);
    YAMD_CHECK_INT(yamd_text_count_stats("a\n", 2, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.lines, 1);

    /* Unicode whitespace (ideographic space, NBSP, tabs) is excluded. */
    {
        static const char ws[] = " \t\xe3\x80\x80" "a\xc2\xa0";
        YAMD_CHECK_INT(yamd_text_count_stats(ws, sizeof ws - 1, 400, &st), 1);
        YAMD_CHECK_INT((long long)st.chars, 5);
        YAMD_CHECK_INT((long long)st.chars_no_space, 1);
        YAMD_CHECK_INT((long long)st.words, 1);
    }

    /* Reading time depends on wpm; wpm <= 0 uses the default of 400. */
    YAMD_CHECK_INT(yamd_text_count_stats("你好世界", strlen("你好世界"), 400, &st), 1);
    YAMD_CHECK_INT(yamd_text_count_stats("你好世界", strlen("你好世界"), 800, &st2), 1);
    YAMD_CHECK(st2.reading_minutes < st.reading_minutes);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.01, 1e-12);
    YAMD_CHECK_INT(yamd_text_count_stats("你好世界", strlen("你好世界"), 0, &st2), 1);
    YAMD_CHECK_NEAR(st2.reading_minutes, 0.01, 1e-12);
}

/* TC-M11E-005: selection-only vs whole-document statistics on yamd_doc. */
static void case_text_stats_doc_selection(void) {
    /* FR-FIND-004 */
    static const char src[] = "hello 世界\nsecond line 你好\nthird";
    yamd_doc doc;
    yamd_text_stats full, sel, with_sel_full, full_sel_flag;
    const char *text;
    size_t pos;

    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, src, sizeof src - 1));
    text = yamd_doc_text(&doc);
    YAMD_CHECK(text != NULL);

    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 0, 400, &full), 1);
    YAMD_CHECK_INT((long long)full.words, 8);
    YAMD_CHECK_INT((long long)full.chars, (long long)(sizeof src - 1) - 8);
    YAMD_CHECK_INT((long long)full.chars_no_space, (long long)full.chars - 5);
    YAMD_CHECK_INT((long long)full.lines, 3);

    /* Collapsed selection with selection_only == 1 falls back to full text. */
    doc.anchor = doc.caret = 3;
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 1, 400, &full_sel_flag), 1);
    YAMD_CHECK_INT((long long)full_sel_flag.words, (long long)full.words);
    YAMD_CHECK_INT((long long)full_sel_flag.chars, (long long)full.chars);

    /* Select "世界" in reverse order (anchor after caret). */
    pos = off_of(text, "世界");
    doc.anchor = pos + strlen("世界");
    doc.caret = pos;
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 1, 400, &sel), 1);
    YAMD_CHECK_INT((long long)sel.words, 2);
    YAMD_CHECK_INT((long long)sel.chars, 2);
    YAMD_CHECK_INT((long long)sel.chars_no_space, 2);
    YAMD_CHECK_INT((long long)sel.lines, 1);
    YAMD_CHECK_NEAR(sel.reading_minutes, 0.005, 1e-12);

    /* selection_only == 0 still counts the entire document. */
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 0, 400, &with_sel_full), 1);
    YAMD_CHECK_INT((long long)with_sel_full.words, (long long)full.words);
    YAMD_CHECK_INT((long long)with_sel_full.chars, (long long)full.chars);
    YAMD_CHECK_INT((long long)with_sel_full.lines, (long long)full.lines);

    /* Selection spanning a newline and Latin words. */
    set_sel(&doc, off_of(text, "世界"), off_of(text, "second") + strlen("second"));
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 1, 400, &sel), 1);
    YAMD_CHECK_INT((long long)sel.words, 3);
    YAMD_CHECK_INT((long long)sel.chars, 9);
    YAMD_CHECK_INT((long long)sel.chars_no_space, 8);
    YAMD_CHECK_INT((long long)sel.lines, 2);

    yamd_doc_free(&doc);
}

/* TC-M11E-006: invalid arguments and wpm boundary clamping [50, 2000]. */
static void case_text_stats_invalid_bounds(void) {
    /* FR-FIND-004 */
    yamd_text_stats st, before;
    yamd_doc doc;
    char many[800];
    size_t i, n = 0;

    memset(&st, 0x5A, sizeof st);
    before = st;

    YAMD_CHECK_INT(yamd_text_count_stats("abc", 3, 400, NULL), 0);
    YAMD_CHECK_INT(yamd_text_count_stats(NULL, 3, 400, &st), 0);
    YAMD_CHECK_INT(yamd_text_count_stats(NULL, 10, 0, &st), 0);
    YAMD_CHECK_MEM(&st, &before, sizeof st); /* invalid calls do not write *out */

    /* len == 0 with text == NULL is valid and produces all zeros. */
    YAMD_CHECK_INT(yamd_text_count_stats(NULL, 0, 400, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 0);
    YAMD_CHECK_INT((long long)st.chars, 0);
    YAMD_CHECK_INT((long long)st.lines, 0);

    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_text_stats_doc(NULL, 0, 400, &st), 0);
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 0, 400, NULL), 0);
    YAMD_CHECK_INT(yamd_text_stats_doc(&doc, 1, 400, &st), 1); /* empty doc -> 0 words */
    YAMD_CHECK_INT((long long)st.words, 0);
    YAMD_CHECK_INT((long long)st.lines, 0);
    yamd_doc_free(&doc);

    /* 400 Latin words -> exact reading minutes at wpm 50, 400 and 2000. */
    for (i = 0; i < 400; i++) {
        many[n++] = 'a';
        many[n++] = ' ';
    }
    YAMD_CHECK_INT((long long)n, (long long)sizeof many);
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, 50, &st), 1);
    YAMD_CHECK_INT((long long)st.words, 400);
    YAMD_CHECK_NEAR(st.reading_minutes, 8.0, 1e-12);

    /* Below 50 clamps up to 50; <= 0 selects default 400 before clamping. */
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, 1, &st), 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 8.0, 1e-12);
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, -50, &st), 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 1.0, 1e-12);
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, 0, &st), 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 1.0, 1e-12);

    /* At and above 2000. */
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, 2000, &st), 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.2, 1e-12);
    YAMD_CHECK_INT(yamd_text_count_stats(many, n, 99999, &st), 1);
    YAMD_CHECK_NEAR(st.reading_minutes, 0.2, 1e-12);
}


/* Independent scalar reference for yamd_text_count_stats, kept straight from
 * the spec so the vectorized/inlined fast path can be diffed against it. */
static size_t ref_cp(const char *text, size_t len, size_t i, uint32_t *cp) {
    int n;
    if (i >= len) { *cp = 0; return 0; }
    if (text[i] == '\r') { *cp = '\n'; return (i + 1 < len && text[i + 1] == '\n') ? 2 : 1; }
    if (text[i] == '\n') { *cp = '\n'; return 1; }
    n = yamd_utf8_decode(text, len, i, cp);
    if (n <= 0) { *cp = (uint32_t)(unsigned char)text[i]; return 1; }
    return (size_t)n;
}

static int ref_space(uint32_t c) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0x0B || c == 0x0C) return 1;
    if (c == 0xA0 || c == 0x1680 || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
        c == 0x3000 || c == 0xFEFF) return 1;
    return c >= 0x2000 && c <= 0x200A;
}

static int ref_cjk(uint32_t c) {
    return (c >= 0x3040 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x4DBF) ||
           (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7A3) ||
           (c >= 0xF900 && c <= 0xFAFF) || (c >= 0x20000 && c <= 0x2FA1F);
}

static int ref_alnum(uint32_t c) {
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return 1;
    return c >= 0x00C0 && c <= 0x02AF && c != 0x00D7 && c != 0x00F7;
}

static void ref_stats(const char *text, size_t len, int wpm, yamd_text_stats *out) {
    yamd_text_stats st;
    size_t i = 0;
    int in_latin = 0;
    memset(&st, 0, sizeof st);
    while (i < len) {
        uint32_t cp = 0;
        size_t step = ref_cp(text, len, i, &cp);
        if (!step) break;
        st.chars++;
        if (ref_space(cp)) in_latin = 0;
        else {
            st.chars_no_space++;
            if (ref_cjk(cp)) { st.words++; in_latin = 0; }
            else if (ref_alnum(cp)) { if (!in_latin) st.words++; in_latin = 1; }
            else if ((cp == '\'' || cp == 0x2019 || cp == '-') && in_latin) {
                uint32_t next = 0;
                size_t ns = ref_cp(text, len, i + step, &next);
                if (!ns || !ref_alnum(next)) in_latin = 0;
            } else in_latin = 0;
        }
        i += step;
    }
    st.lines = len == 0 ? 0 : (size_t)yamd_text_line_count(text, len);
    if (wpm <= 0) wpm = 400;
    else if (wpm < 50) wpm = 50;
    else if (wpm > 2000) wpm = 2000;
    st.reading_minutes = (double)st.words / (double)wpm;
    *out = st;
}

static void case_text_stats_fast_equiv(void) {
    static const char *const toks[] = {
        "a", "Z", "0", " ", "\t", "\r\n", "\r", "\n", "'", "-", "--",
        "'-", "\xc3\xa9", "\xc3\x97", "\xc2\xa0", "\xe2\x80\x80", "\xe4\xb8\xad",
        "\xe3\x81\x82", "\xed\x95\x9c", "\xef\xac\x80", "\xe2\x80\x99", "\xff", "\xc0", "\xe2"
    };
    enum { NTOK = (int)(sizeof toks / sizeof toks[0]) };
    size_t cap = 32768;
    char *buf = (char *)malloc(cap);
    unsigned state = 123456789u;
    size_t len = 0, probe;
    int iter;
    yamd_text_stats want, got;

    YAMD_CHECK(buf != NULL);
    if (!buf) return;
    for (iter = 0; iter < 12000; iter++) {
        int ti;
        size_t tl;
        state = state * 1664525u + 1013904223u;
        ti = (int)((state >> 16) % NTOK);
        tl = strlen(toks[ti]);
        if (len + tl >= cap) break;
        memcpy(buf + len, toks[ti], tl);
        len += tl;
    }
    /* Diff on assorted prefix lengths so truncated multi-byte tails and
     * lookahead-at-end cases are exercised, not just one long buffer. */
    for (probe = 0; probe <= len; probe = probe < 64 ? probe + 1 : probe + 997) {
        YAMD_CHECK_INT(yamd_text_count_stats(buf, probe, 420, &got), 1);
        ref_stats(buf, probe, 420, &want);
        YAMD_CHECK((long long)got.words == (long long)want.words &&
                   (long long)got.chars == (long long)want.chars &&
                   (long long)got.chars_no_space == (long long)want.chars_no_space &&
                   (long long)got.lines == (long long)want.lines &&
                   got.reading_minutes == want.reading_minutes);
    }
    /* Explicit apostrophe/hyphen followed by non-ASCII Latin alnum. */
    {
        static const char s[] = "don't a\xe2\x80\x99" "b a'\xc3\xa9" "b c-\xc3\xa9" "x a'-b";
        YAMD_CHECK_INT(yamd_text_count_stats(s, sizeof s - 1, 400, &got), 1);
        ref_stats(s, sizeof s - 1, 400, &want);
        YAMD_CHECK(got.words == want.words && got.chars == want.chars &&
                   got.chars_no_space == want.chars_no_space && got.lines == want.lines);
    }
    free(buf);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11E-001", "表格选行/选单元格：转义管道、代码内管道、空单元格、分隔行与表外拒绝", 1,
      case_table_row_cell_ranges },
    { "TC-M11E-002", "代码块自动缩进：选区与整块、反缩进、一次撤销、围栏不变与拒绝场景", 1,
      case_code_autoindent },
    { "TC-M11E-003", "代码块多行选区 Tab/Shift+Tab 缩进选中行且折叠光标行为不回归", 1,
      case_code_tab_selection },
    { "TC-M11E-004", "字数统计：中文按字计词、混排标点、英文缩写连字符、空白排除与阅读时间", 1,
      case_text_stats_basic },
    { "TC-M11E-005", "字数统计：选区统计与全文统计在有无选区及反向选区下的口径", 1,
      case_text_stats_doc_selection },
    { "TC-M11E-006", "字数统计：NULL 与空指针参数拒绝、空文档及 wpm 边界夹紧", 1,
      case_text_stats_invalid_bounds },
    { "TC-M11E-007", "字数统计快路径与独立朴素参考实现在混合换行/连字符撇号/非ASCII拉丁/非法UTF8下逐字段一致", 1,
      case_text_stats_fast_equiv }
};

const yamd_test_suite yamd_suite_m11_edit = {
    "M11 编辑扩展", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
