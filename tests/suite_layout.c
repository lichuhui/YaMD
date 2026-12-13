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
#include "core/lazy.h"
#include "core/md.h"
#include "core/utf8.h"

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
    const char *markdown = "para one\n\n# Title\n\n> quoted\n\n- alpha\n- beta\n\n***\n\nlast\n";
    yamd_box *column = layout_text(markdown, 400.0);
    const yamd_box *para, *heading, *quote, *list, *rule, *last;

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
        YAMD_CHECK_NEAR(list->y, 150.4, 0.001); /* 112.8 + 25.6 + 12 */
    }
    if (rule) {
        YAMD_CHECK(rule->type == YAMD_BOX_RULE);
        YAMD_CHECK_NEAR(rule->w, 400.0, 0.001); /* a thematic break spans the column */
        YAMD_CHECK_NEAR(rule->h, 1.0, 0.001);
        YAMD_CHECK_NEAR(rule->margin_top, 12.0, 0.001);
        YAMD_CHECK_NEAR(rule->margin_bottom, 12.0, 0.001);
        YAMD_CHECK_NEAR(rule->y, 225.6, 0.001); /* 150.4 + 51.2 + 12 + 12 */
        if (last) YAMD_CHECK_NEAR(last->y, 238.6, 0.001); /* 225.6 + 1 + 12 */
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

    /* A block type that has no layout yet contributes no box and no height.
     * Half a block would be worse than none: the height index and scroll
     * anchoring would believe it. */
    column = layout_text("$$\nx\n$$\n\nafter\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        YAMD_CHECK_INT((long long)count_type(column, YAMD_BOX_BLOCK), 1);
        YAMD_CHECK_NEAR(column->h, 25.6, 0.001);
        yamd_box_free(column);
    }
    /* This fixture has to keep naming a type that is still unlaid, which is why
     * it has moved twice: TC-LAY-006 gave the code block a box, TC-LAY-007 gave
     * the table one. A display math block is the honest stand-in until M7's
     * layout is wired in, and then this check has to move again rather than be
     * deleted. */

    /* The whole tree, as the snapshot every later change to the geometry has to
     * agree with. */
    column = layout_text(markdown, 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        char *snapshot = yamd_box_snapshot(column);
        static const char expected[] =
            "column 0.0 0.0 400.0 264.2\n"
            "  block 0.0 0.0 60.0 25.6\n"
            "    line 0.0 0.0 60.0 25.6\n"
            "      run 0.0 4.8 60.0 16.0 \"para one\"\n"
            "  block 0.0 56.8 80.0 51.2\n"
            "    line 0.0 56.8 80.0 51.2\n"
            "      run 0.0 66.4 80.0 32.0 \"Title\"\n"
            "  block 0.0 112.8 72.0 25.6\n"
            "    block 24.0 112.8 48.0 25.6\n"
            "      line 24.0 112.8 48.0 25.6\n"
            "        run 24.0 117.6 48.0 16.0 \"quoted\"\n"
            "  block 0.0 150.4 64.0 51.2\n"
            "    block 0.0 150.4 64.0 25.6\n"
            "      run 0.0 155.2 16.0 16.0 \"•\"\n"
            "      block 24.0 150.4 40.0 25.6\n"
            "        block 24.0 150.4 40.0 25.6\n"
            "          line 24.0 150.4 40.0 25.6\n"
            "            run 24.0 155.2 40.0 16.0 \"alpha\"\n"
            "    block 0.0 176.0 56.0 25.6\n"
            "      run 0.0 180.8 16.0 16.0 \"•\"\n"
            "      block 24.0 176.0 32.0 25.6\n"
            "        block 24.0 176.0 32.0 25.6\n"
            "          line 24.0 176.0 32.0 25.6\n"
            "            run 24.0 180.8 32.0 16.0 \"beta\"\n"
            "  rule 0.0 225.6 400.0 1.0\n"
            "  block 0.0 238.6 32.0 25.6\n"
            "    line 0.0 238.6 32.0 25.6\n"
            "      run 0.0 243.4 32.0 16.0 \"last\"\n";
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

/* TC-LAY-006: a fenced code block keeps its own column - monospace text, the
 * line number right-aligned in a gutter, and no wrapping however wide a line
 * gets.
 *
 * Reference metrics (core/layout.c): a monospace character is 0.6 em, so 9.6
 * points at 16; the gutter starts LAY_CODE_INSET = 8 from the block edge, is as
 * wide as the widest number, and the code column starts LAY_CODE_GAP = 12 after
 * it. Number and text share the body's 25.6 line box.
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

    /* Two source lines. One digit, so the gutter is 9.6 and the code column
     * starts at 8 + 9.6 + 12 = 29.6. "cccc" is 4 x 9.6 = 38.4, so the second
     * line is 29.6 + 38.4 = 68 wide. */
    column = layout_text("```\naa\ncccc\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 2);
            YAMD_CHECK_NEAR(block->h, 51.2, 0.001); /* 2 x 25.6 */
            YAMD_CHECK_NEAR(block->w, 68.0, 0.001);
            first = nth_child(block, 0);
            second = nth_child(block, 1);
            num = code_number(first);
            src = code_source(second);
            YAMD_CHECK(num != NULL);
            YAMD_CHECK(src != NULL);
            if (num) {
                /* One digit, right-aligned in the gutter: the number ends where
                 * the gutter ends, 8 + 9.6 = 17.6 from the block edge. */
                YAMD_CHECK_NEAR(num->x, 8.0, 0.001);
                YAMD_CHECK_NEAR(num->w, 9.6, 0.001);
                YAMD_CHECK_NEAR(num->x + num->w, 17.6, 0.001);
            }
            if (src) {
                YAMD_CHECK_NEAR(src->x, 29.6, 0.001);
                YAMD_CHECK_NEAR(src->w, 38.4, 0.001);
                /* Every run in a line sits on that line's baseline. */
                YAMD_CHECK(src->y > first->y);
                YAMD_CHECK_NEAR(src->x + src->w, second->w, 0.001);
            }
            /* The line box is the body's, not a run's: 25.6 either way. */
            YAMD_CHECK_NEAR(first->h, 25.6, 0.001);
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

    /* Ten lines. The gutter widens to two digits (19.2) and the code column
     * moves right with it, from 29.6 to 8 + 19.2 + 12 = 39.2 - on every line,
     * not just the wide ones, so the column stays straight. The numbers are
     * right-aligned inside that 19.2: a one-digit number starts at 17.6, a
     * two-digit one at 8, and both end at 27.2. That pair is what makes the
     * alignment observable; a single-digit block alone cannot tell
     * right-alignment from a fixed inset. */
    column = layout_text("```\nl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\n```\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        size_t n = 0;
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 10);
            YAMD_CHECK_NEAR(block->h, 256.0, 0.001); /* 10 x 25.6 */
            for (first = block->first_child; first; first = first->next) {
                const yamd_box *number = code_number(first);
                const yamd_box *text = code_source(first);
                YAMD_CHECK(number != NULL);
                YAMD_CHECK(text != NULL);
                if (number) YAMD_CHECK_NEAR(number->x + number->w, 8.0 + 19.2, 0.001);
                if (text) YAMD_CHECK_NEAR(text->x, 39.2, 0.001);
                YAMD_CHECK_NEAR(first->y, (double)n * 25.6, 0.001);
                n++;
            }
            YAMD_CHECK_INT((long long)n, 10);
            /* The two ends of the gutter, named so a change to either one reds
             * with a number that says which. */
            num = code_number(nth_child(block, 0));
            src = code_number(nth_child(block, 9));
            if (num) YAMD_CHECK_NEAR(num->x, 17.6, 0.001); /* 27.2 - 9.6 */
            if (src) YAMD_CHECK_NEAR(src->x, 8.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* Forty characters in 100 points. As code: one line, 29.6 + 40 x 9.6 =
     * 413.6 wide, which is wider than the column - the viewport scrolls, the
     * block does not fold. As a paragraph: four lines of twelve, twelve,
     * twelve and four. */
    column = layout_text("```\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n```\n", 100.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = nth_child(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)count_type(block, YAMD_BOX_LINE), 1);
            YAMD_CHECK_NEAR(block->w, 413.6, 0.001);
            YAMD_CHECK(block->w > 100.0);
            YAMD_CHECK_NEAR(column->w, 413.6, 0.001);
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
                YAMD_CHECK_NEAR(nth_child(block, 0)->w, 29.6, 0.001); /* the gutter alone */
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

    /* The space below the block is the paragraph's 12 points, so a following
     * paragraph starts at 25.6 + 12 = 37.6; inside a list item the item owns the
     * spacing, so a code block that follows the item's text starts at 25.6 with
     * no band in between. */
    column = layout_text("```\naa\n```\n\nafter\n", 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        second = nth_child(column, 1);
        YAMD_CHECK(second != NULL);
        if (second) YAMD_CHECK_NEAR(second->y, 37.6, 0.001);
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
             * 0 inside it, its own inset 8 - the number lands 32 points in. Each
             * level is asserted where it lives; asking for 32 on one of them
             * would be asking the wrong coordinate system. */
            YAMD_CHECK_NEAR(content->x, 24.0, 0.001);
            YAMD_CHECK_NEAR(block->x, 0.0, 0.001);
            num = code_number(nth_child(block, 0));
            YAMD_CHECK(num != NULL);
            if (num) YAMD_CHECK_NEAR(num->x, 8.0, 0.001);
        }
        /* The reason the block *followed* by a paragraph matters: a block's
         * margin_bottom shows on the next block, not on itself, so a code block
         * that ends the item would keep this assertion green with the in_list
         * rule deleted. "two" at 25.6 + 25.6 = 51.2 says the item's spacing
         * really is the item's: with the 12 points added back it lands 63.2. */
        if (third) YAMD_CHECK_NEAR(third->y, 51.2, 0.001);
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
 * Reference metrics (core/layout.c): a cell pads 8 points left and right and 4
 * points above and below, so a row of one text line is 25.6 + 8 = 33.6 tall. The
 * column widths are `width * dashes / total dashes` (FR-TBL-005): with dashes
 * 4:2:2 in 400 points that is 200 / 100 / 100, and with 1:3 it is 100 / 300 -
 * both exact, which is why the fixtures use those ratios.
 *
 * The alignment check is a pair, not a number: the header's "b" and the body's
 * "yyyy" sit in the same column, both end 8 points before the column's right
 * edge (92 from the column's left edge), and start 24 points apart. A single
 * cell could not tell right-alignment from a narrower column.
 */
static void case_layout_table(void) {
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
        YAMD_CHECK_NEAR(table->h, 67.2, 0.001); /* 2 rows of 33.6 */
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
            YAMD_CHECK_NEAR(row1->y, 33.6, 0.001);
            YAMD_CHECK_NEAR(row0->h, 33.6, 0.001); /* 25.6 + 2 x 4 */
            /* Three cells, read as children: count_type would also count the
             * content block inside each cell, because it recurses. */
            YAMD_CHECK(nth_child(row0, 3) == NULL);
            for (i = 0; i < 3; i++) {
                cell = table_cell(row0, i);
                YAMD_CHECK(cell != NULL);
                if (!cell) continue;
                YAMD_CHECK_NEAR(cell->x, xs[i], 0.001);
                YAMD_CHECK_NEAR(cell->w, widths[i], 0.001);
                YAMD_CHECK_NEAR(cell->h, 33.6, 0.001);
                /* Coordinates are relative to the parent, so the cell's content
                 * is 8 points in whatever the cell's own x is. */
                YAMD_CHECK_NEAR(nth_child(cell, 0) ? nth_child(cell, 0)->x : -1.0, 8.0, 0.001);
                YAMD_CHECK_NEAR(nth_child(cell, 0) ? nth_child(cell, 0)->y : -1.0, 4.0, 0.001);
            }

            /* Column 2 is right-aligned: the two cells end at the same 92 points
             * (8 of pad + 84 of content), and their left edges differ by the
             * difference in their widths. */
            cell = table_cell(row0, 1);
            line = cell ? nth_child(nth_child(cell, 0), 0) : NULL;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(8.0 + line->x + line->w, 92.0, 0.001);
                YAMD_CHECK_NEAR(line->x, 76.0, 0.001); /* 84 - 8 for "b" */
                YAMD_CHECK_NEAR(line->w, 8.0, 0.001);
            }
            cell = table_cell(row1, 1);
            line = cell ? nth_child(nth_child(cell, 0), 0) : NULL;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK_NEAR(8.0 + line->x + line->w, 92.0, 0.001);
                YAMD_CHECK_NEAR(line->x, 52.0, 0.001); /* 84 - 32 for "yyyy" */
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
     * of widening it: 16 characters in the 84 points a 100-point column offers
     * after the padding break after 10 of them (80 points), and the row grows to
     * 51.2 + 8 = 59.2. */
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
            YAMD_CHECK_NEAR(cell->h, 59.2, 0.001);
            YAMD_CHECK_INT((long long)count_type(content, YAMD_BOX_LINE), 2);
            if (content && content->first_child) {
                YAMD_CHECK_NEAR(content->first_child->w, 80.0, 0.001);
                YAMD_CHECK_NEAR(content->first_child->next ? content->first_child->next->w : -1.0,
                                48.0, 0.001);
            }
            YAMD_CHECK_NEAR(table->h, 92.8, 0.001); /* 59.2 + 33.6 */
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
                YAMD_CHECK_NEAR(8.0 + first->x + first->w, 92.0, 0.001);
            }
            if (second) {
                YAMD_CHECK_NEAR(second->w, 40.0, 0.001); /* "gamma" */
                YAMD_CHECK_NEAR(8.0 + second->x + second->w, 92.0, 0.001);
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
                double content_w = cell->w - 16.0; /* both pads */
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
            YAMD_CHECK_NEAR(row1->h, 33.6, 0.001);
            YAMD_CHECK_NEAR(cell->h, 33.6, 0.001);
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
        if (after) YAMD_CHECK_NEAR(after->y, 79.2, 0.001); /* 67.2 + 12 */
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
            YAMD_CHECK_NEAR(third->y, 25.6 + 67.2, 0.001); /* no 12-point band */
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

    /* A block type with no layout yet: a formula block gets no box and keeps its
     * estimate, and the paragraphs around it are laid out regardless. TC-LAY-008
     * and 012 give it a box; until then this is the documented gap, and the case
     * pins what the gap looks like rather than leaving it to chance. */
    {
        yamd_lazy_doc *with_math =
            lazy_text(&doc, "before\n\n$$\nx\n$$\n\nafter\n", 400.0, viewport);
        YAMD_CHECK(with_math != NULL);
        if (with_math) {
            YAMD_CHECK_INT(yamd_lazy_block_count(with_math), 3);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 0) != NULL);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 1) == NULL);
            YAMD_CHECK_INT(yamd_lazy_block_measured(with_math, 1), 0);
            YAMD_CHECK(yamd_lazy_block_box(with_math, 2) != NULL);
            /* The estimate is whatever the source lines say; the point is that it
             * is not replaced when the next update retries the block. */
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

static const yamd_test_case k_cases[] = {
    { "TC-LAY-001", "段落排版：400 点内排成 3 行，行高为字号的 1.6 倍", 4,
      case_layout_paragraph },
    { "TC-LAY-002", "行内样式：粗体与行内代码的片段字体与宽度", 4, case_layout_inline_style },
    { "TC-LAY-004", "断行：中英混排的换行位置全部合法，兜底政策与四个例外", 4,
      case_layout_break_all },
    { "TC-LAY-005", "块类型：标题、引用、列表、分隔线的外框与间距", 4, case_layout_blocks },
    { "TC-LAY-006", "代码块：等宽、行号右对齐、超宽不折行", 4, case_layout_code_block },
    { "TC-LAY-007", "表格：列宽来自分隔行，列内对齐不移动列", 4, case_layout_table },
    { "TC-LAY-009", "惰性排版：只排视口上下各一屏，远处只有估算高度", 3, case_layout_lazy },
    { "TC-LAY-010", "滚动稳定：可见块都有精确高度，测量不移动屏幕内容", 3,
      case_layout_scroll_stable }
};

const yamd_test_suite yamd_suite_layout = { "layout", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0]) };
