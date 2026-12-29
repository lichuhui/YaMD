/* M3 layout cases: paragraphs, inline runs and line breaking
 * (docs/06 §6.5.4, TC-LAY-001/002/004).
 *
 * These are L1/L4 checks on the device-independent box tree: no window, no
 * font file, no pixels. The reference metric makes every number reproducible,
 * which is what lets the assertions name exact widths instead of ranges.
 */
#include "test.h"

#include "core/diag.h"
#include "core/display.h"
#include "core/font.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/layout.h"
#include "core/lazy.h"
#include "core/md.h"
#include "core/png.h"
#include "png_fixture.h"
#include "core/raster.h"
#include "core/theme.h"
#include "core/utf8.h"

#include "font_fixture.h"

#include <stdio.h>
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

static const yamd_box *find_type_box(const yamd_box *box, yamd_box_type type) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == type) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *found = find_type_box(child, type);
        if (found) return found;
    }
    return NULL;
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
    /* FR-MD-005 */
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

/* The lines of one paragraph joined with '|'. Where a break landed is a
 * property of the resulting text, so reading one string beats walking boxes:
 * "中中|ab" says the cut fell between the two Han characters and `ab`. */
static char *break_rows(const char *markdown, double width) {
    yamd_box *column = layout_text(markdown, width);
    const yamd_box *block, *line;
    char *rows;
    size_t used = 0;
    size_t cap = 64;

    if (!column) return NULL;
    block = nth_child(column, 0);
    rows = (char *)malloc(cap);
    if (!rows) {
        yamd_box_free(column);
        return NULL;
    }
    rows[0] = '\0';
    for (line = block ? block->first_child : NULL; line; line = line->next) {
        char *text = yamd_layout_line_text(line);
        size_t len = text ? strlen(text) : 0;
        size_t need = used + len + 2;
        if (need > cap) {
            char *grown;
            while (cap < need) cap *= 2;
            grown = (char *)realloc(rows, cap);
            if (!grown) {
                free(text);
                free(rows);
                yamd_box_free(column);
                return NULL;
            }
            rows = grown;
        }
        if (used) rows[used++] = '|';
        if (len) memcpy(rows + used, text, len);
        used += len;
        rows[used] = '\0';
        free(text);
    }
    yamd_box_free(column);
    return rows;
}

/* The input goes into the failure message, not into a note: a note is printed
 * only after a failure and then picks up the notes of the checks that followed
 * it, so a row string read from a note can belong to a different input. */
static void check_rows(const char *markdown, double width, const char *expected, const char *what) {
    char *rows = break_rows(markdown, width);
    yamd_test_count_check();
    if (!rows || strcmp(rows, expected) != 0) {
        yamd_test_fail(__FILE__, __LINE__, what, "%.0f 点内应折成 \"%s\"，实际 \"%s\"", width,
                       expected, rows ? rows : "(null)");
    }
    free(rows);
}

/* TC-LAY-004, second half: the fallback policy and its four exceptions.
 *
 * The policy is "a break is allowed unless something forbids it". Every probe
 * below is shaped so the answer is observable: "ab " comes first, which is an
 * opportunity the space guarantees, then the pair under test, and the width is
 * exactly up to the first half of the pair. The cut therefore has to fall on
 * one side of the pair, and which side it fell on is the whole result.
 *
 * The shape matters. A probe whose margin is exceeded at the pair itself -
 * "中文ab中" at 32 points, say - reads the same under both policies, because
 * the greedy pass cuts at the overflowing atom when no opportunity exists at
 * all. That shape is a green that means nothing, so it is not used here.
 *
 * The permitted pairs are the ones a per-pair table would have needed: Han/Han
 * first, then the two directions of a script switch, then a dash and an emoji -
 * neither of the last two is in any "wide" range, so each of them can only
 * break because of the fallback.
 *
 * The forbidden pairs are the same shape, and the only difference is the
 * exception: inside a Latin word, before a mark that may not open a line, and
 * after a mark that may not end one. */
static void case_layout_break_fallback(void) {
    /* Allowed: nothing forbids these, so the cut lands between the pair. */
    check_rows("ab 中文\n", 36.0, "ab 中|文", "汉字与汉字之间");
    check_rows("ab 中a\n", 36.0, "ab 中|a", "汉字与拉丁字母之间");
    check_rows("ab a文\n", 28.0, "ab a|文", "拉丁字母与汉字之间");
    check_rows("ab —中\n", 36.0, "ab —|中", "破折号与汉字之间");
    check_rows("ab 😀中\n", 36.0, "ab 😀|中", "Emoji 与汉字之间");

    /* Forbidden: the same shape, and the cut falls back to the space. */
    check_rows("ab abc\n", 28.0, "ab|abc", "拉丁单词内部不许断");
    check_rows("ab 中，\n", 36.0, "ab|中，", "行首禁则标点不许起行");
    check_rows("ab （中\n", 36.0, "ab|（中", "行尾禁则标点不许煞行");

    /* But a space is an opportunity in its own right, and it outranks the
     * closing-mark rule: the break is taken at the space, so the mark after it
     * opens the next line and the space is trimmed away.
     *
     * What this row can see today is the absence of a leading space - a line's
     * leading spaces are not trimmed yet (`lay_trim_end` only trims the tail),
     * so dropping the space rule shows up as "ab| ,c" rather than as a
     * different break. Once that trim lands the row stays green and stops
     * telling the two policies apart; the note in core/layout.c records that
     * the rule then has no visible effect left and should go. */
    check_rows("ab ,c\n", 20.0, "ab|,c", "空格之后可以断，即使随后是行首禁则标点");

    /* The same policy at document scale: 18 Han characters at 16 points are 288
     * wide, so a 100 point line holds six and the paragraph must wrap into
     * three lines of 96. A policy that only breaks at spaces leaves one 288
     * point line overflowing the margin. */
    {
        yamd_box *column = layout_text("中文中文中文中文中文中文中文中文中文\n", 100.0);
        const yamd_box *block, *line;
        YAMD_CHECK(column != NULL);
        if (column) {
            block = nth_child(column, 0);
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 3);
            for (line = block ? block->first_child : NULL; line; line = line->next) {
                YAMD_CHECK(line->w > 95.99 && line->w < 96.01);
            }
            yamd_box_free(column);
        }
    }
}

/* TC-LAY-004 is one property in the plan ("the break positions are all legal"),
 * so it stays one case with one id: the first half checks every break of a real
 * paragraph, the second half checks the policy that decides them. */
static void case_layout_break_all(void) {
    case_layout_break();
    case_layout_break_fallback();
}

/* TC-LAY-005: every block type this milestone lays out has the geometry the
 * reference metrics in core/layout.c describe - the outer box, the spacing
 * around it, and where its content starts.
 *
 * The numbers are derived from the metric table, not read off a run: 1.5 em of
 * 16 points is 24, 0.6 x 32 is 19.2, 0.15 x 32 is 4.8, 0.75 x 16 is 12. Each
 * y below is the sum of the heights and margins above it, written out in the
 * comment so a wrong margin cannot pass for a wrong height.
 *
 * The snapshot at the end is a regression guard, not a specification: it was
 * taken from the implementation *after* the arithmetic above was checked by
 * hand. Its value is that it reds on any change to the geometry, including one
 * this case does not name.
 */
static void case_layout_blocks(void) {
    /* FR-MD-022, FR-MD-023 */
    const char *markdown = "para one\n\n# Title\n\n> quoted\n\n- alpha\n- beta\n\n***\n\nlast\n";
    yamd_box *column = layout_text(markdown, 400.0);
    const yamd_box *para, *heading, *quote, *list, *rule, *last, *block;
    double formula_h = 0.0;

    YAMD_CHECK(column != NULL);
    if (!column) return;
    para = nth_child(column, 0);
    heading = nth_child(column, 1);
    quote = nth_child(column, 2);
    list = nth_child(column, 3);
    rule = nth_child(column, 4);
    last = nth_child(column, 5);
    YAMD_CHECK(para != NULL);
    YAMD_CHECK(heading != NULL);
    YAMD_CHECK(quote != NULL);
    YAMD_CHECK(list != NULL);
    YAMD_CHECK(rule != NULL);
    YAMD_CHECK(last != NULL);
    YAMD_CHECK(nth_child(column, 6) == NULL);

    if (para) {
        /* The first block in a container ignores its margin_top: the document
         * does not open with a blank band. */
        YAMD_CHECK_NEAR(para->y, 0.0, 0.001);
        YAMD_CHECK_NEAR(para->margin_top, 0.0, 0.001);
        YAMD_CHECK_NEAR(para->margin_bottom, 12.0, 0.001);
    }
    if (heading) {
        const yamd_box *line = nth_child(heading, 0);
        const yamd_box *run = line ? nth_child(line, 0) : NULL;
        YAMD_CHECK_NEAR(heading->margin_top, 19.2, 0.001);    /* 0.6 x 32 */
        YAMD_CHECK_NEAR(heading->margin_bottom, 4.8, 0.001);  /* 0.15 x 32 */
        /* 25.6 of paragraph + 12 below it + 19.2 above the heading. */
        YAMD_CHECK_NEAR(heading->y, 56.8, 0.001);
        YAMD_CHECK(run != NULL);
        if (run) {
            YAMD_CHECK_STR(run->text, "Title");
            YAMD_CHECK_NEAR(run->h, 32.0, 0.001); /* h1 is twice the body size */
        }
        if (line) YAMD_CHECK_NEAR(line->h, 51.2, 0.001); /* 32 x 1.6 */
    }
    if (quote) {
        const yamd_box *inner = nth_child(quote, 0);
        YAMD_CHECK(inner != NULL);
        if (inner) {
            YAMD_CHECK_NEAR(inner->x, 24.0, 0.001);
            YAMD_CHECK(inner->w <= 400.0 - 24.0);
        }
        /* The indent is part of the quote's own width, so it still hugs its
         * content: 24 of indent + 48 of text. */
        YAMD_CHECK_NEAR(quote->w, 72.0, 0.001);
    }
    if (list) {
        const yamd_box *item = nth_child(list, 0);
        const yamd_box *marker = item ? nth_child(item, 0) : NULL;
        const yamd_box *content = item ? nth_child(item, 1) : NULL;
        /* One line per item: the runs inside those lines are the item text, so
         * counting runs would count the markers and the text twice over. */
        YAMD_CHECK_INT((long long)count_type(list, YAMD_BOX_LINE), 2);
        YAMD_CHECK(marker != NULL && content != NULL);
        if (marker) {
            YAMD_CHECK(marker->type == YAMD_BOX_RUN);
            YAMD_CHECK_STR(marker->text, "•");
            YAMD_CHECK_NEAR(marker->x, 0.0, 0.001);
            YAMD_CHECK_NEAR(marker->w, 16.0, 0.001);
        }
        if (content) YAMD_CHECK_NEAR(content->x, 24.0, 0.001);
        YAMD_CHECK_NEAR(list->margin_bottom, 12.0, 0.001);
        YAMD_CHECK_NEAR(list->y, 170.4, 0.001); /* 112.8 + (25.6 + 2 x 10 quote pad) + 12 */
    }
    if (rule) {
        YAMD_CHECK(rule->type == YAMD_BOX_RULE);
        YAMD_CHECK_NEAR(rule->w, 400.0, 0.001); /* a thematic break spans the column */
        YAMD_CHECK_NEAR(rule->h, 1.0, 0.001);
        YAMD_CHECK_NEAR(rule->margin_top, 12.0, 0.001);
        YAMD_CHECK_NEAR(rule->margin_bottom, 12.0, 0.001);
        YAMD_CHECK_NEAR(rule->y, 245.6, 0.001); /* 170.4 + 51.2 + 12 (list mb) + 12 (rule mt) */
        if (last) YAMD_CHECK_NEAR(last->y, 258.6, 0.001); /* 245.6 + 1 + 12 */
    }
    yamd_box_free(column);

    /* The heading scale: h1 twice the body, then 1.5, 1.25, and the body size
     * from h4 on. The run height is the evidence, not a level field. */
    column = layout_text("# a\n\n## b\n\n### c\n\n#### d\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        static const double expected[] = { 32.0, 24.0, 20.0, 16.0 };
        size_t i;
        for (i = 0; i < 4; i++) {
            const yamd_box *line = nth_child(nth_child(column, i), 0);
            const yamd_box *run = line ? nth_child(line, 0) : NULL;
            YAMD_CHECK(run != NULL);
            if (run) YAMD_CHECK_NEAR(run->h, expected[i], 0.001);
            if (line) YAMD_CHECK_NEAR(line->h, expected[i] * 1.6, 0.001);
        }
        yamd_box_free(column);
    }

    /* An ordered list numbers its items from the list's start, and a marker
     * wider than the indent pushes the content right instead of overlapping it:
     * "10." is 24 points, so the content starts at 32, not 24. */
    column = layout_text("9. nine\n10. ten\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *item0 = nth_child(nth_child(column, 0), 0);
        const yamd_box *item1 = nth_child(nth_child(column, 0), 1);
        const yamd_box *marker0 = item0 ? nth_child(item0, 0) : NULL;
        const yamd_box *marker1 = item1 ? nth_child(item1, 0) : NULL;
        YAMD_CHECK(marker0 && marker0->text);
        if (marker0 && marker0->text) YAMD_CHECK_STR(marker0->text, "9.");
        YAMD_CHECK(marker1 && marker1->text);
        if (marker1 && marker1->text) YAMD_CHECK_STR(marker1->text, "10.");
        if (marker1) YAMD_CHECK_NEAR(marker1->w, 24.0, 0.001);
        if (item0 && nth_child(item0, 1)) {
            YAMD_CHECK_NEAR(nth_child(item0, 1)->x, 24.0, 0.001);
        }
        if (item1 && nth_child(item1, 1)) {
            YAMD_CHECK_NEAR(nth_child(item1, 1)->x, 32.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* Hanging indent: the item text is laid out at 120 minus the 24 point
     * indent, so a wrapped line lands under the first one instead of running
     * back under the marker. The evidence is the width the text was broken to
     * (96, not 120) plus the content column's offset - a line's own x is
     * relative to its block and always 0, so asserting on it would be checking
     * the coordinate system, not the indent. */
    column = layout_text("- alpha beta gamma delta epsilon zeta eta theta iota kappa\n", 120.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *content = nth_child(nth_child(nth_child(column, 0), 0), 1);
        const yamd_box *inner = content ? nth_child(content, 0) : NULL;
        const yamd_box *line;
        size_t lines = 0;
        YAMD_CHECK(content != NULL);
        if (content) {
            YAMD_CHECK_NEAR(content->x, 24.0, 0.001);
            YAMD_CHECK(content->w <= 96.0);
        }
        YAMD_CHECK(inner != NULL);
        for (line = inner ? inner->first_child : NULL; line; line = line->next) {
            /* The lines stack: the y of each is the sum of the heights above
             * it. Without this, five line boxes would all sit at y = 0 and only
             * the block's height would be right - which is how the defect this
             * assertion pins stayed invisible until a block had two lines. */
            YAMD_CHECK_NEAR(line->y, (double)lines * 25.6, 0.001);
            lines++;
            YAMD_CHECK(line->w <= 96.0);
        }
        YAMD_CHECK_INT((long long)lines, 5);
        yamd_box_free(column);
    }

    /* A tight list puts its items edge to edge; a loose one - a blank line
     * between two items - separates them by 8 points. */
    column = layout_text("- one\n- two\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *list_box = nth_child(column, 0);
        const yamd_box *item1 = nth_child(list_box, 1);
        YAMD_CHECK(item1 != NULL);
        if (item1) YAMD_CHECK_NEAR(item1->y, 25.6, 0.001);
        yamd_box_free(column);
    }
    column = layout_text("- one\n\n- two\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *list_box = nth_child(column, 0);
        const yamd_box *item1 = nth_child(list_box, 1);
        YAMD_CHECK(item1 != NULL);
        if (item1) YAMD_CHECK_NEAR(item1->y, 33.6, 0.001); /* 25.6 + 8 */
        yamd_box_free(column);
    }

    /* A [TOC] block now gets a real box (its heading list, or one placeholder
     * line when the document has no headings) plus the paragraph after it. */
    column = layout_text("[TOC]\n\nafter\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        YAMD_CHECK_INT((long long)count_type(column, YAMD_BOX_BLOCK), 2);
        YAMD_CHECK_NEAR(column->h, 25.6 + 12.0 + 25.6, 0.001);
        yamd_box_free(column);
    }

    /* Display math and diagrams are laid out through the M7 kernels: the
     * formula has script, fraction and text boxes; the flowchart has nodes and
     * edges; both fit the column and center inside it. */
    column = layout_text("$$\nA^B + \\frac{A}{B}\n$$\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT(block->role, YAMD_BOX_ROLE_NONE);
            YAMD_CHECK(block->h > 20.0);
            YAMD_CHECK(count_type(block, YAMD_BOX_SCRIPT) >= 1);
            YAMD_CHECK(count_type(block, YAMD_BOX_FRAC) >= 1);
            YAMD_CHECK(count_type(block, YAMD_BOX_TEXT) >= 1);
            YAMD_CHECK_NEAR(block->w, 400.0, 0.001);
            formula_h = block->h;
            {
                const yamd_box *frac = find_type_box(block, YAMD_BOX_FRAC);
                const yamd_box *frac_text = frac ? find_type_box(frac, YAMD_BOX_TEXT) : NULL;
                YAMD_CHECK(frac_text != NULL);
                if (frac_text)
                    YAMD_CHECK(frac_text->size > 0.0 && frac_text->size < 16.0);
            }
            if (block->first_child) {
                YAMD_CHECK_NEAR(block->h, block->first_child->h, 0.001);
                YAMD_CHECK(block->first_child->x > 0.0);
                YAMD_CHECK_NEAR(block->first_child->x * 2.0 + block->first_child->w, 400.0,
                                0.01);
            }
        }
        yamd_box_free(column);
    }
    column = layout_text("```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT(block->role, YAMD_BOX_ROLE_NONE);
            YAMD_CHECK(block->h > 20.0);
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_DIAGRAM_NODE), 2);
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_DIAGRAM_EDGE), 1);
            YAMD_CHECK_NEAR(block->w, 400.0, 0.001);
            if (block->first_child) {
                YAMD_CHECK_NEAR(block->h, block->first_child->h, 0.001);
                YAMD_CHECK(block->first_child->x > 0.0);
                YAMD_CHECK_NEAR(block->first_child->x * 2.0 + block->first_child->w, 400.0,
                                0.01);
            }
        }
        yamd_box_free(column);
    }
    /* Sequence activation spans become narrow boxes on the actor lifeline. */
    column = layout_text("```mermaid\nsequenceDiagram\nparticipant A as ABC\n"
                         "participant B as ABCD\nactivate A\nA->>B: ABCD\n"
                         "deactivate A\n```\n",
                         400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *bar;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            bar = find_type_box(block, YAMD_BOX_DIAGRAM_ACTIVATION);
            YAMD_CHECK(bar != NULL);
            if (bar) {
                YAMD_CHECK_STR(bar->alt, "A");
                YAMD_CHECK_NEAR(bar->x, 56.0, 0.001);
                YAMD_CHECK_NEAR(bar->y, 42.0, 0.001);
                YAMD_CHECK_NEAR(bar->w, 8.0, 0.001);
                YAMD_CHECK_NEAR(bar->h, 40.0, 0.001);
                YAMD_CHECK_STR(bar->text, "");
            }
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_DIAGRAM_ACTIVATION), 1);
        }
        yamd_box_free(column);
    }
    /* Nested activate/deactivate creates a second bar offset to the right of
     * the outer one, with its own message span. */
    column = layout_text("```mermaid\nsequenceDiagram\nparticipant A as ABC\n"
                         "participant B as ABCD\nactivate A\nA->>B: ABCD\nactivate A\n"
                         "A->>B: ABCD\ndeactivate A\ndeactivate A\n```\n",
                         400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *outer = NULL, *inner = NULL, *ch;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            for (ch = block->first_child ? block->first_child->first_child : NULL; ch;
                 ch = ch->next) {
                if (ch->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;
                if (ch->x < 60.0)
                    outer = ch;
                else
                    inner = ch;
            }
            YAMD_CHECK(outer != NULL && inner != NULL);
            if (outer) {
                YAMD_CHECK_NEAR(outer->x, 56.0, 0.001);
                YAMD_CHECK_NEAR(outer->y, 42.0, 0.001);
                YAMD_CHECK_NEAR(outer->h, 80.0, 0.001);
            }
            if (inner) {
                YAMD_CHECK_NEAR(inner->x, 64.0, 0.001);
                YAMD_CHECK_NEAR(inner->y, 82.0, 0.001);
                YAMD_CHECK_NEAR(inner->h, 40.0, 0.001);
            }
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_DIAGRAM_ACTIVATION), 2);
        }
        yamd_box_free(column);
    }
    /* Deep nesting is not capped at eight levels: every activate/deactivate
     * pair produces a bar, shifted right by 8pt per level. */
    {
        char deep[2048];
        size_t at = 0;
        int lvl;
        at += (size_t)snprintf(deep + at, sizeof deep - at,
                               "```mermaid\nsequenceDiagram\nparticipant A as ABC\n"
                               "participant B as ABCD\n");
        for (lvl = 0; lvl < 10; lvl++) {
            at += (size_t)snprintf(deep + at, sizeof deep - at,
                                   "activate A\nA->>B: ABCD\n");
        }
        for (lvl = 0; lvl < 10; lvl++)
            at += (size_t)snprintf(deep + at, sizeof deep - at, "deactivate A\n");
        at += (size_t)snprintf(deep + at, sizeof deep - at, "```\n");
        column = layout_text(deep, 400.0);
        YAMD_CHECK(column != NULL);
        if (column) {
            const yamd_box *deepest = NULL, *ch;
            block = nth_child(column, 0);
            YAMD_CHECK(block != NULL);
            if (block) {
                YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_DIAGRAM_ACTIVATION), 10);
                for (ch = block->first_child ? block->first_child->first_child : NULL; ch;
                     ch = ch->next) {
                    if (ch->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;
                    if (ch->x > 127.0) deepest = ch;
                }
                YAMD_CHECK(deepest != NULL);
                if (deepest) {
                    YAMD_CHECK_STR(deepest->alt, "A");
                    YAMD_CHECK_NEAR(deepest->x, 128.0, 0.001);
                    YAMD_CHECK_NEAR(deepest->y, 402.0, 0.001);
                    YAMD_CHECK_NEAR(deepest->h, 40.0, 0.001);
                }
            }
            yamd_box_free(column);
        }
    }
    /* `autonumber` prefixes message labels with a running number until
     * `autonumber off`, and the dump records the number per message. */
    {
        static const char k_num[] =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "autonumber\nA->>B: ABCD\nA->>B: ABCD\nautonumber off\nA->>B: ABCD\n```\n";
        yamd_diag *diag = yamd_diag_parse(k_num + 11, strlen(k_num) - 11 - 4, 0);
        char *dump;
        YAMD_CHECK(diag != NULL);
        if (diag) {
            dump = yamd_diag_dump(diag);
            YAMD_CHECK(dump != NULL);
            if (dump) {
                YAMD_CHECK(strstr(dump, "message A->B \"ABCD\" number=1") != NULL);
                YAMD_CHECK(strstr(dump, "message A->B \"ABCD\" number=2") != NULL);
                YAMD_CHECK(strstr(dump, "message A->B \"ABCD\" number=3") == NULL);
                free(dump);
            }
            yamd_diag_free(diag);
        }
        column = layout_text(k_num, 400.0);
        YAMD_CHECK(column != NULL);
        if (column) {
            const yamd_box *ch;
            const char *texts[3] = { NULL, NULL, NULL };
            int n = 0;
            block = nth_child(column, 0);
            YAMD_CHECK(block != NULL);
            if (block) {
                for (ch = block->first_child ? block->first_child->first_child : NULL; ch;
                     ch = ch->next) {
                    if (ch->type != YAMD_BOX_DIAGRAM_MESSAGE) continue;
                    if (n < 3) texts[n++] = ch->text;
                }
                YAMD_CHECK_INT(n, 3);
                if (n == 3) {
                    YAMD_CHECK_STR(texts[0], "1. ABCD");
                    YAMD_CHECK_STR(texts[1], "2. ABCD");
                    YAMD_CHECK_STR(texts[2], "ABCD");
                }
            }
            yamd_box_free(column);
        }
    }
    /* `autonumber <start> <step>` selects the first number and increment;
     * a single number keeps step 1, and invalid arguments leave numbering off. */
    {
        static const char k_step[] =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "autonumber 10 5\nA->>B: ABCD\nA->>B: ABCD\n```\n";
        yamd_diag *diag = yamd_diag_parse(k_step + 11, strlen(k_step) - 11 - 4, 0);
        char *dump;
        YAMD_CHECK(diag != NULL);
        if (diag) {
            dump = yamd_diag_dump(diag);
            YAMD_CHECK(dump != NULL);
            if (dump) {
                YAMD_CHECK(strstr(dump, "message A->B \"ABCD\" number=10") != NULL);
                YAMD_CHECK(strstr(dump, "message A->B \"ABCD\" number=15") != NULL);
                YAMD_CHECK(strstr(dump, "number=11") == NULL);
                free(dump);
            }
            yamd_diag_free(diag);
        }
        column = layout_text(k_step, 400.0);
        YAMD_CHECK(column != NULL);
        if (column) {
            const yamd_box *ch;
            const char *texts[2] = { NULL, NULL };
            int n = 0;
            block = nth_child(column, 0);
            YAMD_CHECK(block != NULL);
            if (block) {
                for (ch = block->first_child ? block->first_child->first_child : NULL; ch;
                     ch = ch->next) {
                    if (ch->type != YAMD_BOX_DIAGRAM_MESSAGE) continue;
                    if (n < 2) texts[n++] = ch->text;
                }
                YAMD_CHECK_INT(n, 2);
                if (n == 2) {
                    YAMD_CHECK_STR(texts[0], "10. ABCD");
                    YAMD_CHECK_STR(texts[1], "15. ABCD");
                }
            }
            yamd_box_free(column);
        }
        {
            static const char k_one[] =
                "```mermaid\nsequenceDiagram\nparticipant A as ABC\nautonumber 3\n"
                "A->>A: ABCD\nA->>A: ABCD\n```\n";
            yamd_diag *one = yamd_diag_parse(k_one + 11, strlen(k_one) - 11 - 4, 0);
            YAMD_CHECK(one != NULL);
            if (one) {
                dump = yamd_diag_dump(one);
                YAMD_CHECK(dump != NULL);
                if (dump) {
                    YAMD_CHECK(strstr(dump, "number=3") != NULL);
                    YAMD_CHECK(strstr(dump, "number=4") != NULL);
                    free(dump);
                }
                yamd_diag_free(one);
            }
        }
        {
            static const char k_bad[] =
                "```mermaid\nsequenceDiagram\nparticipant A as ABC\nautonumber 5 0\n"
                "A->>A: ABCD\n```\n";
            yamd_diag *bad = yamd_diag_parse(k_bad + 11, strlen(k_bad) - 11 - 4, 0);
            YAMD_CHECK(bad != NULL);
            if (bad) {
                dump = yamd_diag_dump(bad);
                YAMD_CHECK(dump != NULL);
                if (dump) {
                    YAMD_CHECK(strstr(dump, "number=") == NULL);
                    free(dump);
                }
                yamd_diag_free(bad);
            }
        }
    }
    /* Flow edge labels keep the label in the edge box text (the ids stay in
     * alt), and a self message reserves room to the right of its actor. */
    column = layout_text("```mermaid\ngraph TD\nA[ABC] -->|ABCD| B[ABCD]\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *edge;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            edge = find_type_box(block, YAMD_BOX_DIAGRAM_EDGE);
            YAMD_CHECK(edge != NULL);
            if (edge) {
                YAMD_CHECK_STR(edge->text, "ABCD");
                YAMD_CHECK_STR(edge->alt, "A->B");
                YAMD_CHECK_NEAR(edge->size, 12.0, 0.001);
            }
        }
        yamd_box_free(column);
    }
    column = layout_text("```mermaid\nsequenceDiagram\nparticipant A as ABC\nA->>A: ABCD\n```\n",
                         400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *msg;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            msg = find_type_box(block, YAMD_BOX_DIAGRAM_MESSAGE);
            YAMD_CHECK(msg != NULL);
            if (msg) {
                YAMD_CHECK_NEAR(msg->x, 148.0, 0.001);
                YAMD_CHECK_NEAR(msg->w, 120.0, 0.001);
                YAMD_CHECK(block->first_child && block->first_child->w > 280.0);
            }
        }
        yamd_box_free(column);
    }
    /* max_visual_height shrinks a tall visual block to fit the page and never
     * enlarges a block that already fits. */
    {
        static const char k_tall[] =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "A->>B: ABCD\nA->>B: ABCD\nA->>B: ABCD\nA->>B: ABCD\nA->>B: ABCD\n```\n";
        yamd_md_options md_options;
        yamd_layout_options options;
        yamd_md_document *md_doc;
        yamd_box *natural, *shrunk, *unchanged;
        double natural_h = 0.0, natural_size = 0.0;
        yamd_md_options_typora(&md_options);
        yamd_layout_options_init(&options);
        YAMD_CHECK_NEAR(options.max_visual_height, 0.0, 0.001);
        options.width = 400.0;
        md_doc = yamd_md_parse(k_tall, strlen(k_tall), &md_options);
        YAMD_CHECK(md_doc != NULL);
        if (md_doc) {
            natural = yamd_layout_document(md_doc, &options);
            YAMD_CHECK(natural != NULL);
            if (natural) {
                block = nth_child(natural, 0);
                YAMD_CHECK(block != NULL);
                if (block) {
                    const yamd_box *actor = find_type_box(block, YAMD_BOX_DIAGRAM_ACTOR);
                    natural_h = block->h;
                    YAMD_CHECK(natural_h > 200.0);
                    if (actor) natural_size = actor->size;
                    YAMD_CHECK(natural_size > 0.0);
                }
                yamd_box_free(natural);
            }
            options.max_visual_height = 60.0;
            shrunk = yamd_layout_document(md_doc, &options);
            YAMD_CHECK(shrunk != NULL);
            if (shrunk) {
                block = nth_child(shrunk, 0);
                YAMD_CHECK(block != NULL);
                if (block) {
                    const yamd_box *actor = find_type_box(block, YAMD_BOX_DIAGRAM_ACTOR);
                    YAMD_CHECK(block->h <= 60.0 + 0.001);
                    YAMD_CHECK(block->h > 50.0);
                    if (block->first_child) YAMD_CHECK(block->first_child->w <= 400.0 + 0.001);
                    YAMD_CHECK(actor != NULL);
                    if (actor) YAMD_CHECK(actor->size > 0.0 && actor->size < natural_size);
                }
                yamd_box_free(shrunk);
            }
            options.max_visual_height = natural_h + 100.0;
            unchanged = yamd_layout_document(md_doc, &options);
            YAMD_CHECK(unchanged != NULL);
            if (unchanged) {
                block = nth_child(unchanged, 0);
                YAMD_CHECK(block != NULL);
                if (block) YAMD_CHECK_NEAR(block->h, natural_h, 0.001);
                yamd_box_free(unchanged);
            }
            yamd_md_free(md_doc);
        }
    }
    /* Turning the math/diagram layout off keeps the old "no box, no height"
     * behavior (PDF uses this because its walker cannot draw them yet). */
    {
        yamd_md_options md_options;
        yamd_layout_options options;
        yamd_md_document *md_doc;
        static const char k_off_src[] = "$$\nA^B\n$$\n\n```mermaid\ngraph TD\nA-->B\n```\n";
        yamd_md_options_typora(&md_options);
        yamd_layout_options_init(&options);
        options.width = 400.0;
        options.math_diagrams = 0;
        md_doc = yamd_md_parse(k_off_src, strlen(k_off_src), &md_options);
        YAMD_CHECK(md_doc != NULL);
        if (md_doc) {
            yamd_box *off = yamd_layout_document(md_doc, &options);
            YAMD_CHECK(off != NULL);
            if (off) {
                YAMD_CHECK_INT((long long)count_type(off, YAMD_BOX_BLOCK), 0);
                YAMD_CHECK_NEAR(off->h, 0.0, 0.001);
                yamd_box_free(off);
            }
            yamd_md_free(md_doc);
        }
    }
    /* A wide formula or diagram shrinks to the available width. */
    column = layout_text("$$\nA^B + \\frac{A}{B}\n$$\n", 20.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block && block->first_child) {
            const yamd_box *text_box = find_type_box(block, YAMD_BOX_TEXT);
            YAMD_CHECK(block->first_child->w <= 20.0 + 0.001);
            YAMD_CHECK(block->h < formula_h);
            YAMD_CHECK(text_box != NULL);
            if (text_box) YAMD_CHECK(text_box->size > 0.0 && text_box->size < 16.0);
        }
        yamd_box_free(column);
    }
    column = layout_text("$$\n\\left[\\frac{A}{B}\\right]\n$$\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            char *snap = yamd_box_snapshot(block);
            YAMD_CHECK(snap != NULL);
            if (snap) {
                YAMD_CHECK(strstr(snap, "\"[\"") != NULL);
                YAMD_CHECK(strstr(snap, "\"]\"") != NULL);
                free(snap);
            }
        }
        yamd_box_free(column);
    }
    column = layout_text("$$\n\\frac{\\left[\\frac{A}{B}\\right]}{B}\n$$\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            const yamd_box *delim = find_type_box(block, YAMD_BOX_DELIM);
            YAMD_CHECK(delim != NULL);
            if (delim && delim->first_child && delim->first_child->next) {
                const yamd_box *l = delim->first_child;
                const yamd_box *r = l->next->next;
                YAMD_CHECK(l->size >= l->h - 0.01);
                YAMD_CHECK(r != NULL && r->size == l->size && r->size >= r->h - 0.01);
            }
        }
        yamd_box_free(column);
    }
    column = layout_text("```mermaid\ngraph TD\nA[ABC] --> B[ABCD] --> C[ABC]\n```\n", 40.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block && block->first_child) YAMD_CHECK(block->first_child->w <= 40.0 + 0.001);
        yamd_box_free(column);
    }
    /* A malformed formula or a diagram with no nodes falls back to its source
     * as a code block instead of disappearing or overlapping what follows. */
    column = layout_text("$$\n\\frac{A}{B\n$$\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT(block->role, YAMD_BOX_ROLE_CODE);
            YAMD_CHECK(block->h > 20.0);
        }
        yamd_box_free(column);
    }
    column = layout_text("```mermaid\n\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT(block->role, YAMD_BOX_ROLE_CODE);
            YAMD_CHECK(block->h > 20.0);
        }
        yamd_box_free(column);
    }

    /* The whole tree, as the snapshot every later change to the geometry has to
     * agree with. */
    column = layout_text(markdown, 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        char *snapshot = yamd_box_snapshot(column);
        static const char expected[] =
            "column 0.0 0.0 400.0 284.2\n"
            "  block 0.0 0.0 60.0 25.6 [paragraph]\n"
            "    line 0.0 0.0 60.0 25.6\n"
            "      run 0.0 4.8 60.0 16.0 \"para one\"\n"
            "  block 0.0 56.8 80.0 51.2 [heading]\n"
            "    line 0.0 56.8 80.0 51.2\n"
            "      run 0.0 66.4 80.0 32.0 \"Title\"\n"
            "  block 0.0 112.8 72.0 45.6 [quote]\n"
            "    block 24.0 122.8 48.0 25.6 [paragraph]\n"
            "      line 24.0 122.8 48.0 25.6\n"
            "        run 24.0 127.6 48.0 16.0 \"quoted\"\n"
            "  block 0.0 170.4 64.0 51.2 [list]\n"
            "    block 0.0 170.4 64.0 25.6 [item]\n"
            "      run 0.0 175.2 16.0 16.0 \"•\"\n"
            "      block 24.0 170.4 40.0 25.6\n"
            "        block 24.0 170.4 40.0 25.6 [paragraph]\n"
            "          line 24.0 170.4 40.0 25.6\n"
            "            run 24.0 175.2 40.0 16.0 \"alpha\"\n"
            "    block 0.0 196.0 56.0 25.6 [item]\n"
            "      run 0.0 200.8 16.0 16.0 \"•\"\n"
            "      block 24.0 196.0 32.0 25.6\n"
            "        block 24.0 196.0 32.0 25.6 [paragraph]\n"
            "          line 24.0 196.0 32.0 25.6\n"
            "            run 24.0 200.8 32.0 16.0 \"beta\"\n"
            "  rule 0.0 245.6 400.0 1.0 [rule]\n"
            "  block 0.0 258.6 32.0 25.6 [paragraph]\n"
            "    line 0.0 258.6 32.0 25.6\n"
            "      run 0.0 263.4 32.0 16.0 \"last\"\n";
        yamd_test_count_check();
        if (!snapshot || strcmp(snapshot, expected) != 0) {
            yamd_test_fail(__FILE__, __LINE__, "布局快照", "期望:\n%s实际:\n%s", expected,
                           snapshot ? snapshot : "(null)");
        }
        free(snapshot);
        yamd_box_free(column);
    }
}

/* The number run and the text run of a code line, in that order. */
static const yamd_box *code_number(const yamd_box *line) {
    return line ? nth_child(line, 0) : NULL;
}

static const yamd_box *code_source(const yamd_box *line) {
    return line ? nth_child(line, 1) : NULL;
}

/* TC-LAY-006: a fenced code block is a CUI-style card: a 40-point header,
 * 16-point side padding and a 14-point top and bottom pad around monospace
 * lines; the line number is right-aligned in a gutter at least two digits wide
 * and no wrapping happens however wide a line gets.
 *
 * Reference metrics (core/layout.c): a monospace character is 0.6 em, so 9.6
 * points at 16; the gutter starts YAMD_CODE_PAD_X = 16 from the block edge, is
 * at least two digits wide (19.2), and the code column starts YAMD_CODE_GAP =
 * 12 after it. Number and text share the body's 25.6 line box, the first line
 * sitting YAMD_CODE_HEADER_HEIGHT + YAMD_CODE_PAD_Y = 54 points below the top.
 *
 * The "no wrapping" check is a contrast rather than a width bound: the same
 * forty characters in the same 100 points are four lines as a paragraph and one
 * line as code. A bound like `block->w <= width` would stay green if the code
 * path started wrapping at the column edge and reported the last line's width,
 * so the case lays out both and compares the line counts.
 */
static void case_layout_code_block(void) {
    yamd_box *column;
    const yamd_box *block, *first, *second, *num, *src;

    /* Two source lines. The gutter is at least two digits wide (19.2), so the
     * code column starts at 16 + 19.2 + 12 = 47.2. "cccc" is 4 x 9.6 = 38.4, so
     * the widest line is 47.2 + 38.4 = 85.6, the card is 16 points wider and
     * its height is 40 header + 14 pad + 2 x 25.6 + 14 pad = 119.2. */
    column = layout_text("```\naa\ncccc\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 2);
            YAMD_CHECK_NEAR(block->h, 40.0 + 14.0 + 2 * 25.6 + 14.0, 0.001);
            YAMD_CHECK_NEAR(block->w, 47.2 + 38.4 + 16.0, 0.001);
            first = nth_child(block, 0);
            second = nth_child(block, 1);
            num = code_number(first);
            src = code_source(second);
            YAMD_CHECK(num != NULL);
            YAMD_CHECK(src != NULL);
            if (num) {
                /* One digit, right-aligned in the two-digit gutter: the number
                 * ends where the gutter ends, 16 + 19.2 = 35.2 from the edge. */
                YAMD_CHECK_NEAR(num->x, 25.6, 0.001);
                YAMD_CHECK_NEAR(num->w, 9.6, 0.001);
                YAMD_CHECK_NEAR(num->x + num->w, 35.2, 0.001);
            }
            if (src) {
                YAMD_CHECK_NEAR(src->x, 47.2, 0.001);
                YAMD_CHECK_NEAR(src->w, 38.4, 0.001);
                /* Runs in different lines sit at the same offset inside their line box. */
                YAMD_CHECK_NEAR(src->y, num->y, 0.001);
                YAMD_CHECK_NEAR(src->x + src->w, second->w, 0.001);
            }
            /* The line box is the body's, not a run's: 25.6 either way. */
            YAMD_CHECK_NEAR(first->h, 25.6, 0.001);
            YAMD_CHECK_NEAR(first->y, 54.0, 0.001);
            YAMD_CHECK_NEAR(second->y - first->y, 25.6, 0.001);
        }
        yamd_box_free(column);
    }

    /* Monospace, measured against the body face instead of asserted through the
     * style bit: the same four characters are 4 x 9.6 = 38.4 in code and 4 x 8 =
     * 32 in a paragraph. Reading the flag alone would stay green if the
     * monospace advance were made equal to the regular one. */
    column = layout_text("cccc\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *para_line = nth_child(nth_child(column, 0), 0);
        const yamd_box *para_run = nth_child(para_line, 0);
        YAMD_CHECK(para_run != NULL);
        if (para_run) {
            YAMD_CHECK_NEAR(para_run->w, 32.0, 0.001);
            YAMD_CHECK_NEAR(38.4 - para_run->w, 6.4, 0.001); /* 4 x 1.6 */
        }
        yamd_box_free(column);
    }

    /* Ten lines. The gutter is 19.2 and the code column sits at 16 + 19.2 + 12
     * = 47.2 on every line. The numbers are right-aligned inside that 19.2: a
     * one-digit number starts at 25.6, a two-digit one at 16, and both end at
     * 35.2. That pair is what makes the alignment observable; a single-digit
     * block alone cannot tell right-alignment from a fixed inset. */
    column = layout_text("```\nl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        size_t n = 0;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 10);
            YAMD_CHECK_NEAR(block->h, 40.0 + 14.0 + 10 * 25.6 + 14.0, 0.001);
            for (first = block->first_child; first; first = first->next) {
                const yamd_box *number = code_number(first);
                const yamd_box *text = code_source(first);
                YAMD_CHECK(number != NULL);
                YAMD_CHECK(text != NULL);
                if (number) YAMD_CHECK_NEAR(number->x + number->w, 16.0 + 19.2, 0.001);
                if (text) YAMD_CHECK_NEAR(text->x, 47.2, 0.001);
                YAMD_CHECK_NEAR(first->y, 54.0 + (double)n * 25.6, 0.001);
                n++;
            }
            YAMD_CHECK_INT((long long)n, 10);
            /* The two ends of the gutter, named so a change to either one reds
             * with a number that says which. */
            num = code_number(nth_child(block, 0));
            src = code_number(nth_child(block, 9));
            if (num) YAMD_CHECK_NEAR(num->x, 25.6, 0.001); /* 35.2 - 9.6 */
            if (src) YAMD_CHECK_NEAR(src->x, 16.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* Forty characters in 100 points. As code: one line, 47.2 + 40 x 9.6 =
     * 431.2 wide, the card 447.2 wide, which is wider than the column - the
     * viewport scrolls, the block does not fold. As a paragraph: four lines of
     * twelve, twelve, twelve and four. */
    column = layout_text("```\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n```\n", 100.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 1);
            YAMD_CHECK_NEAR(block->w, 47.2 + 40 * 9.6 + 16.0, 0.001);
            YAMD_CHECK(block->w > 100.0);
            YAMD_CHECK_NEAR(column->w, 47.2 + 40 * 9.6 + 16.0, 0.001);
        }
        yamd_box_free(column);
    }
    column = layout_text("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n", 100.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 4);
        yamd_box_free(column);
    }

    /* An empty literal is one empty line, and a trailing newline closes the last
     * line instead of opening another: the literal "abc\n" is one line, not two. */
    column = layout_text("```\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 1);
            src = code_source(nth_child(block, 0));
            YAMD_CHECK(src != NULL);
            if (src) {
                YAMD_CHECK_NEAR(src->w, 0.0, 0.001);
                YAMD_CHECK_NEAR(nth_child(block, 0)->w, 47.2, 0.001); /* the gutter and gap */
            }
        }
        yamd_box_free(column);
    }
    column = layout_text("```\nabc\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 1);
            src = code_source(nth_child(block, 0));
            if (src) YAMD_CHECK_NEAR(src->w, 28.8, 0.001); /* 3 x 9.6 */
        }
        yamd_box_free(column);
    }

    /* The space below the block is the paragraph's 12 points: one line of code
     * is 40 + 14 + 25.6 + 14 = 93.6 tall, so a following paragraph starts at
     * 105.6; inside a list item the item owns the spacing, so a code block that
     * follows the item's text starts at 25.6 with no band in between. */
    column = layout_text("```\naa\n```\n\nafter\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        second = nth_child(column, 1);
        YAMD_CHECK(second != NULL);
        if (second) YAMD_CHECK_NEAR(second->y, 40.0 + 14.0 + 25.6 + 14.0 + 12.0, 0.001);
        yamd_box_free(column);
    }
    column = layout_text("- one\n\n  ```\n  aa\n  ```\n\n  two\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *item = nth_child(nth_child(column, 0), 0);
        const yamd_box *content = nth_child(item, 1);
        const yamd_box *third = nth_child(content, 2);
        block = nth_child(content, 1);
        YAMD_CHECK(block != NULL);
        YAMD_CHECK(third != NULL);
        if (block) {
            YAMD_CHECK_NEAR(block->y, 25.6, 0.001); /* no 12-point band */
            /* Coordinates are relative to the parent (core/display.h), so the
             * absolute position is a sum: item content at 24, the code block at
             * 0 inside it, its own padding 16 plus the right-aligned single-digit
             * label offset (19.2 - 9.6 = 9.6) - the number lands 24 + 25.6 points
             * in. Each level is asserted where it lives; asking for 49.6 on one
             * of them would be asking the wrong coordinate system. */
            YAMD_CHECK_NEAR(content->x, 24.0, 0.001);
            YAMD_CHECK_NEAR(block->x, 0.0, 0.001);
            num = code_number(nth_child(block, 0));
            YAMD_CHECK(num != NULL);
            if (num) YAMD_CHECK_NEAR(num->x, 25.6, 0.001);
        }
        /* The reason the block *followed* by a paragraph matters: a block's
         * margin_bottom shows on the next block, not on itself, so a code block
         * that ends the item would keep this assertion green with the in_list
         * rule deleted. "two" at 25.6 + 25.6 = 51.2 says the item's spacing
         * really is the item's: with the 12 points added back it lands 63.2. */
        if (third) YAMD_CHECK_NEAR(third->y, 25.6 + 93.6, 0.001);
        yamd_box_free(column);
    }
}

/* The n-th row, and the n-th cell of a row, as boxes. */
static const yamd_box *table_row(const yamd_box *table, size_t index) {
    return nth_child(table, index);
}

static const yamd_box *table_cell(const yamd_box *row, size_t index) {
    return nth_child(row, index);
}

/* TC-LAY-007: a table's columns are as wide as the delimiter row says, and the
 * alignment moves the text inside its column without moving the column.
 *
 * Reference metrics (core/layout.c): a cell pads 12 points left and right and 8
 * points above and below, so a row of one text line is 25.6 + 16 = 41.6 tall. The
 * column widths are `width * dashes / total dashes` (FR-TBL-005): with dashes
 * 4:2:2 in 400 points that is 200 / 100 / 100, and with 1:3 it is 100 / 300 -
 * both exact, which is why the fixtures use those ratios.
 *
 * The alignment check is a pair, not a number: the header's "b" and the body's
 * "yyyy" sit in the same column, both end 12 points before the column's right
 * edge (88 from the column's left edge), and start 24 points apart. A single
 * cell could not tell right-alignment from a narrower column.
 */
static void case_layout_table(void) {
    /* FR-MD-013, FR-TBL-005 */
    const char *markdown = "| a | b | c |\n|----|--:|--|\n| xx | yyyy | zz |\n";
    yamd_box *column = layout_text(markdown, 400.0);
    const yamd_box *table, *row0, *row1, *cell, *line;

    YAMD_CHECK(column != NULL);
    if (!column) return;
    table = nth_child(column, 0);
    YAMD_CHECK(table != NULL);
    if (table) {
        /* The table spans the column exactly, and the blocks after it start 12
         * points below it. */
        YAMD_CHECK_NEAR(table->w, 400.0, 0.001);
        YAMD_CHECK_NEAR(table->h, 83.2, 0.001); /* 2 rows of 41.6 */
        YAMD_CHECK_NEAR(table->margin_bottom, 12.0, 0.001);
        YAMD_CHECK_INT((long long)count_type(table, YAMD_BOX_LINE), 6); /* 2 rows x 3 cells */

        row0 = table_row(table, 0);
        row1 = table_row(table, 1);
        YAMD_CHECK(row0 != NULL);
        YAMD_CHECK(row1 != NULL);
        if (row0 && row1) {
            /* 4:2:2 dashes out of 8, so the columns take a half, a quarter and a
             * quarter of 400. */
            static const double widths[3] = { 200.0, 100.0, 100.0 };
            static const double xs[3] = { 0.0, 200.0, 300.0 };
            size_t i;
            YAMD_CHECK_NEAR(row0->y, 0.0, 0.001);
            YAMD_CHECK_NEAR(row1->y, 41.6, 0.001);
            YAMD_CHECK_NEAR(row0->h, 41.6, 0.001); /* 25.6 + 2 x 8 */
            /* Three cells, read as children: count_type would also count the
             * content block inside each cell, because it recurses. */
            YAMD_CHECK(nth_child(row0, 3) == NULL);
            for (i = 0; i < 3; i++) {
                cell = table_cell(row0, i);
                YAMD_CHECK(cell != NULL);
                if (!cell) continue;
                YAMD_CHECK_NEAR(cell->x, xs[i], 0.001);
                YAMD_CHECK_NEAR(cell->w, widths[i], 0.001);
                YAMD_CHECK_NEAR(cell->h, 41.6, 0.001);
                /* Coordinates are relative to the parent, so the cell's content
                 * is 12 points in whatever the cell's own x is. */
                YAMD_CHECK_NEAR(nth_child(cell, 0) ? nth_child(cell, 0)->x : -1.0, 12.0, 0.001);
                YAMD_CHECK_NEAR(nth_child(cell, 0) ? nth_child(cell, 0)->y : -1.0, 8.0, 0.001);
            }

            /* Column 2 is right-aligned: the two cells end at the same 88 points
             * (12 of pad + 76 of content), and their left edges differ by the
             * difference in their widths. */
            cell = table_cell(row0, 1);
            line = cell ? nth_child(nth_child(cell, 0), 0) : NULL;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(12.0 + line->x + line->w, 88.0, 0.001);
                YAMD_CHECK_NEAR(line->x, 68.0, 0.001); /* 76 - 8 for "b" */
                YAMD_CHECK_NEAR(line->w, 8.0, 0.001);
            }
            cell = table_cell(row1, 1);
            line = cell ? nth_child(nth_child(cell, 0), 0) : NULL;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(12.0 + line->x + line->w, 88.0, 0.001);
                YAMD_CHECK_NEAR(line->x, 44.0, 0.001); /* 76 - 32 for "yyyy" */
                YAMD_CHECK_NEAR(line->w, 32.0, 0.001);
            }

            /* Column 1 is left-aligned (no colon in the delimiter): both cells
             * start at the pad, so their left edges agree and their right edges
             * do not. Reading the same two cells the other way round is what
             * makes "right-aligned" a property of the column and not of a cell.
             * The line's x is relative to the content block, which is already at
             * the pad, so "left-aligned" reads as x = 0 here. */
            line = nth_child(nth_child(table_cell(row0, 0), 0), 0);
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(line->x, 0.0, 0.001);
                YAMD_CHECK_NEAR(line->w, 8.0, 0.001);
            }
            line = nth_child(nth_child(table_cell(row1, 0), 0), 0);
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(line->x, 0.0, 0.001);
                YAMD_CHECK_NEAR(line->w, 16.0, 0.001);
            }

            /* Header text is bold, body text keeps the regular weight. Bold
             * does not move the runs, so the measurements above stay valid. */
            line = nth_child(nth_child(table_cell(row0, 0), 0), 0);
            YAMD_CHECK(line && line->first_child);
            if (line && line->first_child)
                YAMD_CHECK((line->first_child->style & YAMD_FONT_BOLD) != 0);
            line = nth_child(nth_child(table_cell(row1, 0), 0), 0);
            YAMD_CHECK(line && line->first_child);
            if (line && line->first_child)
                YAMD_CHECK((line->first_child->style & YAMD_FONT_BOLD) == 0);
        }
        yamd_box_free(column);
    }

    /* A different dash ratio gives a different split: 1:3 in 400 points is
     * 100 / 300. This is the check that the widths come from the delimiter row
     * and not from the text - the two columns have the same single character. */
    column = layout_text("| a | b |\n|-|---|\n| x | y |\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        table = nth_child(column, 0);
        row0 = table ? table_row(table, 0) : NULL;
        YAMD_CHECK(row0 != NULL);
        if (row0) {
            YAMD_CHECK_NEAR(table_cell(row0, 0) ? table_cell(row0, 0)->w : -1.0, 100.0, 0.001);
            YAMD_CHECK_NEAR(table_cell(row0, 1) ? table_cell(row0, 1)->w : -1.0, 300.0, 0.001);
            YAMD_CHECK_NEAR(table_cell(row0, 1) ? table_cell(row0, 1)->x : -1.0, 100.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* A cell whose text does not fit its column wraps inside the column instead
     * of widening it: 16 characters in the 76 points a 100-point column offers
     * after the padding break after 9 of them (72 points), and the row grows to
     * 51.2 + 16 = 67.2. */
    column = layout_text("| aaaaaaaaaaaaaaaa | b |\n|-|-|\n| c | d |\n", 200.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        table = nth_child(column, 0);
        row0 = table ? table_row(table, 0) : NULL;
        cell = row0 ? table_cell(row0, 0) : NULL;
        YAMD_CHECK(table != NULL);
        YAMD_CHECK(cell != NULL);
        if (table && cell) {
            const yamd_box *content = nth_child(cell, 0);
            YAMD_CHECK_NEAR(cell->w, 100.0, 0.001); /* the column did not grow */
            YAMD_CHECK_NEAR(cell->h, 67.2, 0.001);
            YAMD_CHECK_INT((long long)count_type(content, YAMD_BOX_LINE), 2);
            if (content && content->first_child) {
                YAMD_CHECK_NEAR(content->first_child->w, 72.0, 0.001);
                YAMD_CHECK_NEAR(content->first_child->next ? content->first_child->next->w : -1.0,
                                56.0, 0.001);
            }
            YAMD_CHECK_NEAR(table->h, 108.8, 0.001); /* 67.2 + 41.6 */
        }
        yamd_box_free(column);
    }

    /* Right alignment is applied to each line, not to the block: a wrapped cell
     * in a right-aligned column has both of its lines ending at the pad. Block
     * alignment would put both lines at the same x and leave the shorter one
     * far from the edge - which is exactly what this pair would catch. */
    column = layout_text("| h | h |\n|--:|--:|\n| alpha beta gamma | b |\n", 200.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        table = nth_child(column, 0);
        row1 = table ? table_row(table, 1) : NULL;
        cell = row1 ? table_cell(row1, 0) : NULL;
        YAMD_CHECK(cell != NULL);
        if (cell) {
            const yamd_box *content = nth_child(cell, 0);
            const yamd_box *first = content ? content->first_child : NULL;
            const yamd_box *second = first ? first->next : NULL;
            YAMD_CHECK(first != NULL);
            YAMD_CHECK(second != NULL);
            if (first) {
                YAMD_CHECK_NEAR(first->w, 76.0, 0.001); /* "alpha beta" */
                YAMD_CHECK_NEAR(12.0 + first->x + first->w, 88.0, 0.001);
            }
            if (second) {
                YAMD_CHECK_NEAR(second->w, 44.0, 0.001); /* "gamma" + trailing space advance */
                YAMD_CHECK_NEAR(12.0 + second->x + second->w, 88.0, 0.001);
                /* The shorter line starts further right: both end at the pad,
                 * so their left edges must differ in the direction the width
                 * difference implies. */
                YAMD_CHECK(first != NULL && second->x > first->x);
            }
        }
        yamd_box_free(column);
    }

    /* Centering is asked as "the two gaps are equal" rather than as a number,
     * because the column widths here are a third of 400 and the x values come
     * out as 62.666...: an assertion on the property survives a change to the
     * padding, an assertion on the coordinate does not. */
    column = layout_text("| a | b |\n|:-:|--:|\n| xx | yy |\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        table = nth_child(column, 0);
        row0 = table ? table_row(table, 0) : NULL;
        cell = row0 ? table_cell(row0, 0) : NULL;
        YAMD_CHECK(cell != NULL);
        if (cell) {
            const yamd_box *content = nth_child(cell, 0);
            line = content ? content->first_child : NULL;
            YAMD_CHECK(line != NULL);
            YAMD_CHECK(content != NULL);
            if (line && content) {
                double content_w = cell->w - 24.0; /* both pads */
                /* Both measured inside the content block, which starts at the
                 * left pad: the gap before the text and the gap after it. */
                double before = line->x;
                double after = content_w - (line->x + line->w);
                YAMD_CHECK_NEAR(before, after, 0.001);
                YAMD_CHECK(before > 0.0);
                YAMD_CHECK_NEAR(content->w, 8.0, 0.001);
            }
        }
        yamd_box_free(column);
    }

    /* An empty cell does not collapse the row: the cell's own content still
     * lays one empty line, so the row stays one line tall and the other cell in
     * it keeps its text at the same height. The reason is worth naming because
     * there is no floor in the row code to lean on - a "at least one line"
     * clamp there was deleted as unreachable once this became its job. */
    column = layout_text("| a | b |\n|-|-|\n|  | c |\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        table = nth_child(column, 0);
        row1 = table ? table_row(table, 1) : NULL;
        cell = row1 ? table_cell(row1, 0) : NULL;
        YAMD_CHECK(row1 != NULL);
        YAMD_CHECK(cell != NULL);
        if (row1 && cell) {
            YAMD_CHECK_NEAR(row1->h, 41.6, 0.001);
            YAMD_CHECK_NEAR(cell->h, 41.6, 0.001);
            YAMD_CHECK_NEAR(nth_child(cell, 0) ? nth_child(cell, 0)->w : -1.0, 0.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* A paragraph after a table starts 12 points below it, and inside a list item
     * the item owns that space, so the block after the table starts right at the
     * table's bottom edge. The second check exists because the first one cannot
     * see the table's own margin: a block's margin_bottom shows on the block
     * after it, never on itself. */
    column = layout_text("| a |\n|-|\n| b |\n\nafter\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *after = nth_child(column, 1);
        YAMD_CHECK(after != NULL);
        if (after) YAMD_CHECK_NEAR(after->y, 95.2, 0.001); /* 83.2 + 12 */
        yamd_box_free(column);
    }
    column = layout_text("- one\n\n  | a |\n  |-|\n  | b |\n\n  two\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        const yamd_box *item = nth_child(nth_child(column, 0), 0);
        const yamd_box *content = nth_child(item, 1);
        const yamd_box *nested = nth_child(content, 1);
        const yamd_box *third = nth_child(content, 2);
        YAMD_CHECK(nested != NULL);
        YAMD_CHECK(third != NULL);
        if (nested && third) {
            YAMD_CHECK_NEAR(nested->y, 25.6, 0.001);
            YAMD_CHECK_NEAR(third->y, 25.6 + 83.2, 0.001); /* no 12-point band */
        }
        yamd_box_free(column);
    }
}

/* ---------------------------------------------------------------------------
 * Lazy layout (core/lazy.h): a document of `count` one-paragraph blocks, each
 * one source line, so the estimate (25.6 points) and the measurement (25.6 plus
 * the paragraph's 12-point space below, i.e. 37.6) are known numbers and the
 * difference between them is what the anchoring assertions need.
 * ------------------------------------------------------------------------- */

static char *make_paragraphs(int count) {
    size_t cap = (size_t)count * 24 + 1;
    char *text = (char *)malloc(cap);
    size_t used = 0;
    int i;

    if (!text) return NULL;
    for (i = 0; i < count; i++) {
        used += (size_t)snprintf(text + used, cap - used, "para %d\n\n", i);
    }
    return text;
}

/* How many blocks intersect [from, to): the most the lazy layout may have laid
 * out, since that is exactly the range it keeps boxes for. */
static int blocks_in_range(const yamd_lazy_doc *lazy, double from, double to) {
    int count = yamd_lazy_block_count(lazy);
    int i, n = 0;

    for (i = 0; i < count; i++) {
        double top = yamd_lazy_block_top(lazy, i);
        if (top < to && top + yamd_lazy_block_height(lazy, i) > from) n++;
    }
    return n;
}

/* Blocks that intersect [from, to) but have no box: invariant I4 failing. */
static int missing_in_view(const yamd_lazy_doc *lazy, double from, double to) {
    int count = yamd_lazy_block_count(lazy);
    int i, n = 0;

    for (i = 0; i < count; i++) {
        double top = yamd_lazy_block_top(lazy, i);
        if (top >= to || top + yamd_lazy_block_height(lazy, i) <= from) continue;
        if (!yamd_lazy_block_box(lazy, i)) n++;
    }
    return n;
}

/* The suite's own fixture factory: parse `markdown` and build an index for it.
 * The document outlives the index, so the caller owns both. */
static yamd_lazy_doc *lazy_text(yamd_md_document **out_doc, const char *markdown, double width,
                               double viewport) {
    yamd_md_options md_options;
    yamd_layout_options options;

    yamd_md_options_typora(&md_options);
    yamd_layout_options_init(&options);
    options.width = width;
    *out_doc = yamd_md_parse(markdown, strlen(markdown), &md_options);
    if (!*out_doc) return NULL;
    return yamd_lazy_new(*out_doc, &options, viewport);
}

/* TC-LAY-009: opening a long document lays out the blocks within one screen
 * above the viewport and one screen below it - not the document.
 *
 * The fixture is 400 one-line paragraphs, which is 400 blocks and about 15000
 * points of document for a 400-point window. The assertions are the ones that
 * would go red for "lay out everything, then pretend": the count of laid-out
 * blocks equals the count of blocks in the kept range and is a small fraction
 * of 400; a block at the far end has no box and still carries the estimate; and
 * moving the viewport releases the boxes it no longer needs without forgetting
 * the heights it paid for. */
static void case_layout_lazy(void) {
    char *markdown = make_paragraphs(400);
    yamd_md_document *doc = NULL;
    yamd_lazy_doc *lazy;
    const double viewport = 400.0;
    int count, far;
    double scroll, estimate;

    YAMD_CHECK(markdown != NULL);
    if (!markdown) return;
    lazy = lazy_text(&doc, markdown, 400.0, viewport);
    YAMD_CHECK(doc != NULL);
    YAMD_CHECK(lazy != NULL);
    if (lazy) {
        count = yamd_lazy_block_count(lazy);
        YAMD_CHECK_INT(count, 400);

        /* One screen above (nothing, at the top) and one below: the range is
         * [-400, 1200], so about 32 blocks. Laying out all 400 is what the case
         * is here to forbid. */
        YAMD_CHECK_INT(yamd_lazy_laid_count(lazy),
                       blocks_in_range(lazy, -viewport, viewport * 2.0));
        YAMD_CHECK(yamd_lazy_laid_count(lazy) < 40);
        YAMD_CHECK(yamd_lazy_laid_count(lazy) > 0);

        /* The range the index reports as holding boxes is the range it really
         * keeps them for, and it is a screenful rather than a document. A
         * painter walks this range instead of asking all 400 blocks whether
         * they have a box (core/lazy.h), so a range that says "everything"
         * would make every frame cost the document. */
        {
            int lo = 0, hi = 0, at, outside = 0;
            yamd_lazy_visible_range(lazy, &lo, &hi);
            YAMD_CHECK(hi - lo > 0);
            YAMD_CHECK(hi - lo < 40);
            for (at = 0; at < count; at++) {
                if (yamd_lazy_block_box(lazy, at) && (at < lo || at >= hi)) outside++;
            }
            YAMD_CHECK_INT(outside, 0);
        }

        /* The far end of the document: no box, no measurement, and the height
         * is the estimate - one source line at the document's line box. */
        far = count - 1;
        YAMD_CHECK(yamd_lazy_block_box(lazy, far) == NULL);
        YAMD_CHECK_INT(yamd_lazy_block_measured(lazy, far), 0);
        YAMD_CHECK_NEAR(yamd_lazy_block_height(lazy, far), 25.6, 0.001);

        /* The first block was measured, and its height is 12 points more than
         * the estimate: the space below a paragraph, which the estimate cannot
         * know and the measurement does. */
        YAMD_CHECK_INT(yamd_lazy_block_measured(lazy, 0), 1);
        YAMD_CHECK_NEAR(yamd_lazy_block_height(lazy, 0), 37.6, 0.001);

        /* Nothing on the first screen is missing (invariant I4). */
        YAMD_CHECK_INT(missing_in_view(lazy, 0.0, viewport), 0);

        /* A jump into the middle keeps the same bound, and the visible blocks
         * are laid out there too. */
        YAMD_CHECK_INT(yamd_lazy_scroll(lazy, yamd_lazy_total_height(lazy) / 2.0), 0);
        scroll = yamd_lazy_scroll_y(lazy);
        YAMD_CHECK(scroll > 0.0);
        YAMD_CHECK_INT(missing_in_view(lazy, scroll, scroll + viewport), 0);
        YAMD_CHECK_INT(yamd_lazy_laid_count(lazy),
                       blocks_in_range(lazy, scroll - viewport, scroll + viewport * 2.0));
        YAMD_CHECK(yamd_lazy_laid_count(lazy) < 80);

        /* The end of the document: clamped, and the last block has a box. */
        YAMD_CHECK_INT(yamd_lazy_scroll(lazy, 1e9), 0);
        YAMD_CHECK_NEAR(yamd_lazy_scroll_y(lazy), yamd_lazy_total_height(lazy) - viewport,
                        0.001);
        YAMD_CHECK(yamd_lazy_block_box(lazy, count - 1) != NULL);

        /* The first block is off screen now: its box is gone, but the height it
         * was measured at is still the index's answer. Forgetting it would make
         * the document height depend on where the reader has been. */
        YAMD_CHECK(yamd_lazy_block_box(lazy, 0) == NULL);
        YAMD_CHECK_INT(yamd_lazy_block_measured(lazy, 0), 1);
        YAMD_CHECK_NEAR(yamd_lazy_block_height(lazy, 0), 37.6, 0.001);

        yamd_lazy_free(lazy);
    }
    yamd_md_free(doc);
    doc = NULL;

    /* The edges of the same contract. An empty document is a valid index with no
     * blocks: opening one must not fail. */
    {
        yamd_lazy_doc *empty = lazy_text(&doc, "", 400.0, viewport);
        YAMD_CHECK(doc != NULL);
        YAMD_CHECK(empty != NULL);
        if (empty) {
            YAMD_CHECK_INT(yamd_lazy_block_count(empty), 0);
            YAMD_CHECK_INT(yamd_lazy_laid_count(empty), 0);
            YAMD_CHECK_NEAR(yamd_lazy_total_height(empty), 0.0, 0.001);
            YAMD_CHECK_INT(yamd_lazy_scroll(empty, 100.0), 0);
            YAMD_CHECK_NEAR(yamd_lazy_scroll_y(empty), 0.0, 0.001);
            yamd_lazy_free(empty);
        }
        yamd_md_free(doc);
    }

    /* A document shorter than the window: the offset clamps to 0 in both
     * directions, and everything in it is laid out because everything is in
     * range. */
    {
        yamd_lazy_doc *short_doc = lazy_text(&doc, "one\n\ntwo\n\nthree\n", 400.0, viewport);
        YAMD_CHECK(short_doc != NULL);
        if (short_doc) {
            YAMD_CHECK_INT(yamd_lazy_scroll(short_doc, 5000.0), 0);
            YAMD_CHECK_NEAR(yamd_lazy_scroll_y(short_doc), 0.0, 0.001);
            YAMD_CHECK_INT(yamd_lazy_scroll(short_doc, -50.0), 0);
            YAMD_CHECK_NEAR(yamd_lazy_scroll_y(short_doc), 0.0, 0.001);
            YAMD_CHECK_INT(yamd_lazy_laid_count(short_doc), yamd_lazy_block_count(short_doc));
            yamd_lazy_free(short_doc);
        }
        yamd_md_free(doc);
    }

    /* [TOC] is measured like any other laid-out block now (one placeholder
     * line here because the fixture has no headings), and its neighbours lay
     * out around its measured height. */
    {
        yamd_lazy_doc *with_math =
            lazy_text(&doc, "before\n\n[TOC]\n\nafter\n", 400.0, viewport);
        YAMD_CHECK(with_math != NULL);
        if (with_math) {
            YAMD_CHECK_INT(yamd_lazy_block_count(with_math), 3);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 0) != NULL);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 1) != NULL);
            YAMD_CHECK_INT(yamd_lazy_block_measured(with_math, 1), 1);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 2) != NULL);
            estimate = yamd_lazy_block_height(with_math, 1);
            YAMD_CHECK(estimate > 0.0);
            YAMD_CHECK_INT(yamd_lazy_scroll(with_math, 10.0), 0);
            YAMD_CHECK_NEAR(yamd_lazy_block_height(with_math, 1), estimate, 0.001);
            yamd_lazy_free(with_math);
        }
        yamd_md_free(doc);
    }
    free(markdown);
}

/* TC-LAY-010: scrolling does not move what is on screen, and the index ends up
 * being the column.
 *
 * Three things are checked. First the two invariants: I7, the total is the sum
 * of the heights with the measured ones replacing the estimates (asserted as a
 * pair of bounds, so a total built from estimates alone or from a full layout
 * fails); and I4, every block in view has a box and consecutive boxes are
 * contiguous - each box's y is the index's top for it, and the next block's top
 * is this box plus its two margins.
 *
 * Then the anchoring: jumping from the top of the document to 3000 points lands
 * the viewport in a region where the blocks just above it have never been
 * measured. Measuring them adds 12 points each to everything below, which would
 * push the screen down by that much. The viewport moves with them, so the block
 * at the top of the screen keeps its on-screen offset - that is the "内容不跳动"
 * of the case, and it is the one assertion an implementation without anchoring
 * cannot pass.
 *
 * Finally the sweep: scroll block by block to the end, and compare the index
 * with a full yamd_layout_document of the same markdown. Every top and the total
 * must agree, which is only true if the estimates were all replaced and the
 * prefix sums are the stacker's own arithmetic. */
static void case_layout_scroll_stable(void) {
    char *markdown = make_paragraphs(200);
    yamd_md_document *doc = NULL;
    yamd_lazy_doc *lazy;
    const double viewport = 300.0;
    int count, i;
    double total, sum, scroll;

    YAMD_CHECK(markdown != NULL);
    if (!markdown) return;
    lazy = lazy_text(&doc, markdown, 400.0, viewport);
    YAMD_CHECK(lazy != NULL);
    if (lazy) {
        count = yamd_lazy_block_count(lazy);
        YAMD_CHECK_INT(count, 200);
        total = yamd_lazy_total_height(lazy);

        /* I7: the total is the sum of the per-block heights, and it mixes the
         * two kinds - above 200 estimates, below 200 measurements. A total that
         * used one of them for everything falls outside these bounds. */
        sum = 0.0;
        for (i = 0; i < count; i++) sum += yamd_lazy_block_height(lazy, i);
        YAMD_CHECK_NEAR(sum, total, 0.001);
        YAMD_CHECK(total > (double)count * 25.6);
        YAMD_CHECK(total < (double)count * 37.6);

        /* I4: boxes where the index says, and no gaps between them. */
        YAMD_CHECK_INT(yamd_lazy_scroll(lazy, 1400.0), 0);
        scroll = yamd_lazy_scroll_y(lazy);
        YAMD_CHECK_INT(missing_in_view(lazy, scroll, scroll + viewport), 0);
        for (i = 0; i + 1 < count; i++) {
            const yamd_box *a = yamd_lazy_block_box(lazy, i);
            const yamd_box *b = yamd_lazy_block_box(lazy, i + 1);
            if (!a || !b) continue;
            YAMD_CHECK_NEAR(a->y, yamd_lazy_block_top(lazy, i), 0.001);
            YAMD_CHECK_NEAR(yamd_lazy_block_top(lazy, i + 1),
                            a->y + a->h + a->margin_bottom + b->margin_top, 0.001);
        }

        /* Anchoring. Back to the top first, so the region around 3000 is still
         * unmeasured and the jump really has something to correct. */
        YAMD_CHECK_INT(yamd_lazy_scroll(lazy, 0.0), 0);
        {
            const double target = 3000.0;
            int anchor = -1;
            for (i = 0; i < count; i++) {
                if (yamd_lazy_block_top(lazy, i) >= target) {
                    anchor = i;
                    break;
                }
            }
            YAMD_CHECK(anchor > 0);
            if (anchor > 0) {
                double before = yamd_lazy_block_top(lazy, anchor) - target;
                YAMD_CHECK_INT(yamd_lazy_block_measured(lazy, anchor), 0);
                YAMD_CHECK_INT(yamd_lazy_scroll(lazy, target), 0);
                /* The blocks between the measured region and the new viewport
                 * were measured by this update and sit above it, so the offset
                 * grew: an implementation without anchoring would leave the
                 * viewport where it was and the content would move up. */
                YAMD_CHECK(yamd_lazy_scroll_y(lazy) > target);
                YAMD_CHECK_INT(yamd_lazy_block_measured(lazy, anchor), 1);
                YAMD_CHECK_NEAR(yamd_lazy_block_top(lazy, anchor) - yamd_lazy_scroll_y(lazy),
                                before, 0.001);
            }
        }

        /* Continuous scrolling, block by block to the end: at every step the
         * visible blocks are laid out. */
        for (i = 0; i < count; i += 7) {
            YAMD_CHECK_INT(yamd_lazy_scroll(lazy, yamd_lazy_block_top(lazy, i)), 0);
            scroll = yamd_lazy_scroll_y(lazy);
            YAMD_CHECK_INT(missing_in_view(lazy, scroll, scroll + viewport), 0);
        }
        YAMD_CHECK_INT(yamd_lazy_scroll(lazy, 1e9), 0);

        /* The index is the column: same tops, same total. */
        {
            yamd_layout_options full_options;
            yamd_box *column;
            const yamd_box *block;
            int boxes = 0;

            yamd_layout_options_init(&full_options);
            full_options.width = 400.0;
            column = yamd_layout_document(doc, &full_options);
            block = column ? column->first_child : NULL;
            YAMD_CHECK(column != NULL);
            if (column) {
                for (i = 0; block; block = block->next, i++) {
                    YAMD_CHECK_NEAR(yamd_lazy_block_top(lazy, i), block->y, 0.001);
                    boxes++;
                }
                YAMD_CHECK_INT(boxes, count);
                YAMD_CHECK_NEAR(yamd_lazy_total_height(lazy), column->h, 0.001);
                yamd_box_free(column);
            }
        }
        yamd_lazy_free(lazy);
    }
    yamd_md_free(doc);
    free(markdown);
}

/* ---------- TC-LAY-003: faces and the font chain ---------- */

/* Builds the synthetic face and parses it back. The bytes are freed here: a
 * face owns a copy, which is the property the "load from memory" test covers
 * by keeping its buffer alive across a second query. */
static yamd_face *font_build_face(const char *family, const font_fixture_glyph *glyphs,
                                  int count, int bmp_only) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;

    if (font_fixture_build(family, glyphs, count, bmp_only, &bytes, &len) != 0) return NULL;
    if (yamd_face_load_memory(bytes, len, &face, &status) != 0) {
        yamd_test_note("load failed: %s", yamd_face_status_name(status));
        free(bytes);
        return NULL;
    }
    free(bytes);
    return face;
}

/* Draws a UTF-8 run into a coverage canvas, the way a renderer will: each
 * character goes to the first face that has it, its bitmap is placed at the pen
 * minus the bitmap's own origin, and the pen advances by the face's `hmtx`
 * width. `px_per_em` doubles as the font size, so one point is one pixel and the
 * numbers in the test read as pixels. */
static void font_draw_run(const yamd_font_chain *chain, const char *text, double px_per_em,
                          int pad, yamd_bitmap *canvas) {
    size_t len = strlen(text);
    size_t i = 0;
    double pen = 0.0;

    while (i < len) {
        size_t next = yamd_grapheme_next(text, len, i);
        uint32_t cp = 0;
        const yamd_face *face = NULL;
        uint32_t gid = 0;
        yamd_bitmap glyph;
        double ox = 0.0, oy = 0.0;

        if (next <= i) next = i + 1;
        if (yamd_utf8_decode(text, len, i, &cp) <= 0) {
            i = next;
            continue;
        }
        if (yamd_font_chain_lookup(chain, cp, &face, &gid) == 0) {
            if (yamd_raster_glyph(face, gid, px_per_em, pad, &glyph, &ox, &oy) == 0) {
                int at = (int)(pen - ox + 0.5);
                if (at < 0) at = 0;
                if (yamd_bitmap_blit_max(canvas, &glyph, at, (int)oy - glyph.height) != 0) {
                    yamd_test_note("glyph escapes the canvas at x=%d (pen %.1f, origin %.1f)", at,
                                   pen, ox);
                }
                yamd_bitmap_free(&glyph);
            }
        }
        pen += yamd_font_chain_advance(chain, cp, px_per_em);
        i = next;
    }
}

/* Renders the canvas as one string of '#' (full), '+' (partial) and '.' (empty),
 * with rows separated by '\n'. A snapshot compares this against a literal, so a
 * wrong pixel names its row and column instead of producing a diff of bytes. */
static void font_snapshot(const yamd_bitmap *canvas, char *out, size_t cap) {
    int row;
    size_t o = 0;
    for (row = 0; row < canvas->height && o + (size_t)canvas->width + 2 < cap; row++) {
        int col;
        for (col = 0; col < canvas->width && o + 2 < cap; col++) {
            unsigned v = yamd_bitmap_at(canvas, col, row);
            out[o++] = v == 0 ? '.' : (v == 255 ? '#' : '+');
        }
        out[o++] = '\n';
    }
    out[o] = 0;
}

/* A face built for the snapshot: every glyph is one em wide, so pens land on
 * whole pixels and neighbouring glyphs never overlap. */
static const font_fixture_glyph k_snapshot_glyphs[] = {
    {0, 1024, FONT_FIXTURE_EMPTY},
    {'S', 1024, FONT_FIXTURE_BOX},
    {'H', 1024, FONT_FIXTURE_HOLE},
    {'T', 1024, FONT_FIXTURE_TRIANGLE},
    {'R', 1024, FONT_FIXTURE_BOX_CCW},
};

static const font_fixture_glyph k_cjk_glyphs[] = {
    {0, 1024, FONT_FIXTURE_EMPTY},
    {0x4e2d, 1024, FONT_FIXTURE_BOX},
};

static const font_fixture_glyph k_emoji_glyphs[] = {
    {0, 1024, FONT_FIXTURE_EMPTY},
    {0x1f600, 1024, FONT_FIXTURE_BOX},
};

/* The expected pixels for "SH" at 16 pixels per em with two pixels of padding,
 * which is the snapshot TC-LAY-003 asks for.
 *
 * Read it as pixels, not as art: two 12-pixel squares, the second with a
 * 4-pixel counter. Every edge lands on a pixel boundary (128 and 896 font units
 * are 2 and 14 pixels), so every value is exactly 0 or 255 and there is no "+"
 * anywhere - a single grey pixel here would mean the rasterizer sampled the fill
 * at the wrong place. */
static const char k_snapshot_sh[] =
    "................................\n"
    "................................\n"
    "..############....############..\n"
    "..############....############..\n"
    "..############....############..\n"
    "..############....############..\n"
    "..############....####....####..\n"
    "..############....####....####..\n"
    "..############....####....####..\n"
    "..############....####....####..\n"
    "..############....############..\n"
    "..############....############..\n"
    "..############....############..\n"
    "..############....############..\n"
    "................................\n"
    "................................\n";

static void case_layout_font(void) {
    yamd_face *latin;
    yamd_path path;

    latin = font_build_face("YaMD Test Latin", font_fixture_latin_glyphs,
                            font_fixture_latin_count, 0);
    YAMD_CHECK(latin != NULL);
    if (latin) {
        YAMD_CHECK_INT(yamd_face_units_per_em(latin), 1024);
        YAMD_CHECK_INT(yamd_face_ascent(latin), 800);
        YAMD_CHECK_INT(yamd_face_descent(latin), 200);
        YAMD_CHECK_INT(yamd_face_line_gap(latin), 0);
        YAMD_CHECK_STR(yamd_face_family(latin), "YaMD Test Latin");
        YAMD_CHECK_INT(yamd_face_glyph_count(latin), font_fixture_latin_count);
        YAMD_CHECK(yamd_face_has_outlines(latin) != 0);

        /* Code point to glyph, through whichever cmap subtable the face offers:
         * this one has both, and the parser must prefer format 12 while still
         * agreeing with format 4 on the BMP. */
        YAMD_CHECK_INT(yamd_face_glyph(latin, 'A'), 1);
        YAMD_CHECK_INT(yamd_face_glyph(latin, 'D'), 4);
        YAMD_CHECK_INT(yamd_face_glyph(latin, 'Z'), 0);
        YAMD_CHECK_INT(yamd_face_glyph(latin, 0x1f600), 0);

        /* Advances come from hmtx, so a run's width is not a glyph count times
         * a constant: 'D' is half of 'A'. */
        YAMD_CHECK_INT(yamd_face_advance(latin, 1), 512);
        YAMD_CHECK_INT(yamd_face_advance(latin, 4), 256);
        YAMD_CHECK_INT(yamd_face_lsb(latin, 1), 128);

        YAMD_CHECK(yamd_face_family_is(latin, "yamd test latin"));
        YAMD_CHECK(yamd_face_family_is(latin, "YaMDTestLatin"));
        YAMD_CHECK_FALSE(yamd_face_family_is(latin, "YaMD Test CJK"));

        {
            double xmin = 0.0, ymin = 0.0, xmax = 0.0, ymax = 0.0;
            YAMD_CHECK_INT(yamd_face_glyph_bounds(latin, 1, &xmin, &ymin, &xmax, &ymax), 0);
            YAMD_CHECK_NEAR(xmin, 128.0, 0.001);
            YAMD_CHECK_NEAR(ymin, 128.0, 0.001);
            YAMD_CHECK_NEAR(xmax, 896.0, 0.001);
            YAMD_CHECK_NEAR(ymax, 896.0, 0.001);
        }

        /* The square is one contour of four on-curve points: a move and three
         * lines. The fourth edge is the closing segment, which the path does
         * not carry - a contour is implicitly closed, so emitting it would draw
         * that edge twice. */
        memset(&path, 0, sizeof(path));
        YAMD_CHECK_INT(yamd_face_outline(latin, 1, &path), 0);
        YAMD_CHECK_INT(path.count, 4);
        if (path.count == 4) {
            YAMD_CHECK_INT(path.items[0].op, YAMD_PATH_MOVE);
            YAMD_CHECK_NEAR(path.items[0].x1, 128.0, 0.001);
            YAMD_CHECK_NEAR(path.items[0].y1, 128.0, 0.001);
            YAMD_CHECK_INT(path.items[1].op, YAMD_PATH_LINE);
            YAMD_CHECK_NEAR(path.items[1].x1, 896.0, 0.001);
            YAMD_CHECK_NEAR(path.items[1].y1, 128.0, 0.001);
            YAMD_CHECK_NEAR(path.items[3].x1, 128.0, 0.001);
            YAMD_CHECK_NEAR(path.items[3].y1, 896.0, 0.001);
        }
        yamd_path_free(&path);

        /* Two contours, and the inner one runs the other way - that is what
         * makes the middle a hole and not a second layer of ink. */
        memset(&path, 0, sizeof(path));
        YAMD_CHECK_INT(yamd_face_outline(latin, 2, &path), 0);
        YAMD_CHECK_INT(path.count, 8);
        if (path.count == 8) {
            YAMD_CHECK_INT(path.items[4].op, YAMD_PATH_MOVE);
            YAMD_CHECK_NEAR(path.items[4].x1, 384.0, 0.001);
            YAMD_CHECK_NEAR(path.items[5].y1, 640.0, 0.001);
        }
        yamd_path_free(&path);

        /* A glyph with no outline is reported as "nothing to draw", not as an
         * empty path that a renderer would have to special-case. */
        memset(&path, 0, sizeof(path));
        YAMD_CHECK_INT(yamd_face_outline(latin, 0, &path), 1);
        YAMD_CHECK_INT(path.count, 0);
        yamd_path_free(&path);
    }

    {
        yamd_face *snapshot = font_build_face("YaMD Test Snapshot", k_snapshot_glyphs,
                                              (int)(sizeof k_snapshot_glyphs /
                                                    sizeof k_snapshot_glyphs[0]),
                                              0);
        yamd_face *cjk = font_build_face("YaMD Test CJK", k_cjk_glyphs,
                                         (int)(sizeof k_cjk_glyphs / sizeof k_cjk_glyphs[0]), 0);
        yamd_face *emoji = font_build_face("YaMD Test Emoji", k_emoji_glyphs,
                                           (int)(sizeof k_emoji_glyphs /
                                                 sizeof k_emoji_glyphs[0]),
                                           0);
        yamd_face *emoji_bmp = font_build_face("YaMD Test Emoji BMP", k_emoji_glyphs,
                                               (int)(sizeof k_emoji_glyphs /
                                                     sizeof k_emoji_glyphs[0]),
                                               1);
        yamd_font_chain *chain = yamd_font_chain_new();

        YAMD_CHECK(snapshot != NULL);
        YAMD_CHECK(cjk != NULL);
        YAMD_CHECK(emoji != NULL);
        YAMD_CHECK(emoji_bmp != NULL);
        YAMD_CHECK(chain != NULL);

        if (chain && latin && cjk && emoji) {
            const yamd_face *found = NULL;
            uint32_t gid = 0;

            YAMD_CHECK_INT(yamd_font_chain_add(chain, latin), 0);
            YAMD_CHECK_INT(yamd_font_chain_add(chain, cjk), 0);
            YAMD_CHECK_INT(yamd_font_chain_add(chain, emoji), 0);
            YAMD_CHECK_INT(yamd_font_chain_count(chain), 3);
            YAMD_CHECK(yamd_font_chain_family(chain, "yamd test cjk") == cjk);

            /* One line, three scripts, three faces: the Latin 'A' is 8 points
             * wide, the CJK square 16, the emoji 16 - the widths come from three
             * different `hmtx` tables, which is what "no reference metric" means
             * in practice. */
            YAMD_CHECK_INT(yamd_font_chain_lookup(chain, 'A', &found, &gid), 0);
            YAMD_CHECK(found == latin);
            YAMD_CHECK_INT(gid, 1);
            YAMD_CHECK_INT(yamd_font_chain_lookup(chain, 0x4e2d, &found, &gid), 0);
            YAMD_CHECK(found == cjk);
            YAMD_CHECK_INT(yamd_font_chain_lookup(chain, 0x1f600, &found, &gid), 0);
            YAMD_CHECK(found == emoji);

            YAMD_CHECK_NEAR(yamd_font_chain_advance(chain, 'A', 16.0), 8.0, 0.001);
            YAMD_CHECK_NEAR(yamd_font_chain_advance(chain, 'D', 16.0), 4.0, 0.001);
            YAMD_CHECK_NEAR(yamd_font_chain_advance(chain, 0x4e2d, 16.0), 16.0, 0.001);
            YAMD_CHECK_NEAR(yamd_font_chain_advance(chain, 0x1f600, 16.0), 16.0, 0.001);
            YAMD_CHECK_NEAR(yamd_font_chain_advance_utf8(chain, "A\xe4\xb8\xad", 4, 16.0), 24.0,
                            0.001);
            YAMD_CHECK_INT(yamd_font_chain_misses(chain), 0);

            /* Nothing covers it: the miss is counted, and the character still
             * takes the primary face's .notdef width instead of collapsing. */
            YAMD_CHECK_INT(yamd_font_chain_lookup(chain, 0x2603, &found, &gid), 1);
            YAMD_CHECK(found == NULL);
            YAMD_CHECK_INT(yamd_font_chain_misses(chain), 1);
            YAMD_CHECK_NEAR(yamd_font_chain_advance(chain, 0x2603, 16.0), 8.0, 0.001);
            YAMD_CHECK_INT(yamd_font_chain_misses(chain), 2);
        }
        if (chain && latin && cjk) {
            yamd_font_chain *partial = yamd_font_chain_new();
            YAMD_CHECK(partial != NULL);
            if (partial) {
                YAMD_CHECK_INT(yamd_font_chain_add(partial, latin), 0);
                YAMD_CHECK_INT(yamd_font_chain_add(partial, cjk), 0);
                /* Without the emoji face the same line has a hole, and the count
                 * says so. A format 4 cmap cannot even name the code point, so a
                 * face that only offers one behaves the same way - which is why
                 * the parser prefers format 12 when a face has both. */
                YAMD_CHECK_INT(yamd_font_chain_lookup(partial, 0x1f600, NULL, NULL), 1);
                YAMD_CHECK_INT(yamd_font_chain_misses(partial), 1);
                yamd_font_chain_free(partial);
            }
        }
        if (emoji_bmp) {
            YAMD_CHECK_INT(yamd_face_glyph(emoji_bmp, 0x1f600), 0);
            YAMD_CHECK_INT(yamd_face_glyph(emoji, 0x1f600), 1);
            YAMD_CHECK_INT(yamd_face_glyph(emoji_bmp, 0x2e), 0);
        }

        if (snapshot) {
            yamd_bitmap box;

            /* One square at 16 pixels per em, two pixels of padding: the box is
             * 12 pixels wide because 896 - 128 font units is 12 pixels, and the
             * padding puts the origin on the bitmap's left edge. */
            memset(&box, 0, sizeof(box));
            {
                double ox = -1.0, oy = -1.0;
                YAMD_CHECK_INT(yamd_raster_glyph(snapshot, 1, 16.0, 2, &box, &ox, &oy), 0);
                YAMD_CHECK_INT(box.width, 16);
                YAMD_CHECK_INT(box.height, 16);
                YAMD_CHECK_NEAR(ox, 0.0, 0.001);
                YAMD_CHECK_NEAR(oy, 16.0, 0.001);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 0, 0), 0);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 1, 1), 0);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 2, 2), 255);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 13, 13), 255);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 14, 14), 0);
                YAMD_CHECK_INT(yamd_bitmap_at(&box, 15, 15), 0);
            }
            yamd_bitmap_free(&box);

            /* The counter is ink-free, and it is ink-free because of the winding
             * direction, not because a second shape was subtracted: the fill
             * rule is the whole mechanism. */
            YAMD_CHECK_INT(yamd_raster_glyph(snapshot, 2, 16.0, 2, &box, NULL, NULL), 0);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 7, 7), 0);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 6, 6), 0);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 5, 5), 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 10, 10), 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 9, 9), 0);
            yamd_bitmap_free(&box);

            /* Wound the other way, filled the same: the rule is nonzero
             * winding, not "clockwise". A renderer that assumed a direction
             * would draw this glyph as nothing at all. */
            YAMD_CHECK_INT(yamd_raster_glyph(snapshot, 4, 16.0, 2, &box, NULL, NULL), 0);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 7, 7), 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 2, 2), 255);
            yamd_bitmap_free(&box);

            /* A diagonal edge is where coverage stops being 0 or 255. No
             * padding here, so the bitmap is exactly the 12x12 bounding box and
             * the rows can be counted. */
            YAMD_CHECK_INT(yamd_raster_glyph(snapshot, 3, 16.0, 0, &box, NULL, NULL), 0);
            YAMD_CHECK_INT(box.width, 12);
            YAMD_CHECK_INT(box.height, 12);
            /* The bottom row's corners are where the two slanted edges meet the
             * base, so they are partially covered; the pixels between are not. */
            YAMD_CHECK(yamd_bitmap_at(&box, 0, 11) > 0);
            YAMD_CHECK(yamd_bitmap_at(&box, 0, 11) < 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 1, 11), 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 10, 11), 255);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 0, 0), 0);
            YAMD_CHECK_INT(yamd_bitmap_at(&box, 11, 0), 0);
            YAMD_CHECK(yamd_bitmap_at(&box, 6, 0) > 0);
            YAMD_CHECK(yamd_bitmap_at(&box, 6, 0) < 255);
            {
                unsigned top = 0;
                unsigned bottom = 0;
                int i;
                for (i = 0; i < box.width; i++) {
                    top += yamd_bitmap_at(&box, i, 0);
                    bottom += yamd_bitmap_at(&box, i, 11);
                }
                /* A triangle is narrow at the top: this is the assertion that
                 * the rasterizer varies along y at all. */
                YAMD_CHECK(top > 0);
                YAMD_CHECK(top * 4 < bottom);
            }
            yamd_bitmap_free(&box);
        }

        if (snapshot) {
            yamd_font_chain *pixels = yamd_font_chain_new();
            yamd_bitmap canvas;
            char *text = (char *)malloc(32u * 17u);

            YAMD_CHECK(pixels != NULL);
            YAMD_CHECK(text != NULL);
            YAMD_CHECK_INT(yamd_font_chain_add(pixels, snapshot), 0);
            memset(&canvas, 0, sizeof(canvas));
            canvas.width = 32;
            canvas.height = 16;
            canvas.pixels = (unsigned char *)calloc(32u * 16u, 1);
            YAMD_CHECK(canvas.pixels != NULL);
            if (canvas.pixels && text) {
                font_draw_run(pixels, "SH", 16.0, 2, &canvas);
                font_snapshot(&canvas, text, 32u * 17u);
                YAMD_CHECK_STR(text, k_snapshot_sh);
            }
            yamd_bitmap_free(&canvas);
            yamd_font_chain_free(pixels);
            free(text);
        }

        /* The same three characters, measured twice: once with the fixture face
         * and once with the reference metric. The face says one em each, the
         * reference says half - so a layout that ignored its chain would report
         * 24 points for text that is 48 wide on screen. */
        if (latin && snapshot) {
            yamd_font_chain *measured = yamd_font_chain_new();
            yamd_md_options md_options;
            yamd_layout_options options;
            yamd_md_document *doc;
            yamd_box *column;

            yamd_md_options_typora(&md_options);
            doc = yamd_md_parse("SSS", 3, &md_options);
            yamd_layout_options_init(&options);
            YAMD_CHECK(measured != NULL);
            YAMD_CHECK(doc != NULL);
            if (measured && doc) {
                const yamd_box *para;
                const yamd_box *line;

                YAMD_CHECK_INT(yamd_font_chain_add(measured, snapshot), 0);

                /* Reference metric first: 0.5 em per ASCII character. */
                column = yamd_layout_document(doc, &options);
                para = nth_child(column, 0);
                line = nth_child(para, 0);
                YAMD_CHECK(line != NULL);
                if (line) {
                    YAMD_CHECK_NEAR(line->w, 24.0, 0.001);
                    YAMD_CHECK_NEAR(line->baseline, 17.6, 0.001);
                }
                yamd_box_free(column);

                /* Now the face's own advances and its own ascent: 1024 and 800
                 * units out of 1024 per em, at 16 points. The baseline moves from
                 * 17.6 to (25.6 - 15.625) / 2 + 12.5, because the fixture's
                 * descent is 200 units and not the reference 0.2 em. */
                options.fonts = measured;
                column = yamd_layout_document(doc, &options);
                para = nth_child(column, 0);
                line = nth_child(para, 0);
                YAMD_CHECK(line != NULL);
                if (line) {
                    YAMD_CHECK_NEAR(line->w, 48.0, 0.001);
                    YAMD_CHECK_NEAR(line->baseline, 17.4875, 0.001);
                }
                YAMD_CHECK_INT(yamd_font_chain_misses(measured), 0);
                yamd_box_free(column);
                options.fonts = NULL;
                yamd_md_free(doc);
            }
            yamd_font_chain_free(measured);
        }

        yamd_font_chain_free(chain);
        yamd_face_free(latin);
        yamd_face_free(snapshot);
        yamd_face_free(cjk);
        yamd_face_free(emoji);
        yamd_face_free(emoji_bmp);
    }
}

/* ---- TC-LAY-008: an image is a box before its pixels exist ---- */

/* Stands in for the editor's image cache. `decode_first` is the whole point: one
 * mode answers from the file header alone, the other decodes the pixels and then
 * answers. Both must give the same size, because the layout runs once when the
 * document opens and again after images arrive, and a size that changed between
 * the two would move every block below the picture. */
typedef struct layout_image_source {
    const unsigned char *bytes;
    size_t len;
    int decode_first;
    int calls;
    int decodes;
} layout_image_source;

static int layout_image_lookup(void *ctx, const char *src, size_t len, double *w, double *h) {
    layout_image_source *source = (layout_image_source *)ctx;
    yamd_png_info info;

    (void)src;
    (void)len;
    source->calls++;
    if (source->decode_first) {
        yamd_image *pixels = yamd_png_decode(source->bytes, source->len, NULL);
        if (!pixels) return 0;
        source->decodes++;
        yamd_image_free(pixels);
    }
    if (yamd_png_probe(source->bytes, source->len, &info) != YAMD_PNG_OK) return 0;
    *w = (double)info.width;
    *h = (double)info.height;
    return 1;
}

static const yamd_box *find_first(const yamd_box *box, yamd_box_type type) {
    const yamd_box *child;
    const yamd_box *found;

    if (!box) return NULL;
    if (box->type == type) return box;
    for (child = box->first_child; child; child = child->next) {
        found = find_first(child, type);
        if (found) return found;
    }
    return NULL;
}

static void case_layout_image(void) {
    /* FR-MD-008 */
    /* The byte counts come from `sizeof`, never from counting characters by
     * hand: two of these were one and three bytes too long, which a normal run
     * reads from the next literal and ASan calls what it is. */
    static const char k_doc_plain[] = "![a](pic.png)\n\nAfter\n";
    static const char k_doc_wide[] = "![w](wide.png)\n";
    static const char k_doc_inline[] = "A![a](pic.png)B\n";

    /* 30 x 20 RGBA: taller than a 25.6-point line, so the row has to grow. The
     * pixels are all the same value because this case is about the box; what the
     * pixels are is TC-IMG's business. */
    unsigned char pixels[30 * 20 * 4];
    size_t filtered_len = 0;
    unsigned char *filtered;
    size_t png_len = 0;
    unsigned char *png;
    size_t wide_len = 0;
    unsigned char *wide;
    yamd_md_options md_options;

    memset(pixels, 0x80, sizeof pixels);
    filtered = png_fixture_filter(pixels, 30 * 4, 20, 4, NULL, &filtered_len);
    YAMD_CHECK(filtered != NULL);
    if (!filtered) return;
    png = png_fixture_build(30, 20, 8, 6, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                            PNG_FIXTURE_ZIP_STORED, &png_len);
    free(filtered);
    /* 800 x 400 with no pixels at all: the header alone is enough to lay it out,
     * which is the state every image is in when the document is first opened. */
    wide = png_fixture_header_only(800, 400, 8, 6, &wide_len);
    YAMD_CHECK(png != NULL);
    YAMD_CHECK(wide != NULL);
    if (!png || !wide) {
        free(png);
        free(wide);
        return;
    }

    yamd_md_options_typora(&md_options);

    /* A picture on its own line: the row is as tall as the picture plus the
     * descent the text would have had, and the paragraph under it starts below
     * that row, not below a text line. */
    {
        yamd_md_document *doc = yamd_md_parse(k_doc_plain, sizeof k_doc_plain - 1, &md_options);
        yamd_layout_options options;
        layout_image_source source;
        yamd_box *column;
        const yamd_box *block;
        const yamd_box *line;
        const yamd_box *pic;
        const yamd_box *para;

        YAMD_CHECK(doc != NULL);
        if (!doc) goto cleanup;
        yamd_layout_options_init(&options);
        source.bytes = png;
        source.len = png_len;
        source.decode_first = 0;
        source.calls = 0;
        source.decodes = 0;
        options.image_size = layout_image_lookup;
        options.image_ctx = &source;
        column = yamd_layout_document(doc, &options);
        YAMD_CHECK(column != NULL);
        YAMD_CHECK(source.calls > 0);
        if (column) {
            block = nth_child(column, 0);
            YAMD_CHECK(block != NULL);
            line = block ? nth_child(block, 0) : NULL;
            pic = find_first(block, YAMD_BOX_IMAGE);
            para = nth_child(column, 1);
            YAMD_CHECK(line != NULL);
            YAMD_CHECK(pic != NULL);
            YAMD_CHECK(para != NULL);
            if (line && pic) {
                /* 20 tall on a 12.8 ascent: the baseline rises to 20, and the
                 * 8 points below it are kept, so the row is 28 and not 25.6. */
                YAMD_CHECK_NEAR(line->h, 28.0, 0.001);
                YAMD_CHECK_NEAR(line->baseline, 20.0, 0.001);
                YAMD_CHECK_NEAR(pic->w, 30.0, 0.001);
                YAMD_CHECK_NEAR(pic->h, 20.0, 0.001);
                YAMD_CHECK_NEAR(pic->x, 0.0, 0.001);
                YAMD_CHECK_NEAR(pic->y, 0.0, 0.001);
                YAMD_CHECK_STR(pic->text, "pic.png");
                YAMD_CHECK_INT(pic->type, YAMD_BOX_IMAGE);
            }
            if (para) {
                /* 28 for the picture row plus the paragraph's 12 above it. A row
                 * that stayed at 25.6 would put it at 37.6. */
                YAMD_CHECK_NEAR(para->y, 40.0, 0.001);
            }
            yamd_box_free(column);
        }
        yamd_md_free(doc);
    }

    /* The same document laid out twice: once from the header only, once after
     * decoding the pixels. Byte-identical trees, because a reader must not see
     * the page move when a picture finishes loading. */
    {
        yamd_md_document *a = yamd_md_parse(k_doc_plain, sizeof k_doc_plain - 1, &md_options);
        yamd_md_document *b = yamd_md_parse(k_doc_plain, sizeof k_doc_plain - 1, &md_options);
        yamd_layout_options options;
        layout_image_source cold, warm;
        yamd_box *before = NULL, *after = NULL;
        char *cold_text = NULL, *warm_text = NULL;

        YAMD_CHECK(a != NULL);
        YAMD_CHECK(b != NULL);
        if (a && b) {
            yamd_layout_options_init(&options);
            options.image_size = layout_image_lookup;

            cold.bytes = png;
            cold.len = png_len;
            cold.decode_first = 0;
            cold.calls = 0;
            cold.decodes = 0;
            options.image_ctx = &cold;
            before = yamd_layout_document(a, &options);

            warm.bytes = png;
            warm.len = png_len;
            warm.decode_first = 1;
            warm.calls = 0;
            warm.decodes = 0;
            options.image_ctx = &warm;
            after = yamd_layout_document(b, &options);

            YAMD_CHECK(cold.decodes == 0);
            YAMD_CHECK(warm.decodes > 0);
            YAMD_CHECK(before != NULL);
            YAMD_CHECK(after != NULL);
            if (before && after) {
                cold_text = yamd_box_snapshot(before);
                warm_text = yamd_box_snapshot(after);
                /* The tree is compared whole, not field by field: a size that
                 * survives only in `w` and not in the row height would pass the
                 * narrow check and still move the page. */
                YAMD_CHECK(cold_text != NULL);
                YAMD_CHECK(warm_text != NULL);
                if (cold_text && warm_text) YAMD_CHECK_STR(warm_text, cold_text);
            }
            yamd_box_free(before);
            yamd_box_free(after);
            free(cold_text);
            free(warm_text);
            yamd_md_free(a);
            yamd_md_free(b);
        }
    }

    /* An image wider than the column is scaled to fit, keeping its shape: 800 x
     * 400 in 640 points becomes 640 x 320. A layout that clipped instead would
     * report 800 wide and 400 tall, and every block under it would sit 80 points
     * too low. */
    {
        yamd_md_document *doc = yamd_md_parse(k_doc_wide, sizeof k_doc_wide - 1, &md_options);
        yamd_layout_options options;
        layout_image_source source;
        yamd_box *column;
        const yamd_box *pic;

        YAMD_CHECK(doc != NULL);
        if (doc) {
            yamd_layout_options_init(&options);
            source.bytes = wide;
            source.len = wide_len;
            source.decode_first = 0;
            source.calls = 0;
            source.decodes = 0;
            options.image_size = layout_image_lookup;
            options.image_ctx = &source;
            column = yamd_layout_document(doc, &options);
            YAMD_CHECK(column != NULL);
            if (column) {
                pic = find_first(column, YAMD_BOX_IMAGE);
                YAMD_CHECK(pic != NULL);
                if (pic) {
                    YAMD_CHECK_NEAR(pic->w, 640.0, 0.001);
                    YAMD_CHECK_NEAR(pic->h, 320.0, 0.001);
                }
                yamd_box_free(column);
            }
            yamd_md_free(doc);
        }
    }

    /* A picture in the middle of a line keeps its neighbours' advances: text,
     * picture, text, each where the one before it ended. */
    {
        yamd_md_document *doc = yamd_md_parse(k_doc_inline, sizeof k_doc_inline - 1, &md_options);
        yamd_layout_options options;
        layout_image_source source;
        yamd_box *column;
        const yamd_box *line;
        const yamd_box *first;
        const yamd_box *second;
        const yamd_box *third;

        YAMD_CHECK(doc != NULL);
        if (doc) {
            yamd_layout_options_init(&options);
            source.bytes = png;
            source.len = png_len;
            source.decode_first = 0;
            source.calls = 0;
            source.decodes = 0;
            options.image_size = layout_image_lookup;
            options.image_ctx = &source;
            column = yamd_layout_document(doc, &options);
            YAMD_CHECK(column != NULL);
            if (column) {
                line = nth_child(nth_child(column, 0), 0);
                first = line ? nth_child(line, 0) : NULL;
                second = line ? nth_child(line, 1) : NULL;
                third = line ? nth_child(line, 2) : NULL;
                YAMD_CHECK(first != NULL);
                YAMD_CHECK(second != NULL);
                YAMD_CHECK(third != NULL);
                if (first && second && third) {
                    /* The reference metric gives 'A' and 'B' half an em each. */
                    YAMD_CHECK_NEAR(first->x, 0.0, 0.001);
                    YAMD_CHECK_NEAR(first->w, 8.0, 0.001);
                    YAMD_CHECK_NEAR(second->x, 8.0, 0.001);
                    YAMD_CHECK_NEAR(second->w, 30.0, 0.001);
                    YAMD_CHECK_NEAR(third->x, 38.0, 0.001);
                    YAMD_CHECK_INT(second->type, YAMD_BOX_IMAGE);
                    /* The picture's bottom sits on the raised baseline, and the
                     * text sits on the same one. */
                    YAMD_CHECK_NEAR(line->baseline, 20.0, 0.001);
                    YAMD_CHECK_NEAR(second->y, 0.0, 0.001);
                    YAMD_CHECK_NEAR(first->y, 7.2, 0.001);
                }
                yamd_box_free(column);
            }
            yamd_md_free(doc);
        }
    }

cleanup:
    free(png);
    free(wide);
}

/* TC-LAY-011: the theme is a colour table, and it never reaches the layout.
 *
 * The acceptance is "the text and background colours change, the layout does
 * not". Both halves have to be checked, and the second is the one that is easy
 * to fake: a layout that never hears about the theme cannot change - so what is
 * worth asserting is the shape that keeps it that way (the box tree carries
 * roles, not colours) and the resolver, which must give a different colour for
 * the same box under the two themes.
 *
 * The colour table is checked as a table: every token opaque, no token equal to
 * its own dark counterpart (that is a forgotten dark value), the four inks of
 * one theme pairwise distinct, and body text at or above the 4.5:1 WCAG AA
 * ratio against the page in both themes. Those four checks catch the mistakes a
 * theme actually has: a missing entry, a copy-paste, and an unreadable pair.
 */
static int rgba_same(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

typedef struct theme_walk {
    const yamd_theme *light;
    const yamd_theme *dark;
    int runs;
    int runs_differ;
    int roles[YAMD_BOX_ROLE_RULE + 1];
} theme_walk;

static void theme_walk_box(theme_walk *walk, const yamd_box *box, yamd_theme_place place) {
    yamd_theme_place inner;
    const yamd_box *child;

    if (!box) return;
    inner = yamd_theme_place_child(place, box);
    if (box->role > YAMD_BOX_ROLE_NONE && box->role <= YAMD_BOX_ROLE_RULE) {
        walk->roles[box->role]++;
    }
    if (box->type == YAMD_BOX_RUN) {
        yamd_rgba fg_light = yamd_theme_foreground(walk->light, box, inner);
        yamd_rgba fg_dark = yamd_theme_foreground(walk->dark, box, inner);
        walk->runs++;
        if (!rgba_same(fg_light, fg_dark)) walk->runs_differ++;
    }
    for (child = box->first_child; child; child = child->next) {
        theme_walk_box(walk, child, inner);
    }
}

static void case_layout_theme(void) {
    static const char k_doc[] = "# Title\n"
                                "\n"
                                "Text with `code`, [a link](https://example.com) and ==marked==.\n"
                                "\n"
                                "> quoted\n"
                                "\n"
                                "- item\n"
                                "\n"
                                "```\n"
                                "x = 1\n"
                                "```\n"
                                "\n"
                                "| a | b |\n"
                                "| - | - |\n"
                                "| 1 | 2 |\n"
                                "\n"
                                "---\n"
                                "\n"
                                "last\n";
    static const yamd_theme_token k_inks[4] = {YAMD_THEME_TEXT, YAMD_THEME_HEADING,
                                               YAMD_THEME_LINK, YAMD_THEME_TEXT_MUTED};
    static const yamd_theme_token k_pairs[5][2] = {
        {YAMD_THEME_TEXT, YAMD_THEME_BACKGROUND},
        {YAMD_THEME_HEADING, YAMD_THEME_BACKGROUND},
        {YAMD_THEME_TEXT_MUTED, YAMD_THEME_BACKGROUND},
        {YAMD_THEME_LINK, YAMD_THEME_BACKGROUND},
        {YAMD_THEME_CODE_TEXT, YAMD_THEME_CODE_BACKGROUND}};
    yamd_theme light, dark;
    yamd_theme *themes[2];
    yamd_layout_options options;
    yamd_md_options md_options;
    yamd_md_document *doc;
    yamd_box *first, *second;
    yamd_box probe;
    yamd_rgba black = {0, 0, 0, 255};
    yamd_rgba white = {255, 255, 255, 255};
    yamd_rgba grey = {118, 118, 118, 255};
    theme_walk walk;
    int t, i, j, role;

    yamd_theme_init(&light, YAMD_THEME_LIGHT);
    yamd_theme_init(&dark, YAMD_THEME_DARK);
    themes[0] = &light;
    themes[1] = &dark;
    YAMD_CHECK_INT(light.kind, YAMD_THEME_LIGHT);
    YAMD_CHECK_INT(dark.kind, YAMD_THEME_DARK);

    /* Every token has a name the renderer can ask for - a token the drawing
     * code needs and the table does not name would fall through to the text
     * colour and look "almost right". */
    for (i = 0; i < YAMD_THEME_TOKEN_COUNT; i++) {
        const char *name = yamd_theme_token_name((yamd_theme_token)i);
        YAMD_CHECK(name != NULL);
        if (name) YAMD_CHECK(strcmp(name, "?") != 0);
        if (name) YAMD_CHECK(name[0] != '\0');
    }

    /* Opaque everywhere, and different in the pair: a token that is the same in
     * both tables is a dark value somebody forgot to write, and an alpha of 0
     * would paint nothing at all rather than fail. */
    for (i = 0; i < YAMD_THEME_TOKEN_COUNT; i++) {
        YAMD_CHECK_INT(light.token[i].a, 255);
        YAMD_CHECK_INT(dark.token[i].a, 255);
        YAMD_CHECK(!rgba_same(light.token[i], dark.token[i]));
    }

    /* Within one theme the four inks are distinct. CODE_TEXT equals TEXT on
     * purpose (code is body text in a monospace face), and the three rules
     * share one grey on purpose (they meet on the same boundary) - so the check
     * is on the inks that carry meaning, not on all fourteen. */
    for (t = 0; t < 2; t++) {
        for (i = 0; i < 4; i++) {
            for (j = i + 1; j < 4; j++) {
                YAMD_CHECK(!rgba_same(yamd_theme_color(themes[t], k_inks[i]),
                                      yamd_theme_color(themes[t], k_inks[j])));
            }
        }
    }

    /* The contrast arithmetic itself, pinned on the two values that are facts
     * rather than taste: black on white is 21:1, and #767676 on white is just
     * over the 4.5 AA line - a function that returned a constant large number
     * would pass every theme check below but fail these. */
    YAMD_CHECK_NEAR(yamd_theme_contrast(black, white), 21.0, 0.01);
    YAMD_CHECK(yamd_theme_contrast(grey, white) > 4.5);
    YAMD_CHECK(yamd_theme_contrast(grey, white) < 4.6);
    YAMD_CHECK_NEAR(yamd_theme_contrast(white, black), 21.0, 0.01);

    for (t = 0; t < 2; t++) {
        for (i = 0; i < 5; i++) {
            double ratio = yamd_theme_contrast(yamd_theme_color(themes[t], k_pairs[i][0]),
                                               yamd_theme_color(themes[t], k_pairs[i][1]));
            YAMD_CHECK(ratio >= 4.5);
        }
    }

    /* The resolver: one box at a time, the colour a renderer would get. */
    memset(&probe, 0, sizeof probe);
    probe.type = YAMD_BOX_RUN;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_TEXT)));
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&dark, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&dark, YAMD_THEME_TEXT)));
    YAMD_CHECK(!rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                          yamd_theme_foreground(&dark, &probe, YAMD_PLACE_BODY)));
    YAMD_CHECK_INT(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY).a, 0);

    probe.style = YAMD_FONT_MONO;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_CODE_TEXT)));
    YAMD_CHECK(rgba_same(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_INLINE_CODE_BACKGROUND)));
    /* Inline code inside a code block is not inline code: the block already
     * paints the surface, and a second tint would show as a band. */
    YAMD_CHECK_INT(yamd_theme_background(&light, &probe, YAMD_PLACE_CODE).a, 0);

    probe.style = YAMD_FONT_LINK;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_LINK)));
    YAMD_CHECK(!rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                          yamd_theme_color(&light, YAMD_THEME_TEXT)));

    probe.style = YAMD_FONT_HIGHLIGHT;
    YAMD_CHECK(rgba_same(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_HIGHLIGHT_BACKGROUND)));
    /* Highlight wins over the inline-code tint: the reader marked the word. */
    probe.style = YAMD_FONT_HIGHLIGHT | YAMD_FONT_MONO;
    YAMD_CHECK(rgba_same(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_HIGHLIGHT_BACKGROUND)));

    memset(&probe, 0, sizeof probe);
    probe.type = YAMD_BOX_BLOCK;
    probe.role = YAMD_BOX_ROLE_CODE;
    YAMD_CHECK(rgba_same(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_CODE_BACKGROUND)));
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_BODY, &probe), YAMD_PLACE_CODE);
    probe.role = YAMD_BOX_ROLE_QUOTE;
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_BODY, &probe), YAMD_PLACE_QUOTE);
    probe.role = YAMD_BOX_ROLE_TABLE;
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_BODY, &probe), YAMD_PLACE_TABLE);
    probe.role = YAMD_BOX_ROLE_TABLE_CELL;
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_TABLE, &probe), YAMD_PLACE_TABLE);
    probe.role = YAMD_BOX_ROLE_PARAGRAPH;
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_QUOTE, &probe), YAMD_PLACE_QUOTE);
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_BODY, &probe), YAMD_PLACE_BODY);
    YAMD_CHECK_INT(yamd_theme_place_child(YAMD_PLACE_QUOTE, NULL), YAMD_PLACE_QUOTE);

    /* Quote ink is muted, but a heading inside a quote keeps the heading ink:
     * the order of the resolver's rules is part of the policy, and swapping two
     * of them would leave a heading grey for no reason. */
    memset(&probe, 0, sizeof probe);
    probe.type = YAMD_BOX_BLOCK;
    probe.role = YAMD_BOX_ROLE_PARAGRAPH;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_QUOTE),
                         yamd_theme_color(&light, YAMD_THEME_TEXT_MUTED)));
    probe.role = YAMD_BOX_ROLE_HEADING;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_QUOTE),
                         yamd_theme_color(&light, YAMD_THEME_HEADING)));

    memset(&probe, 0, sizeof probe);
    probe.type = YAMD_BOX_RULE;
    probe.role = YAMD_BOX_ROLE_RULE;
    YAMD_CHECK(rgba_same(yamd_theme_foreground(&light, &probe, YAMD_PLACE_BODY),
                         yamd_theme_color(&light, YAMD_THEME_RULE)));
    YAMD_CHECK_INT(yamd_theme_background(&light, &probe, YAMD_PLACE_BODY).a, 0);

    /* Missing input is answered, not dereferenced: a renderer on a hot path
     * prefers a wrong colour to a crash, and a NULL theme is what an
     * uninitialised editor holds before the theme is read from settings. */
    YAMD_CHECK_INT(yamd_theme_color(NULL, YAMD_THEME_TEXT).a, 0);
    YAMD_CHECK_INT(yamd_theme_color(&light, (yamd_theme_token)99).a, 0);
    YAMD_CHECK_INT(yamd_theme_color(&light, YAMD_THEME_TOKEN_COUNT).a, 0);
    YAMD_CHECK_INT(yamd_theme_foreground(NULL, &probe, YAMD_PLACE_BODY).a, 0);
    YAMD_CHECK_INT(yamd_theme_background(NULL, &probe, YAMD_PLACE_BODY).a, 0);
    YAMD_CHECK_INT(yamd_theme_background(&light, NULL, YAMD_PLACE_BODY).a, 0);

    /* The layout ignores the theme by construction - the options have no theme
     * field. This pair of snapshots guards that shape: whoever moves a colour
     * onto a box (or a theme value into the geometry) makes them differ, and
     * the second check is the acceptance itself - the same run resolves to a
     * different colour under the two themes. */
    yamd_md_options_typora(&md_options);
    yamd_layout_options_init(&options);
    options.width = 480.0;
    doc = yamd_md_parse(k_doc, sizeof k_doc - 1, &md_options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        first = yamd_layout_document(doc, &options);
        second = yamd_layout_document(doc, &options);
        YAMD_CHECK(first != NULL);
        YAMD_CHECK(second != NULL);
        if (first && second) {
            char *a = yamd_box_snapshot(first);
            char *b = yamd_box_snapshot(second);
            YAMD_CHECK(a != NULL);
            YAMD_CHECK(b != NULL);
            if (a && b) YAMD_CHECK_STR(b, a);
            free(a);
            free(b);

            memset(&walk, 0, sizeof walk);
            walk.light = &light;
            walk.dark = &dark;
            theme_walk_box(&walk, first, YAMD_PLACE_BODY);
            YAMD_CHECK(walk.runs > 0);
            /* Every run changes ink when the theme changes: body text, code and
             * links all come from tokens. A run that kept its colour would be a
             * hard-coded colour somewhere in the resolver. */
            YAMD_CHECK_INT(walk.runs_differ, walk.runs);
            /* Every role the renderer resolves is actually produced by this
             * document: a role the layout never sets would leave its token
             * untested and its surface unpainted. */
            for (role = YAMD_BOX_ROLE_PARAGRAPH; role <= YAMD_BOX_ROLE_RULE; role++) {
                YAMD_CHECK_INT(walk.roles[role] >= 1 ? 1 : 0, 1);
            }
        }
        yamd_box_free(first);
        yamd_box_free(second);
        yamd_md_free(doc);
    }
}

/* Finds the first image box and its top-left in the column's coordinates. */
static int find_image_at(const yamd_box *box, double ox, double oy, const yamd_box **out,
                         double *ix, double *iy) {
    const yamd_box *child;
    double ax, ay;
    if (!box) return 0;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_IMAGE) {
        *out = box;
        *ix = ax;
        *iy = ay;
        return 1;
    }
    for (child = box->first_child; child; child = child->next)
        if (find_image_at(child, ax, ay, out, ix, iy)) return 1;
    return 0;
}

/* TC-LAY-015: the raw-HTML centre wrapper and the offline image label. A
 * `<div align="center">` block opens a centred span until the matching
 * `</div>`; the tags themselves produce no box, text lines are centred each
 * on its own width (a wrapped paragraph stays centred line by line), blocks
 * outside the span keep the left edge, and the lazy index (which lays out one
 * block at a time) sees the same span with the tag blocks taking no height.
 * An image whose size is unknown gets an alt-text label box when the option is
 * on, and still contributes nothing when it is off. */
static void case_layout_center_and_label(void) {
    static const char k_md[] =
        "<div align=\"center\">\n"
        "\n"
        "# T\n"
        "\n"
        "short\n"
        "\n"
        "This is a long enough centered paragraph that has to wrap across several lines inside the column.\n"
        "\n"
        "![badge](https://example.invalid/badge.svg)\n"
        "\n"
        "</div>\n"
        "\n"
        "Tail\n";
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *doc;
    yamd_box *column;
    const yamd_box *block;
    const yamd_box *line;
    const yamd_box *image = NULL;
    yamd_lazy_doc *lazy;
    double ix = 0.0, iy = 0.0;
    int n = 0, count = 0, long_lines = 0;

    yamd_md_options_typora(&md_options);
    doc = yamd_md_parse(k_md, sizeof k_md - 1, &md_options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;

    /* Fallback off: the image paragraph contributes no image box (the old
     * contract the layout tests pin). */
    yamd_layout_options_init(&options);
    options.width = 400.0;
    column = yamd_layout_document(doc, &options);
    YAMD_CHECK(column != NULL);
    if (column) {
        YAMD_CHECK(find_first(column, YAMD_BOX_IMAGE) == NULL);
        yamd_box_free(column);
    }

    /* Fallback on + centre wrapper: five laid-out blocks (the two HTML tags
     * produce no boxes), the first line of the heading centred. */
    yamd_layout_options_init(&options);
    options.width = 400.0;
    options.image_label_fallback = 1;
    column = yamd_layout_document(doc, &options);
    YAMD_CHECK(column != NULL);
    if (!column) {
        yamd_md_free(doc);
        return;
    }
    for (block = column->first_child; block; block = block->next) {
        count++;
        if (block->role == YAMD_BOX_ROLE_HEADING) {
            line = block->first_child;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(line->x, (400.0 - line->w) / 2.0, 0.001);
                YAMD_CHECK(line->x > 0.0);
            }
            YAMD_CHECK_NEAR(block->w, 400.0, 0.001);
        } else if (count == 3) {
            /* The wrapped paragraph: every line centred on its own width. */
            for (line = block->first_child; line; line = line->next) {
                long_lines++;
                YAMD_CHECK_NEAR(line->x, (400.0 - line->w) / 2.0, 0.001);
            }
        } else if (count == 4) {
            const yamd_box *pic = find_first(block, YAMD_BOX_IMAGE);
            YAMD_CHECK(pic != NULL);
            if (pic) {
                YAMD_CHECK(pic->alt != NULL && strcmp(pic->alt, "badge") == 0);
                YAMD_CHECK(pic->w > 0.0);
                YAMD_CHECK_NEAR(pic->h, 16.0, 0.001);
            }
            line = block->first_child;
            YAMD_CHECK(line != NULL);
            if (line) YAMD_CHECK_NEAR(line->x, (400.0 - line->w) / 2.0, 0.001);
        } else if (count == 5) {
            line = block->first_child;
            YAMD_CHECK(line != NULL);
            if (line) YAMD_CHECK_NEAR(line->x, 0.0, 0.001);
            YAMD_CHECK(block->w < 400.0);
        }
    }
    YAMD_CHECK_INT(count, 5);
    YAMD_CHECK(long_lines >= 2);
    YAMD_CHECK(find_image_at(column, 0.0, 0.0, &image, &ix, &iy));
    YAMD_CHECK(image != NULL);
    if (image) YAMD_CHECK_NEAR(ix + image->w / 2.0, 200.0, 0.001);
    yamd_box_free(column);

    /* The lazy index sees the same wrapper: the tag blocks take no height and
     * their boxes stay NULL, the heading starts at 0 and is centred, and the
     * label image exists. */
    lazy = yamd_lazy_new(doc, &options, 2000.0);
    YAMD_CHECK(lazy != NULL);
    if (lazy) {
        YAMD_CHECK_INT(yamd_lazy_block_count(lazy), 7);
        YAMD_CHECK(yamd_lazy_block_box(lazy, 0) == NULL);
        YAMD_CHECK(yamd_lazy_block_box(lazy, 5) == NULL);
        YAMD_CHECK_NEAR(yamd_lazy_block_top(lazy, 1), 0.0, 0.001);
        block = yamd_lazy_block_box(lazy, 1);
        YAMD_CHECK(block != NULL);
        if (block) {
            line = block->first_child;
            YAMD_CHECK(line != NULL);
            if (line) YAMD_CHECK_NEAR(line->x, (400.0 - line->w) / 2.0, 0.001);
        }
        block = yamd_lazy_block_box(lazy, 4);
        YAMD_CHECK(block != NULL);
        if (block) {
            image = NULL;
            YAMD_CHECK(find_image_at(block, 0.0, 0.0, &image, &ix, &iy));
            YAMD_CHECK(image != NULL);
            if (image) YAMD_CHECK(image->alt != NULL && strcmp(image->alt, "badge") == 0);
        }
        block = yamd_lazy_block_box(lazy, 6);
        YAMD_CHECK(block != NULL);
        if (block) {
            line = block->first_child;
            YAMD_CHECK(line != NULL);
            if (line) YAMD_CHECK_NEAR(line->x, 0.0, 0.001);
        }
        (void)n;
        yamd_lazy_free(lazy);
    }
    yamd_md_free(doc);
}

/* ---- TTC collection support and run font size (TC-LAY-016) ---- */

static void lay_put32(unsigned char *d, uint32_t v) {
    d[0] = (unsigned char)(v >> 24);
    d[1] = (unsigned char)(v >> 16);
    d[2] = (unsigned char)(v >> 8);
    d[3] = (unsigned char)v;
}

static uint32_t lay_get32(const unsigned char *d) {
    return ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) |
           (uint32_t)d[3];
}

/* Wraps a standalone sfnt into a one-face TrueType collection: ttcf header,
 * then the sfnt with every table directory offset shifted past the 16-byte
 * header (TTC table offsets are absolute from the start of the file). */
static unsigned char *lay_wrap_ttc(const unsigned char *ttf, size_t len, size_t *out_len) {
    unsigned nt, i;
    size_t total = 16u + len;
    unsigned char *b;
    if (!ttf || len < 12u) return NULL;
    nt = ((unsigned)ttf[4] << 8) | ttf[5];
    if (nt == 0 || 12u + (size_t)nt * 16u > len) return NULL;
    b = (unsigned char *)calloc(total ? total : 1u, 1);
    if (!b) return NULL;
    memcpy(b, "ttcf", 4);
    lay_put32(b + 4, 0x00010000u);
    lay_put32(b + 8, 1u);
    lay_put32(b + 12, 16u);
    memcpy(b + 16, ttf, len);
    for (i = 0; i < nt; i++) {
        size_t rec = 16u + 12u + (size_t)i * 16u;
        lay_put32(b + rec + 8, lay_get32(ttf + 12u + (size_t)i * 16u + 8) + 16u);
    }
    *out_len = total;
    return b;
}

/* TC-LAY-016: font collections (.ttc) load their first face as a standalone
 * sfnt, and every run carries its layout font size so the renderer cannot fall
 * back to ascent+descent (which is 1.32 em for Microsoft YaHei and made glyphs
 * overdraw the following characters). */
static void case_font_ttc_and_run_size(void) {
    unsigned char *ttf = NULL, *ttc = NULL, *bad = NULL;
    size_t ttf_len = 0, ttc_len = 0;
    yamd_face *plain = NULL, *wrapped = NULL;
    yamd_face_status st = YAMD_FACE_OK;
    yamd_glyph_slot a, b;
    yamd_glyph_cache *cache = NULL;
    yamd_font_chain *chain = NULL;
    yamd_md_options mdopts;
    yamd_layout_options options;
    yamd_md_document *md = NULL;
    yamd_box *column = NULL;
    const yamd_box *run;

    YAMD_CHECK_INT(font_fixture_build("YaMD TTC Fixture", font_fixture_latin_glyphs,
                                      font_fixture_latin_count, 0, &ttf, &ttf_len),
                   0);
    YAMD_CHECK(ttf != NULL);
    if (!ttf) return;
    ttc = lay_wrap_ttc(ttf, ttf_len, &ttc_len);
    YAMD_CHECK(ttc != NULL);
    if (!ttc) { free(ttf); return; }

    YAMD_CHECK_INT(yamd_face_load_memory(ttf, ttf_len, &plain, &st), 0);
    YAMD_CHECK_INT(yamd_face_load_memory(ttc, ttc_len, &wrapped, &st), 0);
    YAMD_CHECK_INT(st, YAMD_FACE_OK);
    if (plain && wrapped) {
        YAMD_CHECK_STR(yamd_face_family(wrapped), "YaMD TTC Fixture");
        YAMD_CHECK_INT(yamd_face_units_per_em(wrapped), yamd_face_units_per_em(plain));
        YAMD_CHECK_INT(yamd_face_glyph_count(wrapped), yamd_face_glyph_count(plain));
        YAMD_CHECK_INT(yamd_face_glyph(wrapped, 'A'), yamd_face_glyph(plain, 'A'));
        /* The loaded face owns a standalone sfnt, never the collection. */
        YAMD_CHECK(yamd_face_bytes_len(wrapped) > 0u && yamd_face_bytes_len(wrapped) < ttc_len);
        YAMD_CHECK(memcmp(yamd_face_bytes(wrapped), "ttcf", 4) != 0);
        YAMD_CHECK_INT(yamd_face_bytes(wrapped)[0], 0);
        YAMD_CHECK_INT(yamd_face_bytes(wrapped)[1], 1);
        /* Identical rasterized glyph from the extracted face. */
        cache = yamd_glyph_cache_new(0);
        YAMD_CHECK(cache != NULL);
        if (cache) {
            int i;
            YAMD_CHECK_INT(yamd_glyph_cache_get(cache, plain, 'A', 16.0, 1, &a), 0);
            YAMD_CHECK_INT(yamd_glyph_cache_get(cache, wrapped, 'A', 16.0, 1, &b), 0);
            if (a.bitmap && b.bitmap) {
                YAMD_CHECK_INT(a.bitmap->width, b.bitmap->width);
                YAMD_CHECK_INT(a.bitmap->height, b.bitmap->height);
                YAMD_CHECK_NEAR(a.origin_x, b.origin_x, 0.001);
                YAMD_CHECK_NEAR(a.origin_y, b.origin_y, 0.001);
                for (i = 0; i < a.bitmap->width * a.bitmap->height; i++)
                    YAMD_CHECK_INT(a.bitmap->pixels[i], b.bitmap->pixels[i]);
            }
            yamd_glyph_cache_free(cache);
        }
    }

    /* Malformed collections are rejected without reading past the buffer. */
    {
        unsigned char short_hdr[8] = { 't', 't', 'c', 'f', 0, 1, 0, 0 };
        unsigned char small[16];
        yamd_face *bad_face = NULL;
        memset(small, 0, sizeof small);
        memcpy(small, "ttcf", 4);
        lay_put32(small + 4, 0x00010000u);
        lay_put32(small + 8, 1u);
        lay_put32(small + 12, 16u);
        st = YAMD_FACE_OK;
        YAMD_CHECK_INT(yamd_face_load_memory(short_hdr, sizeof short_hdr, &bad_face, &st), -1);
        YAMD_CHECK(bad_face == NULL);
        YAMD_CHECK_INT(st, YAMD_FACE_TOO_SHORT);
        lay_put32(small + 4, 0x00030000u);
        YAMD_CHECK_INT(yamd_face_load_memory(small, sizeof small, &bad_face, &st), -1);
        YAMD_CHECK_INT(st, YAMD_FACE_NOT_SFNT);
        lay_put32(small + 4, 0x00010000u);
        lay_put32(small + 8, 0u);
        YAMD_CHECK_INT(yamd_face_load_memory(small, sizeof small, &bad_face, &st), -1);
        YAMD_CHECK_INT(st, YAMD_FACE_NOT_SFNT);
        lay_put32(small + 8, 1u);
        lay_put32(small + 12, 64u);
        YAMD_CHECK_INT(yamd_face_load_memory(small, sizeof small, &bad_face, &st), -1);
        YAMD_CHECK_INT(st, YAMD_FACE_NOT_SFNT);
        lay_put32(small + 12, 16u);
        YAMD_CHECK_INT(yamd_face_load_memory(small, sizeof small, &bad_face, &st), -1);
        YAMD_CHECK_INT(st, YAMD_FACE_NOT_SFNT);
    }
    bad = (unsigned char *)malloc(ttc_len);
    YAMD_CHECK(bad != NULL);
    if (bad) {
        yamd_face *bad_face = NULL;
        memcpy(bad, ttc, ttc_len);
        lay_put32(bad + 16u + 12u + 8u, 0x7FFFFFFFu);
        YAMD_CHECK_INT(yamd_face_load_memory(bad, ttc_len, &bad_face, &st), -1);
        YAMD_CHECK(bad_face == NULL);
        YAMD_CHECK_INT(st, YAMD_FACE_TABLE_TRUNCATED);
        free(bad);
    }

    /* Every inline run records the layout font size; a zero size makes the
     * renderer fall back to ascent+descent, which is taller than an em. */
    if (plain) {
        chain = yamd_font_chain_new();
        YAMD_CHECK(chain != NULL);
        if (chain) {
            YAMD_CHECK_INT(yamd_font_chain_add(chain, plain), 0);
            /* font_chain borrows faces; plain stays owned and freed below. */
            yamd_md_options_typora(&mdopts);
            yamd_layout_options_init(&options);
            options.width = 400.0;
            options.fonts = chain;
            md = yamd_md_parse("AB C\n", 5, &mdopts);
            YAMD_CHECK(md != NULL);
            if (md) {
                column = yamd_layout_document(md, &options);
                YAMD_CHECK(column != NULL);
                if (column) {
                    run = find_type_box(column, YAMD_BOX_RUN);
                    YAMD_CHECK(run != NULL);
                    if (run) YAMD_CHECK_NEAR(run->size, options.font_size, 0.001);
                    yamd_box_free(column);
                }
                yamd_md_free(md);
            }
            /* The height stays the font's ascent+descent (layout geometry),
             * only the size the renderer uses is the em size. */
            YAMD_CHECK(options.font_size >= 15.999 && options.font_size <= 16.001);
        }
    }
    if (plain) yamd_face_free(plain);
    if (wrapped) yamd_face_free(wrapped);
    if (chain) yamd_font_chain_free(chain);
    free(ttf);
    free(ttc);
}

/* TC-LAY-017: CJK-friendly emphasis reaches the rendered view's runs: a
 * closing ** after a full-width colon followed by Chinese text produces a bold
 * run with no literal asterisks, parentheses inside strong work too, and an
 * ASCII punctuation + Latin neighbour stays literal (CommonMark unchanged). */
static void case_layout_cjk_emphasis(void) {
    /* FR-MD-024 */
    yamd_box *column = layout_text("**产品结论：**后续\n", 400.0);
    const yamd_box *line;
    const yamd_box *run;
    int bold_cell = 0, plain_tail = 0, literal = 0;

    YAMD_CHECK(column != NULL);
    if (column) {
        line = nth_child(nth_child(column, 0), 0);
        YAMD_CHECK(line != NULL);
        for (run = line ? line->first_child : NULL; run; run = run->next) {
            if (!run->text) continue;
            if (strstr(run->text, "**")) literal = 1;
            if (strcmp(run->text, "产品结论：") == 0 && (run->style & YAMD_FONT_BOLD))
                bold_cell = 1;
            if (strcmp(run->text, "后续") == 0 && !(run->style & YAMD_FONT_BOLD))
                plain_tail = 1;
        }
        YAMD_CHECK(bold_cell);
        YAMD_CHECK(plain_tail);
        YAMD_CHECK(!literal);
        yamd_box_free(column);
    }

    column = layout_text("这是**（重点）**内容\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        int bold_paren = 0;
        line = nth_child(nth_child(column, 0), 0);
        for (run = line ? line->first_child : NULL; run; run = run->next) {
            if (!run->text) continue;
            if (strstr(run->text, "**")) literal = 1;
            if (strcmp(run->text, "（重点）") == 0 && (run->style & YAMD_FONT_BOLD))
                bold_paren = 1;
        }
        YAMD_CHECK(bold_paren);
        YAMD_CHECK(!literal);
        yamd_box_free(column);
    }

    column = layout_text("**注意:**word\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        int bold = 0;
        line = nth_child(nth_child(column, 0), 0);
        for (run = line ? line->first_child : NULL; run; run = run->next) {
            if (run->style & YAMD_FONT_BOLD) bold = 1;
            if (run->text && strstr(run->text, "**注意:**word")) literal = 2;
        }
        YAMD_CHECK(!bold);
        YAMD_CHECK_INT(literal, 2);
        yamd_box_free(column);
    }
}

/* TC-LAY-018: inline formulas become real boxes inside their line: the parsed
 * TeX tree replaces the empty seam, widens the line, raises/deepens the line
 * for tall fractions, and putting the caret inside expands back to source. An
 * unparseable formula still shows its source instead of vanishing. */
static void case_layout_inline_math(void) {
    const char *markdown = "Price $x^2 + \\frac{a}{b}$ end\n";
    yamd_md_options mdopts;
    yamd_layout_options opts;
    yamd_md_document *doc;
    yamd_box *column;
    const yamd_box *para, *line, *child, *math = NULL;
    int run_children = 0;
    char *plain = NULL;

    yamd_md_options_typora(&mdopts);
    yamd_layout_options_init(&opts);
    opts.width = 400.0;
    doc = yamd_md_parse(markdown, strlen(markdown), &mdopts);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    column = yamd_layout_document(doc, &opts);
    yamd_md_free(doc);
    YAMD_CHECK(column != NULL);
    if (!column) return;
    para = nth_child(column, 0);
    line = nth_child(para, 0);
    YAMD_CHECK(line != NULL);
    for (child = line ? line->first_child : NULL; child; child = child->next) {
        if (child->type == YAMD_BOX_RUN) run_children++;
        if (child->first_child && child->type != YAMD_BOX_IMAGE) math = child;
    }
    YAMD_CHECK(math != NULL);
    YAMD_CHECK(run_children >= 2);
    if (math) {
        YAMD_CHECK(math->w > 20.0);
        YAMD_CHECK(math->h > 16.0);
        YAMD_CHECK(math->first_child != NULL);
    }
    YAMD_CHECK(line && line->h > 1.6 * opts.font_size);
    YAMD_CHECK(line && line->w > 80.0);
    plain = yamd_layout_line_text(line);
    YAMD_CHECK(plain != NULL);
    if (plain) {
        YAMD_CHECK(strstr(plain, "Price ") != NULL);
        YAMD_CHECK(strstr(plain, " end") != NULL);
        YAMD_CHECK(strstr(plain, "$") == NULL);
    }
    free(plain);
    yamd_box_free(column);

    /* The caret inside the formula expands it to editable TeX source. */
    opts.expand_show = 1;
    opts.expand_caret = 10;
    doc = yamd_md_parse(markdown, strlen(markdown), &mdopts);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        column = yamd_layout_document(doc, &opts);
        yamd_md_free(doc);
        YAMD_CHECK(column != NULL);
        if (column) {
            line = nth_child(nth_child(column, 0), 0);
            plain = yamd_layout_line_text(line);
            YAMD_CHECK(plain != NULL);
            if (plain) YAMD_CHECK(strstr(plain, "$x^2 + \\frac{a}{b}$") != NULL);
            free(plain);
            yamd_box_free(column);
        }
    }

    /* Unparseable TeX falls back to visible source bytes. */
    {
        const char *bad = "bad $\\frac{a$ tail\n";
        opts.expand_show = 0;
        doc = yamd_md_parse(bad, strlen(bad), &mdopts);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            column = yamd_layout_document(doc, &opts);
            yamd_md_free(doc);
            YAMD_CHECK(column != NULL);
            if (column) {
                line = nth_child(nth_child(column, 0), 0);
                plain = yamd_layout_line_text(line);
                YAMD_CHECK(plain != NULL);
                if (plain) YAMD_CHECK(strstr(plain, "$\\frac{a$") != NULL);
                free(plain);
                yamd_box_free(column);
            }
        }
    }
}

static int lay_p0_run_flags(const yamd_box *b, int *flags, int *alpha_runs) {
    const yamd_box *c;
    if (!b) return 0;
    if (b->type == YAMD_BOX_RUN && b->text) {
        if (strcmp(b->text, "del") == 0 && (b->style & YAMD_FONT_STRIKE)) *flags |= 1 << 0;
        if (strcmp(b->text, "sub") == 0 && (b->style & YAMD_FONT_SUB) && b->size < 16.0)
            *flags |= 1 << 1;
        if (strcmp(b->text, "sup") == 0 && (b->style & YAMD_FONT_SUP) && b->size < 16.0)
            *flags |= 1 << 2;
        if (strcmp(b->text, "1") == 0 && (b->style & YAMD_FONT_SUP)) *flags |= 1 << 3;
        if (strcmp(b->text, "ul") == 0 && (b->style & YAMD_FONT_UNDERLINE)) *flags |= 1 << 4;
        if (strcmp(b->text, "K") == 0 && (b->style & YAMD_FONT_MONO)) *flags |= 1 << 5;
        if (strcmp(b->text, "AlphaHeading") == 0) (*alpha_runs)++;
        if (strstr(b->text, "foot body text") != NULL) *flags |= 1 << 6;
        if (strcmp(b->text, "[TOC]") == 0) *flags |= 1 << 7;
    }
    for (c = b->first_child; c; c = c->next) lay_p0_run_flags(c, flags, alpha_runs);
    return *flags;
}

static int lay_p0_line_has(const yamd_box *b, const char *needle) {
    const yamd_box *c;
    if (!b) return 0;
    if (b->type == YAMD_BOX_LINE) {
        char *t = yamd_layout_line_text(b);
        int hit = t && strstr(t, needle) != NULL;
        free(t);
        if (hit) return 1;
    }
    for (c = b->first_child; c; c = c->next)
        if (lay_p0_line_has(c, needle)) return 1;
    return 0;
}

static void case_layout_p0_inline_and_blocks(void) {
    /* FR-MD-015, FR-MD-016, FR-MD-019, FR-MD-021, FR-WYS-002 */
    const char *src =
        "# AlphaHeading\n\n## BetaHeading\n\n[TOC]\n\n"
        "~~del~~ H~sub~O x^sup^ a[^note] <u>ul</u> <kbd>K</kbd> <span>raw</span>\n\n"
        "[^note]: foot body text\n";
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *doc;
    yamd_box *column;
    size_t src_len = 0, u_off;
    const char *dbsrc;

    yamd_md_options_typora(&md_options);
    doc = yamd_md_parse(src, strlen(src), &md_options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    dbsrc = yamd_md_source(doc, &src_len);
    YAMD_CHECK(src_len == strlen(src) && memcmp(dbsrc, src, src_len) == 0);

    yamd_layout_options_init(&options);
    options.width = 600.0;
    column = yamd_layout_document(doc, &options);
    YAMD_CHECK(column != NULL);
    if (column) {
        int flags = 0, alpha_runs = 0;
        lay_p0_run_flags(column, &flags, &alpha_runs);
        YAMD_CHECK_INT(flags & 1, 1); /* strike */
        YAMD_CHECK_INT((flags >> 1) & 1, 1); /* sub visible, 0.75x */
        YAMD_CHECK_INT((flags >> 2) & 1, 1); /* sup visible, 0.75x */
        YAMD_CHECK_INT((flags >> 3) & 1, 1); /* footnote ref number superscript */
        YAMD_CHECK_INT((flags >> 4) & 1, 1); /* <u> underline */
        YAMD_CHECK_INT((flags >> 5) & 1, 1); /* <kbd> mono */
        YAMD_CHECK_INT((flags >> 6) & 1, 1); /* footnote definition body laid out */
        YAMD_CHECK(alpha_runs >= 2); /* heading itself and its [TOC] entry */
        YAMD_CHECK(lay_p0_line_has(column, "<span>")); /* non-whitelist HTML raw text */
        yamd_box_free(column);
    }

    /* Caret inside [TOC] expands it to its source without editing the tree. */
    options.expand_show = 1;
    options.expand_caret = (size_t)(strstr(src, "[TOC]") - src) + 1;
    column = yamd_layout_document(doc, &options);
    YAMD_CHECK(column != NULL);
    if (column) {
        int flags = 0, alpha_runs = 0;
        lay_p0_run_flags(column, &flags, &alpha_runs);
        YAMD_CHECK_INT((flags >> 7) & 1, 1); /* [TOC] source run shown */
        yamd_box_free(column);
    }

    /* Caret inside <u>...</u> shows <u> and </u> around the underlined word. */
    options.expand_caret = (size_t)(strstr(src, "<u>") - src) + 5;
    u_off = options.expand_caret;
    (void)u_off;
    column = yamd_layout_document(doc, &options);
    YAMD_CHECK(column != NULL);
    if (column) {
        YAMD_CHECK(lay_p0_line_has(column, "<u>"));
        YAMD_CHECK(lay_p0_line_has(column, "</u>"));
        yamd_box_free(column);
    }
    yamd_md_free(doc);
}


static const yamd_box *lay20_find_error_run(const yamd_box *b) {
    const yamd_box *c;
    if (!b) return NULL;
    if (b->type == YAMD_BOX_RUN && b->role == YAMD_BOX_ROLE_ERROR) return b;
    for (c = b->first_child; c; c = c->next) {
        const yamd_box *hit = lay20_find_error_run(c);
        if (hit) return hit;
    }
    return NULL;
}

/* Block math/diagram source+preview expansion and FR-WYS-023 diagnostics. */
static void case_layout_visual_edit_and_error(void) {
    /* FR-DIA-002, FR-DIA-006, FR-MATH-001, FR-MATH-006, FR-MD-022, FR-MD-023 */
    yamd_md_options mdopts;
    yamd_layout_options opts;
    yamd_md_document *doc;
    yamd_box *col;
    const yamd_box *block, *src, *prev;
    const yamd_md_node *node;
    yamd_theme theme, spell_theme;

    yamd_md_options_typora(&mdopts);
    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    yamd_theme_init(&spell_theme, YAMD_THEME_LIGHT);
    yamd_layout_options_init(&opts);
    opts.width = 400.0;

    /* Block math: collapsed preview -> expanded source + live preview -> collapsed. */
    {
        const char *md = "$$\nx^2 + \\frac{a}{b}\n$$\n\nTail text\n";
        doc = yamd_md_parse(md, strlen(md), &mdopts);
        YAMD_CHECK(doc != NULL);
        if (!doc) return;
        node = yamd_md_block_at(doc, 0, NULL, NULL);
        YAMD_CHECK(node != NULL && node->type == YAMD_MD_MATH_BLOCK);
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        YAMD_CHECK(block != NULL && block->role == YAMD_BOX_ROLE_NONE);
        YAMD_CHECK(count_type(block, YAMD_BOX_RUN) == 0);
        YAMD_CHECK(find_type_box(block, YAMD_BOX_FRAC) != NULL);
        yamd_box_free(col);

        YAMD_CHECK(opts.expand_show == 0);
        opts.expand_show = 1;
        opts.expand_caret = node->content_start + 1;
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        YAMD_CHECK(block != NULL);
        src = block ? block->first_child : NULL;
        prev = src ? src->next : NULL;
        YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
        YAMD_CHECK(prev != NULL && find_type_box(prev, YAMD_BOX_FRAC) != NULL);
        YAMD_CHECK(count_type(src, YAMD_BOX_RUN) > 0);
        yamd_box_free(col);

        /* Caret outside collapses it back to result-only. */
        opts.expand_caret = strlen(md);
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        YAMD_CHECK(block != NULL && count_type(block, YAMD_BOX_RUN) == 0);
        YAMD_CHECK(block && find_type_box(block, YAMD_BOX_FRAC) != NULL);
        yamd_box_free(col);
        yamd_md_free(doc);
    }

    /* `sequence` fenced body without a sequenceDiagram header uses hint=2. */
    {
        const char *md = "```sequence\nAlice->>Bob: hi\nBob->>Alice: yo\n```\n";
        doc = yamd_md_parse(md, strlen(md), &mdopts);
        YAMD_CHECK(doc != NULL);
        if (!doc) return;
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        YAMD_CHECK(block != NULL);
        YAMD_CHECK_INT((int)count_type(block, YAMD_BOX_DIAGRAM_ACTOR), 2);
        YAMD_CHECK_INT((int)count_type(block, YAMD_BOX_DIAGRAM_MESSAGE), 2);
        yamd_box_free(col);
        yamd_md_free(doc);
    }

    /* FR-WYS-023: unclosed TeX shows reason and position under the source
     * (collapsed: pinned at the bottom of the fallback code card; expanded:
     * directly below the editable source card) and paints in error ink. */
    {
        const char *md = "$$\n\\frac{a}{b\n$$\n";
        doc = yamd_md_parse(md, strlen(md), &mdopts);
        YAMD_CHECK(doc != NULL);
        if (!doc) return;
        node = yamd_md_block_at(doc, 0, NULL, NULL);
        opts.expand_show = 0;
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        YAMD_CHECK(block != NULL && block->role == YAMD_BOX_ROLE_CODE);
        {
            const yamd_box *erun = lay20_find_error_run(block);
            yamd_rgba ink, want;
            YAMD_CHECK(erun != NULL && erun->text != NULL);
            if (erun && erun->text) {
                YAMD_CHECK(strstr(erun->text, "Formula error at line ") != NULL);
                YAMD_CHECK(strstr(erun->text, "column ") != NULL);
                YAMD_CHECK(strstr(erun->text, "unclosed group") != NULL);
            }
            ink = erun ? yamd_theme_foreground(&theme, erun, YAMD_PLACE_CODE) : theme.token[0];
            want = yamd_theme_color(&spell_theme, YAMD_THEME_SPELL_ERROR);
            YAMD_CHECK(ink.r == want.r && ink.g == want.g && ink.b == want.b);
        }
        yamd_box_free(col);

        opts.expand_show = 1;
        opts.expand_caret = node->content_start + 2;
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        src = block ? block->first_child : NULL;
        prev = src ? src->next : NULL;
        YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
        YAMD_CHECK(prev != NULL && prev->type == YAMD_BOX_LINE &&
                   prev->role == YAMD_BOX_ROLE_ERROR && prev->y >= src->h - 0.01);
        YAMD_CHECK(lay20_find_error_run(prev) != NULL);
        yamd_box_free(col);
        yamd_md_free(doc);
    }

    /* Empty diagram: error position and reason reported below source. */
    {
        const char *md = "```mermaid\n\n```\n";
        doc = yamd_md_parse(md, strlen(md), &mdopts);
        YAMD_CHECK(doc != NULL);
        if (!doc) return;
        opts.expand_show = 0;
        col = yamd_layout_document(doc, &opts);
        block = nth_child(col, 0);
        {
            const yamd_box *erun = lay20_find_error_run(block);
            YAMD_CHECK(block != NULL && block->role == YAMD_BOX_ROLE_CODE);
            YAMD_CHECK(erun != NULL && erun->text != NULL);
            if (erun && erun->text)
                YAMD_CHECK(strstr(erun->text, "diagram has no nodes or participants") != NULL);
        }
        yamd_box_free(col);
        yamd_md_free(doc);
    }
}

/* NFR-COMPAT-007 / TC-COMPAT-007: Arabic RTL visual order (UAX#9) in layout.
 * Lines containing strong R characters get paragraph embedding direction from
 * the first strong character, N1/N2 neutral resolution, I1/I2 implicit levels
 * and L2 line-level visual permutation. Child boxes are emitted in visual
 * left-to-right order with non-decreasing x positions (so the LTR glyph painter
 * draws the leftmost visual character first and the RTL word's last logical
 * letter sits leftmost on the line). Source ranges stay forward and enclosing,
 * and pure LTR lines are byte-for-byte untouched. */
static void case_compat_rtl_arabic(void) {
    static const char *k_arabic = "\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7\x20\xd8\xa8\xd8\xa7\xd9\x84\xd8\xb9\xd8\xa7\xd9\x84\xd9\x85";
    static const char *k_mixed = "\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7\x20\x77\x6f\x72\x6c\x64\x20\x31\x32\x33";
    static const char *k_ltr_mixed = "\x48\x65\x6c\x6c\x6f\x20\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7";
    static const char *inputs[4];
    static const char *expected[4];
    size_t idx;
    inputs[0] = k_arabic;
    inputs[1] = k_mixed;
    inputs[2] = k_ltr_mixed;
    inputs[3] = "hello world 123";
    /* Visual left-to-right sequences (UAX#9 L2 over resolved levels). */
    expected[0] = "\xd9\x85\xd9\x84\xd8\xa7\xd8\xb9\xd9\x84\xd8\xa7\xd8\xa8\x20\xd8\xa7\xd8\xa8\xd8\xad\xd8\xb1\xd9\x85";
    expected[1] = "\x31\x32\x33\x20\x77\x6f\x72\x6c\x64\x20\xd8\xa7\xd8\xa8\xd8\xad\xd8\xb1\xd9\x85";
    expected[2] = "\x48\x65\x6c\x6c\x6f\x20\xd8\xa7\xd8\xa8\xd8\xad\xd8\xb1\xd9\x85";
    expected[3] = "hello world 123";

    for (idx = 0; idx < 4; idx++) {
        char md[160];
        yamd_box *column = NULL;
        const yamd_box *line = NULL, *run = NULL;
        char *joined = NULL, *concat = NULL;
        size_t off = 0, cplen = 0, i, expected_cps = 0, line_w_matches = 0;
        double prev_x = -1.0, sum_run_w = 0.0;
        int x_nondecreasing = 1, ranges_valid = 1;

        snprintf(md, sizeof md, "%s\n", inputs[idx]);
        for (i = 0; inputs[idx][i]; i++) {
            if (((unsigned char)md[i] & 0xc0u) != 0x80u) expected_cps++;
        }
        column = layout_text(md, 640.0);
        YAMD_CHECK(column != NULL);
        line = nth_child(nth_child(column, 0), 0);
        YAMD_CHECK(line != NULL);
        joined = line ? yamd_layout_line_text(line) : NULL;
        YAMD_CHECK(joined != NULL);
        if (joined) {
            YAMD_CHECK_STR(joined, expected[idx]);
            for (i = 0; joined[i]; i++) {
                if (((unsigned char)joined[i] & 0xc0u) != 0x80u) cplen++;
            }
            YAMD_CHECK(cplen == expected_cps);
        }
        concat = (char *)malloc(strlen(expected[idx]) + 1);
        YAMD_CHECK(concat != NULL);
        for (run = line ? line->first_child : NULL; run; run = run->next) {
            size_t n;
            if (run->type != YAMD_BOX_RUN || !run->text) continue;
            if (run->x < prev_x - 0.001) x_nondecreasing = 0;
            prev_x = run->x;
            sum_run_w += run->w;
            if (run->src_end > run->src_start &&
                (run->src_end - run->src_start > strlen(inputs[idx]) ||
                 run->src_end > strlen(inputs[idx]) + 8))
                ranges_valid = 0;
            if (run->src_start > run->src_end) ranges_valid = 0;
            n = strlen(run->text);
            if (concat && off + n <= strlen(expected[idx])) {
                memcpy(concat + off, run->text, n);
                off += n;
            }
        }
        if (concat) {
            concat[off] = '\0';
            YAMD_CHECK_STR(concat, expected[idx]);
        }
        if (line && line->w > 0.0) {
            double diff = sum_run_w - line->w;
            if (diff < 0.0) diff = -diff;
            if (diff < 0.01) line_w_matches = 1;
        }
        YAMD_CHECK_INT(x_nondecreasing, 1);
        YAMD_CHECK_INT(ranges_valid, 1);
        YAMD_CHECK_INT(line_w_matches, 1);
        free(concat);
        free(joined);
        yamd_box_free(column);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-COMPAT-007", "RTL 阿语混排 UAX#9 视觉重排：阿语词与拉丁/数字词视觉顺序正确、子盒视觉序与 x 非降一致、源区间正向且行宽守恒", 4,
      case_compat_rtl_arabic },
    { "TC-LAY-001", "段落排版：400 点内排成 3 行，行高为字号的 1.6 倍", 4,
      case_layout_paragraph },
    { "TC-LAY-002", "行内样式：粗体与行内代码的片段字体与宽度", 4, case_layout_inline_style },
    { "TC-LAY-003", "字体链：合成字形的度量、码点映射与像素快照", 4, case_layout_font },
    { "TC-LAY-004", "断行：中英混排的换行位置全部合法，兜底政策与四个例外", 4,
      case_layout_break_all },
    { "TC-LAY-005", "块类型：标题、引用、列表、分隔线的外框与间距", 4, case_layout_blocks },
    { "TC-LAY-006", "代码块：等宽、行号右对齐、超宽不折行", 4, case_layout_code_block },
    { "TC-LAY-007", "表格：列宽来自分隔行，列内对齐不移动列", 4, case_layout_table },
    { "TC-LAY-009", "惰性排版：只排视口上下各一屏，远处只有估算高度", 3, case_layout_lazy },
    { "TC-LAY-010", "滚动稳定：可见块都有精确高度，测量不移动屏幕内容", 3,
      case_layout_scroll_stable },
    { "TC-LAY-008", "图片：只用文件头排版，解码前后盒子逐字节一致", 4, case_layout_image },
    { "TC-LAY-011", "主题令牌：两主题下盒子树相同、每处墨色不同", 3, case_layout_theme },
    { "TC-LAY-015", "居中容器与图片占位：div 标签不排版、居中块逐行居中、未知尺寸图片显示 alt 标签", 4, case_layout_center_and_label },
    { "TC-LAY-016", "TTC 字体集合与 run 字号：ttcf 提取首面为独立 sfnt、度量/字形/光栅与单面一致、坏集合不越界、行内 run 记录字号而非回退到 ascent+descent", 4, case_font_ttc_and_run_size },
    { "TC-LAY-017", "中文标点邻接强调排版：**产品结论：**后续 生成粗体 run 无字面星号、括号内强调生效、ASCII 标点接拉丁词保持字面", 4, case_layout_cjk_emphasis },
    { "TC-LAY-018", "行内公式：数学盒树进入行内、基线随公式抬高、展开编辑显示源码、坏公式回退源码", 4,
      case_layout_inline_math },
    { "TC-LAY-020", "块级公式/图表源码加预览编辑部件、sequence 提示与 FR-WYS-023 错误位置提示", 4,
      case_layout_visual_edit_and_error },
    { "TC-LAY-019", "P0 行内与块显示：删除线/上下标/脚注编号/<u>/<kbd>样式与标签显隐、非白名单HTML原样、脚注定义有盒、[TOC]目录与展开源码且源不变", 4,
      case_layout_p0_inline_and_blocks }
};

const yamd_test_suite yamd_suite_layout = { "layout", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0]) };
