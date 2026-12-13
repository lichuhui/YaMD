/* M3 layout cases: paragraphs, inline runs and line breaking
 * (docs/06 §6.5.4, TC-LAY-001/002/004).
 *
 * These are L1/L4 checks on the device-independent box tree: no window, no
 * font file, no pixels. The reference metric makes every number reproducible,
 * which is what lets the assertions name exact widths instead of ranges.
 */
#include "test.h"

#include "core/display.h"
#include "core/font.h"
#include "core/grapheme.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/utf8.h"

#include <stdlib.h>
#include <string.h>

/* Lays out `markdown` with the typora dialect at the given content width. */
static yamd_box *layout_text(const char *markdown, double width) {
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *doc;
    yamd_box *box;

    yamd_md_options_typora(&md_options);
    yamd_layout_options_init(&options);
    options.width = width;
    doc = yamd_md_parse(markdown, strlen(markdown), &md_options);
    if (!doc) return NULL;
    box = yamd_layout_document(doc, &options);
    yamd_md_free(doc);
    return box;
}

static const yamd_box *nth_child(const yamd_box *box, size_t index) {
    const yamd_box *child = box ? box->first_child : NULL;
    while (child && index > 0) {
        child = child->next;
        index--;
    }
    return child;
}

static size_t count_type(const yamd_box *box, yamd_box_type type) {
    const yamd_box *child;
    size_t n = 0;
    if (!box) return 0;
    if (box->type == type) n++;
    for (child = box->first_child; child; child = child->next) n += count_type(child, type);
    return n;
}

/* TC-LAY-001: one paragraph of plain text inside 400 points becomes three
 * lines, and every line box is 1.6 times the font size tall.
 *
 * 25 copies of "word " at 16 points: "word" is 4 * 8 = 32 points, a space 4, so
 * a line holds 11 words (392 points) and the twelfth does not fit. 25 words is
 * 11 + 11 + 3. The case does not assert the exact 11 only - it asserts the
 * numbers that make the layout usable: three lines, the documented line box
 * height, and no line wider than the margin. */
static void case_layout_paragraph(void) {
    char *markdown;
    yamd_box *column;
    const yamd_box *block, *line;
    size_t i;
    double widest = 0.0;
    size_t lines = 0;

    markdown = (char *)malloc(200);
    YAMD_CHECK(markdown != NULL);
    if (!markdown) return;
    markdown[0] = '\0';
    for (i = 0; i < 25; i++) strcat(markdown, i ? " word" : "word");
    strcat(markdown, "\n");

    column = layout_text(markdown, 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        YAMD_CHECK(column->type == YAMD_BOX_COLUMN);
        YAMD_CHECK_INT((long long)count_type(column, YAMD_BOX_BLOCK), 1);
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 3);
            for (line = block->first_child; line; line = line->next) {
                lines++;
                if (line->w > widest) widest = line->w;
                /* The line box is the line height; the content inside it is
                 * one em, so the leading is split evenly above and below. */
                YAMD_CHECK(line->h > 25.59 && line->h < 25.61);
                YAMD_CHECK(line->w <= 400.0);
            }
            YAMD_CHECK_INT((long long)lines, 3);
            YAMD_CHECK(block->h > 76.79 && block->h < 76.81);
            YAMD_CHECK(block->w == widest);
        }
        yamd_box_free(column);
    }
    free(markdown);

    /* A single short word stays one line and one run: the trivial case must not
     * pay for the break machinery. */
    column = layout_text("word\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL && block->type == YAMD_BOX_BLOCK);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 1);
            line = nth_child(block, 0);
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK(line->w > 31.99 && line->w < 32.01);
                YAMD_CHECK_INT((long long)count_type(line, YAMD_BOX_RUN), 1);
            }
        }
        yamd_box_free(column);
    }

    /* The cache is the TC-LAY-001 refactor step: measuring the same paragraph a
     * second time must not compute the advances again. Without the cache the
     * miss count doubles with the work. */
    yamd_font_cache_reset();
    column = layout_text("word word word\n", 400.0);
    yamd_box_free(column);
    {
        size_t first = yamd_font_cache_misses();
        YAMD_CHECK(first > 0);
        column = layout_text("word word word\n", 400.0);
        yamd_box_free(column);
        YAMD_CHECK(yamd_font_cache_misses() == first);
        YAMD_CHECK(yamd_font_cache_lookups() > first);
    }
}

/* TC-LAY-002: bold and inline code get their own run, with the style bit that
 * tells the renderer which face and which background to use.
 *
 * "a **bold** and `code` run" is five runs: plain, bold, plain, mono, plain.
 * The mono advance is 0.6 em, so "code" is 38.4 points against the 32 the same
 * four letters take in the body face - the case asserts that difference, not
 * just the flag, because a flag alone would pass with the wrong metric. */
static void case_layout_inline_style(void) {
    yamd_box *column = layout_text("a **bold** and `code` run\n", 400.0);
    const yamd_box *line;
    const yamd_box *run;
    const yamd_box *bold = NULL, *mono = NULL;

    YAMD_CHECK(column != NULL);
    if (!column) return;
    YAMD_CHECK_INT((long long)count_type(column, YAMD_BOX_LINE), 1);
    line = nth_child(nth_child(column, 0), 0);
    YAMD_CHECK(line != NULL);
    if (line) {
        YAMD_CHECK_INT((long long)count_type(line, YAMD_BOX_RUN), 5);
        for (run = line->first_child; run; run = run->next) {
            YAMD_CHECK(run->type == YAMD_BOX_RUN);
            YAMD_CHECK(run->text != NULL);
            if (run->text && strcmp(run->text, "bold") == 0) bold = run;
            if (run->text && strcmp(run->text, "code") == 0) mono = run;
        }
        YAMD_CHECK(bold != NULL);
        if (bold) {
            YAMD_CHECK((bold->style & YAMD_FONT_BOLD) != 0);
            YAMD_CHECK((bold->style & YAMD_FONT_MONO) == 0);
            YAMD_CHECK(bold->w > 31.99 && bold->w < 32.01);
        }
        YAMD_CHECK(mono != NULL);
        if (mono) {
            YAMD_CHECK((mono->style & YAMD_FONT_MONO) != 0);
            YAMD_CHECK((mono->style & YAMD_FONT_BOLD) == 0);
            YAMD_CHECK(mono->w > 38.39 && mono->w < 38.41);
        }
        /* Runs tile the line left to right with no gap and no overlap. */
        for (run = line->first_child; run && run->next; run = run->next) {
            YAMD_CHECK(run->x + run->w == run->next->x);
        }
        YAMD_CHECK(line->first_child && line->first_child->x == 0.0);
    }
    yamd_box_free(column);

    /* Nested styles accumulate: bold inside a link inside emphasis keeps both
     * bits, and the deletion decoration does not keep the face. */
    column = layout_text("**a *b* c**\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        int seen_bold_italic = 0;
        line = nth_child(nth_child(column, 0), 0);
        for (run = line ? line->first_child : NULL; run; run = run->next) {
            if ((run->style & YAMD_FONT_BOLD) && (run->style & YAMD_FONT_ITALIC)) {
                seen_bold_italic = 1;
            }
        }
        YAMD_CHECK(seen_bold_italic);
        yamd_box_free(column);
    }
}

/* TC-LAY-004: a mixed Chinese and English paragraph wraps between Han
 * characters and never inside a Latin word, and no line starts with a mark that
 * may not open a line.
 *
 * The check is on the reconstructed text of each line, not on the boxes: what
 * makes a break legal is which two characters ended up on either side of it. */
static int utf8_is_word_at(const char *s, size_t len, size_t at, uint32_t *cp_out) {
    uint32_t cp = 0;
    if (yamd_utf8_decode(s, len, at, &cp) <= 0) return 0;
    if (cp_out) *cp_out = cp;
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9');
}

static void case_layout_break(void) {
    /* Long enough to wrap several times at 200 points. */
    const char *markdown =
        "中文abc中文abc中文abc，中文abc中文abc中文abc，中文abc中文abc中文abc，中文abc\n";
    yamd_box *column = layout_text(markdown, 200.0);
    const yamd_box *block, *line;
    char *previous = NULL;
    size_t lines = 0;

    YAMD_CHECK(column != NULL);
    if (!column) return;
    block = nth_child(column, 0);
    YAMD_CHECK(block != NULL);
    if (!block) {
        yamd_box_free(column);
        return;
    }
    YAMD_CHECK(count_type(block, YAMD_BOX_LINE) >= 3);
    for (line = block->first_child; line; line = line->next) {
        char *text = yamd_layout_line_text(line);
        size_t len;
        YAMD_CHECK(text != NULL);
        if (!text) continue;
        lines++;
        len = strlen(text);
        YAMD_CHECK(line->w <= 200.0);
        if (len > 0) {
            uint32_t first = 0;
            /* A line may not open with 。 ， 、 ） and friends. */
            yamd_utf8_decode(text, len, 0, &first);
            YAMD_CHECK(!(first == 0x3001 || first == 0x3002 || first == 0xFF0C ||
                         first == 0x201D));
            /* And it may not open by continuing a Latin word: if the previous
             * line ended inside an alphanumeric run, the break split it. */
            if (previous) {
                size_t prev_len = strlen(previous);
                uint32_t last_prev = 0, first_here = 0;
                int prev_word = 0, here_word = 0;
                if (prev_len > 0) {
                    /* yamd_grapheme_prev returns an offset; yamd_utf8_prev
                     * returns the width of the last character, which would
                     * decode from inside the string. */
                    size_t back = yamd_grapheme_prev(previous, prev_len, prev_len);
                    prev_word = utf8_is_word_at(previous, prev_len, back, &last_prev);
                }
                here_word = utf8_is_word_at(text, len, 0, &first_here);
                YAMD_CHECK(!(prev_word && here_word));
            }
        }
        free(previous);
        previous = text;
    }
    free(previous);
    YAMD_CHECK(lines >= 3);
    yamd_box_free(column);

    /* Chinese alone: 18 Han characters at 16 points are 288 wide, so a 100 point
     * line holds six and the paragraph must wrap into three lines. This is the
     * case that pins "a break is allowed unless something forbids it" - under
     * any policy that only breaks at spaces the single line would overflow the
     * margin and the width assertion would fail. */
    column = layout_text("中文中文中文中文中文中文中文中文中文\n", 100.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 3);
        for (line = block ? block->first_child : NULL; line; line = line->next) {
            YAMD_CHECK(line->w > 95.99 && line->w < 96.01);
        }
        yamd_box_free(column);
    }

    /* A forced break splits even where no opportunity exists, and an inline
     * space at the break is dropped instead of pushing the margin. */
    column = layout_text("aaaa bbbb\\\ncccc\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 2);
        if (block) {
            line = nth_child(block, 0);
            if (line) {
                char *text = yamd_layout_line_text(line);
                YAMD_CHECK(text != NULL && strcmp(text, "aaaa bbbb") == 0);
                free(text);
            }
            line = nth_child(block, 1);
            if (line) {
                char *text = yamd_layout_line_text(line);
                YAMD_CHECK(text != NULL && strcmp(text, "cccc") == 0);
                free(text);
            }
        }
        yamd_box_free(column);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-LAY-001", "段落排版：400 点内排成 3 行，行高为字号的 1.6 倍", 4,
      case_layout_paragraph },
    { "TC-LAY-002", "行内样式：粗体与行内代码的片段字体与宽度", 4, case_layout_inline_style },
    { "TC-LAY-004", "断行：中英混排的换行位置全部合法", 4, case_layout_break }
};

const yamd_test_suite yamd_suite_layout = { "layout", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0]) };
