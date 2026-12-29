/* M4 cases: the display model (docs/04 §4.4.4, docs/06 §6.5.5, TC-WYS-*).
 *
 * The display model is the layer between the syntax tree and the layout: a
 * per-block table of atoms that answers "what is at this screen position, and
 * which source bytes is it". Its acceptance is invariant I3 - the text and
 * marker atoms of a block cover exactly that block's source range, with no gap
 * and no overlap - so almost everything here is a range check on a small
 * document whose tree shape is known by hand.
 */
#include "test.h"

#include "core/cmd.h"
#include "core/display.h"
#include "core/font.h"
#include "core/format.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/model.h"
#include "fixtures/fixture_random.h"
#include "core/version.h"
#include "service/i18n.h"
#include "service/search.h"
#include "service/image.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "support/clock.h"
#include "wys_fuzz.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *atom_kind_name(yamd_atom_kind kind) {
    switch (kind) {
    case YAMD_ATOM_TEXT: return "text";
    case YAMD_ATOM_MARK: return "mark";
    case YAMD_ATOM_WIDGET: return "widget";
    default: return "?";
    }
}

/* The atoms of a document's first block, kept together with the document so a
 * case reads as "open, ask, free". */
typedef struct block_atoms {
    yamd_md_document *doc;
    yamd_atoms atoms;
    int ok;
} block_atoms;

static void block_atoms_open(block_atoms *b, const char *src, const yamd_md_options *options) {
    yamd_md_node *block;
    size_t start = 0, end = 0;
    memset(b, 0, sizeof *b);
    yamd_atoms_init(&b->atoms);
    b->doc = yamd_md_parse(src, strlen(src), options);
    if (!b->doc) return;
    block = yamd_md_block_at(b->doc, 0, &start, &end);
    if (!block) return;
    if (yamd_md_ensure_inlines(b->doc, block) != 0) return;
    if (yamd_model_block(b->doc, block, &b->atoms) != 0) return;
    b->ok = 1;
}

static void block_atoms_close(block_atoms *b) {
    yamd_atoms_free(&b->atoms);
    yamd_md_free(b->doc);
    b->doc = NULL;
}

/* One atom, described in a failure message: kind, range and text. */
static void describe_atom(const yamd_atoms *atoms, int index, char *out, size_t cap) {
    const yamd_atom *a = &atoms->items[index];
    if (index >= atoms->count) {
        snprintf(out, cap, "no atom %d", index);
        return;
    }
    snprintf(out, cap, "%s [%u,%u) \"%.*s\"", atom_kind_name(a->kind), (unsigned)a->start,
             (unsigned)a->end, (int)a->text_len, a->text ? a->text : "");
}

/* TC-WYS-012, shape half: the atom sequence of a known document is what the
 * model is supposed to be, not merely something that covers the bytes. The
 * cover check alone would pass for an implementation that made one text atom
 * per block and dropped every marker - the markers are the point. */
static void case_atom_shape(void) {
    yamd_md_options options;
    block_atoms b;
    char got[160];

    yamd_md_options_init(&options);
    options.tables = 1;
    options.tasklists = 1;
    options.strikethrough = 1;

    /* "**bold**after": the stars are seams, and they are two separate atoms
     * because the strong's range ends where the following text begins. */
    block_atoms_open(&b, "**bold**after", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 4);
        YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_MARK);
        YAMD_CHECK_INT(b.atoms.items[0].start, 0);
        YAMD_CHECK_INT(b.atoms.items[0].end, 2);
        YAMD_CHECK(b.atoms.items[0].text == NULL);
        YAMD_CHECK_INT(b.atoms.items[1].kind, YAMD_ATOM_TEXT);
        YAMD_CHECK_INT(b.atoms.items[1].start, 2);
        YAMD_CHECK_INT(b.atoms.items[1].end, 6);
        YAMD_CHECK(strncmp(b.atoms.items[1].text, "bold", 4) == 0);
        YAMD_CHECK_INT(b.atoms.items[1].style & YAMD_FONT_BOLD, YAMD_FONT_BOLD);
        YAMD_CHECK_INT(b.atoms.items[2].kind, YAMD_ATOM_MARK);
        YAMD_CHECK_INT(b.atoms.items[2].start, 6);
        YAMD_CHECK_INT(b.atoms.items[2].end, 8);
        YAMD_CHECK_INT(b.atoms.items[3].kind, YAMD_ATOM_TEXT);
        YAMD_CHECK_INT(b.atoms.items[3].start, 8);
        YAMD_CHECK_INT(b.atoms.items[3].style & YAMD_FONT_BOLD, 0);
        if (b.atoms.count != 4) {
            describe_atom(&b.atoms, 1, got, sizeof got);
            yamd_test_note("atom 1 is %s", got);
        }
    }
    block_atoms_close(&b);

    /* A code span's range holds its backticks, so the content sits between two
     * markers - and only the content is drawn in the mono face. */
    block_atoms_open(&b, "a `code` b", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 5);
        if (b.atoms.count == 5) {
            YAMD_CHECK_INT(b.atoms.items[1].kind, YAMD_ATOM_MARK);
            YAMD_CHECK_INT(b.atoms.items[2].start, 3);
            YAMD_CHECK_INT(b.atoms.items[2].end, 7);
            YAMD_CHECK(strncmp(b.atoms.items[2].text, "code", 4) == 0);
            YAMD_CHECK_INT(b.atoms.items[2].style & YAMD_FONT_MONO, YAMD_FONT_MONO);
            YAMD_CHECK_INT(b.atoms.items[3].kind, YAMD_ATOM_MARK);
        } else {
            describe_atom(&b.atoms, 2, got, sizeof got);
            yamd_test_note("atom 2 is %s", got);
        }
    }
    block_atoms_close(&b);

    /* A picture is one object: its alt text is not a separate atom, and the
     * whole `![alt](src)` is what a selection grabs. */
    block_atoms_open(&b, "![alt](p.png)", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 1);
        YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_WIDGET);
        YAMD_CHECK_INT(b.atoms.items[0].start, 0);
        YAMD_CHECK_INT(b.atoms.items[0].end, 13);
    }
    block_atoms_close(&b);

    /* A task item's checkbox is a widget inside the item's marker seam: `- `
     * is a marker, `[ ]` is an object the reader can click. */
    block_atoms_open(&b, "- [ ] task", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 4);
        if (b.atoms.count == 4) {
            YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_MARK);
            YAMD_CHECK_INT(b.atoms.items[0].end, 2);
            YAMD_CHECK_INT(b.atoms.items[1].kind, YAMD_ATOM_WIDGET);
            YAMD_CHECK_INT(b.atoms.items[1].start, 2);
            YAMD_CHECK_INT(b.atoms.items[1].end, 5);
            YAMD_CHECK_INT(b.atoms.items[3].start, 6);
            YAMD_CHECK(strncmp(b.atoms.items[3].text, "task", 4) == 0);
        } else {
            describe_atom(&b.atoms, 1, got, sizeof got);
            yamd_test_note("atom 1 is %s", got);
        }
    }
    block_atoms_close(&b);

    /* A block quote's continuation holds the next line's `> ` inside the soft
     * break's range: one marker, and it reads as a space. */
    block_atoms_open(&b, "> quote\n> second", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 4);
        if (b.atoms.count == 4) {
            YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_MARK);
            YAMD_CHECK_INT(b.atoms.items[0].end, 2);
            YAMD_CHECK_INT(b.atoms.items[2].kind, YAMD_ATOM_MARK);
            YAMD_CHECK_INT(b.atoms.items[2].start, 7);
            YAMD_CHECK_INT(b.atoms.items[2].end, 10);
            YAMD_CHECK_INT(b.atoms.items[2].text_len, 1);
            YAMD_CHECK(b.atoms.items[2].text && b.atoms.items[2].text[0] == ' ');
        } else {
            describe_atom(&b.atoms, 2, got, sizeof got);
            yamd_test_note("atom 2 is %s", got);
        }
    }
    block_atoms_close(&b);

    /* A hard break's two trailing spaces stay in the text atom to their left;
     * the break itself is the newline alone and draws nothing. */
    block_atoms_open(&b, "a  \nb", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 3);
        if (b.atoms.count == 3) {
            YAMD_CHECK_INT(b.atoms.items[0].end, 3);
            YAMD_CHECK_INT(b.atoms.items[1].kind, YAMD_ATOM_MARK);
            YAMD_CHECK_INT(b.atoms.items[1].start, 3);
            YAMD_CHECK_INT(b.atoms.items[1].end, 4);
            YAMD_CHECK(b.atoms.items[1].text == NULL);
        }
    }
    block_atoms_close(&b);

    /* A thematic break is an object; a fenced code block is one text atom over
     * its whole source, fences included - the reader is editing those bytes. */
    block_atoms_open(&b, "---", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 1);
        YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_WIDGET);
    }
    block_atoms_close(&b);

    block_atoms_open(&b, "```\nint x;\n```", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 1);
        YAMD_CHECK_INT(b.atoms.items[0].kind, YAMD_ATOM_TEXT);
        YAMD_CHECK_INT(b.atoms.items[0].start, 0);
        YAMD_CHECK_INT(b.atoms.items[0].end, 14);
    }
    block_atoms_close(&b);

    /* An escaped byte shows one character but covers two - the reason a text
     * atom carries its own length instead of "end - start". */
    block_atoms_open(&b, "a\\*b", &options);
    YAMD_CHECK(b.ok);
    if (b.ok) {
        YAMD_CHECK_INT(b.atoms.count, 1);
        YAMD_CHECK_INT(b.atoms.items[0].end - b.atoms.items[0].start, 4);
        YAMD_CHECK_INT(b.atoms.items[0].text_len, 3);
        YAMD_CHECK(strncmp(b.atoms.items[0].text, "a*b", 3) == 0);
    }
    block_atoms_close(&b);
}

/* TC-WYS-012, cover half: I3 over every block of every document. The written
 * ones name the structures by hand; the random ones are where the shapes nobody
 * thought of come from - an unmatched `[`, a fence inside a quote, a table whose
 * delimiter row is short. */
static void case_atom_cover(void) {
    static const char *const k_docs[] = {
        "**bold**after",
        "# head\n\npara\n",
        "- one\n- two\n",
        "1. one\n   - sub\n2. two\n",
        "> quote\n> second\n",
        "> a\n>\n> b\n",
        "a `code` b",
        "[text](url)",
        "![alt](p.png)",
        "~~gone~~",
        "a\\*b",
        "a  \nb",
        "- [ ] task\n- [x] done\n",
        "| a | b |\n| - | - |\n| c | d |\n",
        "```\nint x;\n```\n",
        "---",
        "text^sup^ and ~~del~~ and <kbd>x</kbd>",
        "para with *emph* and **strong** and `code`\n",
        "> - item in quote\n>   continued\n",
        "![a](x) and [l](y) and `c`\n",
        "***\n\n---\n",
        "## h2 with **bold** inside\n"
    };
    yamd_md_options options;
    yamd_model_violation bad;
    yamd_random rng;
    char *text;
    char report[256];
    int i, rc;

    yamd_md_options_init(&options);
    options.tables = 1;
    options.tasklists = 1;
    options.strikethrough = 1;
    options.subscript = 1;
    options.superscript = 1;
    options.front_matter = 1;
    options.footnotes = 1;
    options.math = 1;
    options.diagrams = 1;
    options.toc = 1;

    for (i = 0; i < (int)(sizeof k_docs / sizeof k_docs[0]); i++) {
        yamd_md_document *doc = yamd_md_parse(k_docs[i], strlen(k_docs[i]), &options);
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        rc = yamd_model_check(doc, &bad);
        YAMD_CHECK_INT(rc, 0);
        if (rc > 0) {
            snprintf(report, sizeof report, "doc %d: cover broke at %u in %s (%s)", i,
                     (unsigned)bad.gap.at, yamd_md_type_name(bad.block->type),
                     bad.gap.overlap ? "overlap" : "gap");
            yamd_test_note("%s", report);
        }
        yamd_md_free(doc);
    }

    /* The random documents mix Latin, Chinese and Markdown syntax at byte
     * level; 1000 of them is the cheap version of the property test that
     * TC-WYS-019 runs at a million operations. */
    text = (char *)malloc(4096);
    YAMD_CHECK(text != NULL);
    if (text) {
        yamd_random_seed(&rng, 20261214u);
        for (i = 0; i < 1000; i++) {
            size_t size = (size_t)yamd_random_range(&rng, 40, 800);
            size_t len = yamd_random_document(&rng, text, 4096, size);
            yamd_md_document *doc;
            if (len == 0) continue;
            doc = yamd_md_parse(text, len, &options);
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            rc = yamd_model_check(doc, &bad);
            YAMD_CHECK_INT(rc, 0);
            if (rc > 0) {
                snprintf(report, sizeof report, "random doc %d (seed 20261214): cover broke at "
                                                "%u in %s (%s)",
                         i, (unsigned)bad.gap.at, yamd_md_type_name(bad.block->type),
                         bad.gap.overlap ? "overlap" : "gap");
                yamd_test_note("%s", report);
                yamd_test_note("source: %.*s", (int)len, text);
                yamd_md_free(doc);
                break; /* one report is enough; the seed replays it */
            }
            yamd_md_free(doc);
        }
        free(text);
    }
}

/* TC-WYS-012, arithmetic half: the cover check is the thing every other model
 * case leans on, so it gets fed broken sequences directly. A checker that
 * always says "fine" would leave every I3 assertion in this file green. */
static void case_cover_arithmetic(void) {
    yamd_atoms atoms;
    yamd_atom items[4];
    yamd_atom_gap gap;
    int rc;

    memset(items, 0, sizeof items);
    yamd_atoms_init(&atoms);
    atoms.items = items;

    /* Exact: three atoms tiling [0,6). */
    items[0].kind = YAMD_ATOM_MARK;
    items[0].start = 0;
    items[0].end = 2;
    items[1].kind = YAMD_ATOM_TEXT;
    items[1].start = 2;
    items[1].end = 5;
    items[2].kind = YAMD_ATOM_MARK;
    items[2].start = 5;
    items[2].end = 6;
    atoms.count = 3;
    YAMD_CHECK_INT(yamd_atoms_cover(&atoms, 0, 6, &gap), 0);

    /* A hole in the middle. */
    items[1].start = 3;
    rc = yamd_atoms_cover(&atoms, 0, 6, &gap);
    YAMD_CHECK_INT(rc, 1);
    YAMD_CHECK_INT(gap.at, 2);
    YAMD_CHECK_INT(gap.overlap, 0);

    /* Two atoms claiming byte 2. */
    items[1].start = 2;
    items[0].end = 3;
    rc = yamd_atoms_cover(&atoms, 0, 6, &gap);
    YAMD_CHECK_INT(rc, 1);
    YAMD_CHECK_INT(gap.at, 2);
    YAMD_CHECK_INT(gap.overlap, 1);

    /* Short of the end. */
    items[0].end = 2;
    atoms.count = 1;
    rc = yamd_atoms_cover(&atoms, 0, 6, &gap);
    YAMD_CHECK_INT(rc, 1);
    YAMD_CHECK_INT(gap.at, 2);
    YAMD_CHECK_INT(gap.overlap, 0);

    /* Past the end: an atom that runs into the next block's bytes. */
    items[0].end = 7;
    rc = yamd_atoms_cover(&atoms, 0, 6, &gap);
    YAMD_CHECK_INT(rc, 1);
    YAMD_CHECK_INT(gap.at, 6);

    /* Nothing at all, for a block that has bytes. */
    atoms.count = 0;
    rc = yamd_atoms_cover(&atoms, 0, 6, &gap);
    YAMD_CHECK_INT(rc, 1);
    YAMD_CHECK_INT(gap.at, 0);

    /* Nothing at all, for a range that has no bytes: an empty block is covered
     * by an empty sequence. */
    YAMD_CHECK_INT(yamd_atoms_cover(&atoms, 3, 3, &gap), 0);
}


/* ---------------------------------------------------------------------------
 * Runs and the caret (docs/06 §6.5.5 loops 2-4): the layout now reads the
 * display model, so every run carries the bytes it came from, and the rendered
 * view maps a caret offset back onto those runs.
 * ------------------------------------------------------------------------- */

#define RUN_CAP 256

typedef struct run_span {
    size_t start, end;
} run_span;

static int collect_runs(const yamd_box *box, run_span *out, int cap, int *count) {
    const yamd_box *child;
    if (!box) return 0;
    if (box->type == YAMD_BOX_RUN && box->src_end > box->src_start) {
        if (*count >= cap) return -1;
        out[*count].start = box->src_start;
        out[*count].end = box->src_end;
        (*count)++;
    }
    for (child = box->first_child; child; child = child->next)
        if (collect_runs(child, out, cap, count) != 0) return -1;
    return 0;
}

/* Does this atom put bytes on a line in the rendered (non-expanded) state?
 * Hidden markers and paired <u>/<kbd> tags do not; other inline HTML tags are
 * drawn as their original text (docs/03 §3.5.2). */
static int atom_on_line(const yamd_atom *a) {
    if (a->kind != YAMD_ATOM_TEXT) return 0;
    if (a->node && a->node->type == YAMD_MD_HTML_INLINE) {
        const char *t = a->text;
        size_t n = a->text_len, i = 1;
        int close = 0;
        if (!t || n < 3 || t[0] != '<') return 1;
        if (t[i] == '/') { close = 1; i++; }
        (void)close;
        if (i + 1 <= n && (t[i] == 'u' || t[i] == 'U') &&
            (i + 1 >= n || t[i + 1] == '>' || t[i + 1] == ' ' || t[i + 1] == '\t'))
            return 0;
        if (i + 3 <= n && (t[i] | 0x20) == 'k' && (t[i + 1] | 0x20) == 'b' &&
            (t[i + 2] | 0x20) == 'd' &&
            (i + 3 >= n || t[i + 3] == '>' || t[i + 3] == ' ' || t[i + 3] == '\t'))
            return 0;
        return 1;
    }
    return a->text != NULL && a->text_len > 0;
}

/* The option set the rendered view parses with (core/md.h): tables, task lists,
 * footnotes and the rest. Parsing with the defaults would make a table a
 * paragraph of pipes, which is a different document - and this file is about the
 * document the reader sees. */
static yamd_md_document *wys_parse(const char *src, size_t len) {
    yamd_md_options options;
    yamd_md_options_typora(&options);
    return yamd_md_parse(src, len, &options);
}

static yamd_box *layout_block_at(yamd_md_document *md, int index, size_t *start, size_t *end) {
    yamd_md_node *block;
    yamd_layout_options options;
    yamd_box *box = NULL;

    block = yamd_md_block_at(md, index, start, end);
    if (!block) return NULL;
    if (yamd_md_ensure_inlines(md, block) != 0) return NULL;
    yamd_layout_options_init(&options);
    options.width = 400.0;
    if (yamd_layout_block(md, block, &options, &box) != 0) return NULL;
    return box;
}

static void describe_runs(const run_span *runs, int count, char *out, size_t cap) {
    size_t used = 0;
    int i;
    out[0] = '\0';
    for (i = 0; i < count && used + 24 < cap; i++) {
        int n = snprintf(out + used, cap - used, "%s[%u,%u)", i ? " " : "",
                         (unsigned)runs[i].start, (unsigned)runs[i].end);
        if (n <= 0) break;
        used += (size_t)n;
    }
}

/* The invariant behind the caret: the runs of a block, in order, are exactly the
 * text atoms of that block, concatenated. So no run covers a marker byte, no
 * text byte is left without a run, and a source offset inside a block names at
 * most one run. */
static int runs_tile_atoms(yamd_md_document *md, const yamd_md_node *block, const run_span *runs,
                           int count, char *why, size_t cap) {
    yamd_atoms atoms;
    int ai = 0, ri = 0, rc = 0;

    yamd_atoms_init(&atoms);
    if (yamd_model_block(md, block, &atoms) != 0) {
        snprintf(why, cap, "the model refused the block");
        return -1;
    }
    for (ri = 0; ri < count && rc == 0; ri++) {
        size_t covered;
        while (ai < atoms.count && !atom_on_line(&atoms.items[ai])) ai++;
        if (ai >= atoms.count) {
            snprintf(why, cap, "run [%u,%u) has no atom behind it", (unsigned)runs[ri].start,
                     (unsigned)runs[ri].end);
            rc = -1;
            break;
        }
        if (atoms.items[ai].start != runs[ri].start) {
            snprintf(why, cap, "run starts at %u, its first atom at %u", (unsigned)runs[ri].start,
                     (unsigned)atoms.items[ai].start);
            rc = -1;
            break;
        }
        covered = atoms.items[ai].end;
        ai++;
        while (covered < runs[ri].end && rc == 0) {
            while (ai < atoms.count && !atom_on_line(&atoms.items[ai])) ai++;
            if (ai >= atoms.count) {
                snprintf(why, cap, "run [%u,%u) runs past the last text atom (at %u)",
                         (unsigned)runs[ri].start, (unsigned)runs[ri].end, (unsigned)covered);
                rc = -1;
                break;
            }
            if (atoms.items[ai].start != covered) {
                snprintf(why, cap, "run [%u,%u) skips bytes %u..%u",
                         (unsigned)runs[ri].start, (unsigned)runs[ri].end, (unsigned)covered,
                         (unsigned)atoms.items[ai].start);
                rc = -1;
                break;
            }
            covered = atoms.items[ai].end;
            ai++;
        }
        if (rc == 0 && covered != runs[ri].end) {
            snprintf(why, cap, "run ends at %u, its last atom at %u", (unsigned)runs[ri].end,
                     (unsigned)covered);
            rc = -1;
        }
    }
    /* Any text atom left over is a byte no caret can reach. */
    if (rc == 0) {
        while (ai < atoms.count && !atom_on_line(&atoms.items[ai])) ai++;
        if (ai < atoms.count)
            snprintf(why, cap, "text atom [%u,%u) has no run", (unsigned)atoms.items[ai].start,
                     (unsigned)atoms.items[ai].end);
        else
            why[0] = '\0';
        rc = ai < atoms.count ? -1 : 0;
    }
    yamd_atoms_free(&atoms);
    return rc;
}

/* TC-WYS-020: every run carries the bytes it came from, and the runs of a block
 * are exactly its text atoms. */
static void case_run_ranges(void) {
    static const char *const docs[] = {
        "**bold** and *it*",
        "# heading",
        "```\nx = 1\n```\n",
        "- [ ] task",
        "- item one\n- item two\n",
        "1. first\n2. second\n",
        "> quote\n> more\n",
        "> **quoted bold** text\n",
        "## head **with bold** tail\n",
        "a \\* b &amp; c\n",
        "text with `code` and [link](https://example.com)\n",
        "| a | b |\n| - | - |\n| c | d |\n",
        "para\n\nsecond-ish **bold at end**\n",
        "![alt](missing.png) after the picture\n",
        "a $x$ b\n",
        "<span>inline html</span> and text\n"
    };
    run_span runs[RUN_CAP];
    char why[256];
    size_t i;
    int d;

    for (d = 0; d < (int)(sizeof docs / sizeof docs[0]); d++) {
        yamd_md_document *md = wys_parse(docs[d], strlen(docs[d]));
        int blocks = 0, b;
        YAMD_CHECK(md != NULL);
        if (!md) continue;
        blocks = yamd_md_block_count(md);
        YAMD_CHECK(blocks > 0);
        for (b = 0; b < blocks; b++) {
            size_t start = 0, end = 0;
            yamd_md_node *node = yamd_md_block_at(md, b, &start, &end);
            yamd_box *box = layout_block_at(md, b, &start, &end);
            int count = 0, k;
            YAMD_CHECK(box != NULL);
            if (!box) continue;
            YAMD_CHECK_INT(collect_runs(box, runs, RUN_CAP, &count), 0);
            for (k = 0; k < count; k++) {
                if (runs[k].start < start || runs[k].end > end) {
                    yamd_test_note("doc %d block %d: run [%u,%u) outside [%u,%u)", d, b,
                                   (unsigned)runs[k].start, (unsigned)runs[k].end,
                                   (unsigned)start, (unsigned)end);
                }
                YAMD_CHECK(runs[k].start >= start && runs[k].end <= end);
                YAMD_CHECK(runs[k].end > runs[k].start);
                if (k > 0) YAMD_CHECK(runs[k].start >= runs[k - 1].end);
            }
            /* A code block is the one block whose model and layout disagree, and
             * the disagreement is deliberate: the model reads it as its whole
             * source (fences included - a code block is always in its editing
             * state, docs/03 §3.5.1), while the layout draws the content lines
             * and the line numbers. Its run shape is pinned by TC-WYS-020b
             * instead. The two meet when the editing state for code blocks is
             * built; until then the fence bytes have no run, and a caret in a
             * fence snaps to the first line of the code. */
            if (node && node->type == YAMD_MD_CODE_BLOCK) {
                yamd_box_free(box);
                continue;
            }
            {
                int rc = runs_tile_atoms(md, node, runs, count, why, sizeof why);
                YAMD_CHECK_INT(rc, 0);
                if (rc != 0) {
                    char shown[192];
                    describe_runs(runs, count, shown, sizeof shown);
                    yamd_test_note("doc %d \"%s\" block %d: %s; runs: %s", d, docs[d], b, why,
                                   shown);
                }
            }
            yamd_box_free(box);
        }
        yamd_md_free(md);
        (void)i;
    }
}

/* TC-WYS-020b: the shapes, by hand, for the documents whose answers are known.
 * The point of the numbers is that a marker is *not* in any run: `**bold**`
 * gives one run over [2,6), so a caret offset of 0 or 1 has nowhere of its own
 * to go and will be snapped to the run's edge (TC-WYS-021). */
static void case_run_shape(void) {
    /* FR-MD-009, FR-MD-012, FR-MD-025, FR-WYS-001 */
    static const struct {
        const char *src;
        int count;
        size_t start[8], end[8];
    } cases[] = {
        { "**bold** and *it*", 3, { 2, 8, 14 }, { 6, 13, 16 } },
        { "# heading", 1, { 2 }, { 9 } },
        { "```\nx = 1\n```\n", 1, { 4 }, { 9 } },
        { "- [ ] task", 1, { 6 }, { 10 } },
        { "a \\* b &amp; c\n", 1, { 0 }, { 14 } }
    };
    run_span runs[RUN_CAP];
    int c;

    for (c = 0; c < (int)(sizeof cases / sizeof cases[0]); c++) {
        yamd_md_document *md = wys_parse(cases[c].src, strlen(cases[c].src));
        size_t start = 0, end = 0;
        yamd_box *box;
        int count = 0, k;
        char shown[192];

        YAMD_CHECK(md != NULL);
        if (!md) continue;
        box = layout_block_at(md, 0, &start, &end);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_INT(collect_runs(box, runs, RUN_CAP, &count), 0);
            describe_runs(runs, count, shown, sizeof shown);
            if (count != cases[c].count)
                yamd_test_note("\"%s\": expected %d runs, got: %s", cases[c].src, cases[c].count,
                               shown);
            YAMD_CHECK_INT(count, cases[c].count);
            for (k = 0; k < count && k < cases[c].count; k++) {
                if (runs[k].start != cases[c].start[k] || runs[k].end != cases[c].end[k])
                    yamd_test_note("\"%s\" run %d: expected [%u,%u), got [%u,%u)", cases[c].src, k,
                                   (unsigned)cases[c].start[k], (unsigned)cases[c].end[k],
                                   (unsigned)runs[k].start, (unsigned)runs[k].end);
                YAMD_CHECK_INT((int)runs[k].start, (int)cases[c].start[k]);
                YAMD_CHECK_INT((int)runs[k].end, (int)cases[c].end[k]);
            }
            yamd_box_free(box);
        }
        yamd_md_free(md);
    }
}

/* TC-WYS-021: the caret's position for a source offset, in canvas points. No
 * fonts are loaded, so every character advances by the fallback's half em -
 * which is what makes "x grows by one advance per character" checkable without
 * a reference image. */
static void case_caret_geometry(void) {
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    double x0, y0, h0, x1, y1, h1, xa, ya, ha, xb, yb, hb;
    double step;
    const char *para =
        "aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp "
        "qqqq rrrr ssss tttt uuuu vvvv wwww xxxx yyyy zzzz";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;

    /* One paragraph, one line: x starts at the left margin and grows by the
     * advance of each character; y is the same for all of them. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "hello world", 11), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 1, &x1, &y1, &h1), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 11, &xa, &ya, &ha), 0);
    step = x1 - x0;
    YAMD_CHECK(step > 0.0);
    /* The left margin: the renderer draws every block at 24 points, and a caret
     * at the first byte belongs exactly there. */
    YAMD_CHECK_NEAR(x0, 24.0, 0.01);
    /* Every character advances by the same amount except the space, which the
     * fallback face makes half an em wide: what this asserts is "each character
     * moves the caret by its own advance", not "by a constant". */
    YAMD_CHECK(xa - x0 > 10.0 * step);
    YAMD_CHECK(xa - x0 <= 11.0 * step);
    YAMD_CHECK_NEAR(y1, y0, 0.001);
    YAMD_CHECK_NEAR(ya, y0, 0.001);
    YAMD_CHECK(h0 > 0.0);
    YAMD_CHECK_NEAR(ha, h0, 0.001);
    yamd_doc_view_free(&view);

    /* An empty document has no block to measure against, yet its caret sits on
     * the first line: a new file must show a caret before anything is typed. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "", 0), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x0, &y0, &h0), 0);
    YAMD_CHECK_NEAR(x0, 24.0, 0.01);
    YAMD_CHECK(h0 > 0.0);
    YAMD_CHECK(y0 >= 0.0);
    yamd_doc_view_free(&view);

    /* A marker has no run: an offset inside `**` snaps to the run's edge, which
     * is what "the caret skips the stars" means geometrically. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "**bold** and *it*", 17), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 2, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x1, &y1, &h1), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 1, &xa, &ya, &ha), 0);
    YAMD_CHECK_NEAR(x1, x0, 0.001);
    YAMD_CHECK_NEAR(xa, x0, 0.001);
    /* And the run ends where the closing `**` starts, not after it. */
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 6, &xb, &yb, &hb), 0);
    YAMD_CHECK(xb > x0);
    YAMD_CHECK_NEAR((xb - x0) / step, 4.0, 0.01);
    yamd_doc_view_free(&view);

    /* A wrapped paragraph: the last offset is on a later display line, and its
     * x is back at the left margin. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, para, strlen(para)), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, strlen(para), &xa, &ya, &ha), 0);
    YAMD_CHECK(ya > y0 + h0);
    YAMD_CHECK(xa >= x0);
    yamd_doc_view_free(&view);

    /* A code block: its text starts after the gutter, so the caret does too -
     * and it is mono, which the advance shows. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "```\nx = 1\n```\n", 13), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 4, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 9, &xa, &ya, &ha), 0);
    YAMD_CHECK(h0 > 0.0);
    YAMD_CHECK(x0 > 24.0);
    YAMD_CHECK_NEAR(x0, x0, 0.0);
    YAMD_CHECK(xa > x0);
    YAMD_CHECK_NEAR(ya, y0, 0.001);
    yamd_doc_view_free(&view);

    /* A blank line inside a code block has a zero-width run of its own: the
     * caret on that line stays on that row instead of snapping back up to the
     * last non-empty line (pressing Enter at the end of a line lands here). */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "```\nx = 1\n\n```\n", 15), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 4, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 10, &x1, &y1, &h1), 0);
    YAMD_CHECK(y1 > y0 + h0 * 0.5);
    YAMD_CHECK_NEAR(x1, x0, 0.001);
    YAMD_CHECK_NEAR(h1, h0, 0.001);
    /* And a run of blank lines keeps stepping down one line per row. */
    yamd_doc_view_free(&view);
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, "```\nx = 1\n\n\n```\n", 16), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 380.0f, 280.0f), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 10, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 11, &xa, &ya, &ha), 0);
    YAMD_CHECK(ya > y0 + h0 * 0.5);
    yamd_doc_view_free(&view);

    yamd_ui_destroy(ui);
}

/* Tall document for the follow cases: 200 one-line paragraphs. */
static void fill_tall(yamd_doc *doc) {
    char text[4096];
    size_t used = 0;
    int i;
    for (i = 0; i < 200; i++) {
        int n = snprintf(text + used, sizeof text - used, "row %03d\n\n", i);
        if (n <= 0 || used + (size_t)n >= sizeof text) break;
        used += (size_t)n;
    }
    yamd_doc_set_text(doc, text, used);
    doc->caret = doc->anchor = 0;
}

/* TC-WYS-022: the rendered view brings the caret into the viewport - once per
 * movement. A wheel notch does not move the caret and must not be undone. */
static void case_caret_follow(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    double top, bottom, wheeled;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    fill_tall(&app.doc);
    YAMD_CHECK_INT(app.shell.render, 1);
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(app.shell.canvas_h > 0.0f);
    YAMD_CHECK(yamd_doc_view_total_height(&app.shell.view) > (double)app.shell.canvas_h);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), 0.0, 0.01);

    /* The caret at the end: the view follows it down. */
    app.doc.caret = app.doc.len;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    bottom = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(bottom > 0.0);
    {
        double x = 0.0, y = 0.0, h = 0.0;
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
        YAMD_CHECK(y - bottom >= 0.0);
        YAMD_CHECK(y - bottom + h <= (double)app.shell.canvas_h + 0.5);
    }

    /* A notch, then a frame with no input: the offset stays where the notch put
     * it. A follow that runs every frame would pull it back, because the caret
     * is still where it was. */
    /* Many notches backwards (the wheel away from the reader, a positive
     * delta): the offset moves towards the start - the direction is asserted,
     * not just "it changed", because a follow that runs every frame would pull
     * the view back to the caret, which is further down than `bottom`. Enough
     * notches that the caret is outside the viewport, so such a follow would
     * have to answer. */
    yamd_ui_push_scroll(ui, 400.0f, 300.0f, 0.0f, 20.0f);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    wheeled = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(wheeled < bottom);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), wheeled, 0.01);

    /* Walking down inside one block: a paragraph of wrapped lines is one block,
     * so a follow that only knew block tops would scroll to the block's bottom
     * and leave the caret wherever it happened to be. The caret must be in the
     * viewport at every step, and the offset must not run away past it. */
    {
        size_t k;
        for (k = 1; k <= 6; k++) {
            double cx = 0.0, cy = 0.0, ch = 0.0, sc;
            app.doc.caret = app.doc.anchor = (app.doc.len / 7) * k;
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
            sc = yamd_doc_view_scroll_y(&app.shell.view);
            if (yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch) != 0) continue;
            if (cy - sc < -0.5 || cy - sc + ch > (double)app.shell.canvas_h + 0.5)
                yamd_test_note("step %u: caret y %.1f, scroll %.1f, canvas %.0f", (unsigned)k, cy, sc,
                               (double)app.shell.canvas_h);
            YAMD_CHECK(cy - sc >= -0.5);
            YAMD_CHECK(cy - sc + ch <= (double)app.shell.canvas_h + 0.5);
        }
    }

    /* The caret moving back to the top brings the view with it. */
    app.doc.caret = app.doc.anchor = 0;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    top = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_NEAR(top, 0.0, 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static yamd_rgba pixel_at(const unsigned char *rgba, int width, int x, int y) {
    const unsigned char *p = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    yamd_rgba c;
    c.r = p[0];
    c.g = p[1];
    c.b = p[2];
    c.a = p[3];
    return c;
}

static int same_ink(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/* TC-WYS-023: the caret reaches the pixels. Nothing else is painted on this
 * document - no font is loaded, so there are no glyphs - which makes the ink in
 * the caret's row the caret and nothing else. */
static void case_caret_pixels(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    unsigned char *rgba;
    yamd_rgba ink, page;
    double x = 0.0, y = 0.0, h = 0.0;
    int i, cx, cy, found_at = -1, extra = 0, px, py;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "ab\n\ncd\n", 7), 1);
    app.doc.caret = app.doc.anchor = 2; /* between "ab" and the break */
    for (i = 0; i < 3; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK(app.shell.canvas_w > 100.0f);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 2, &x, &y, &h), 0);
    /* Which line, not just which column: offset 5 is in the second paragraph,
     * one line box below, so a caret that ignored the block index would land on
     * the same row as this one. */
    {
        double x2 = 0.0, y2 = 0.0, h2 = 0.0;
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 5, &x2, &y2, &h2), 0);
        YAMD_CHECK(y2 > y + h);
    }

    rgba = (unsigned char *)malloc((size_t)800 * 600 * 4);
    YAMD_CHECK(rgba != NULL);
    if (rgba) {
        yamd_ui_render(ui, rgba, 800, 600);
        ink = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_TEXT);
        page = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_BACKGROUND);
        cx = (int)app.shell.canvas_x;
        cy = (int)app.shell.canvas_y;
        py = cy + (int)(y - yamd_doc_view_scroll_y(&app.shell.view) + h * 0.5);
        /* The caret is two points wide at the run's height: the first ink in
         * that row starts at its x, and there is nothing else in the row. */
        for (px = cx + (int)x - 12; px < cx + (int)app.shell.canvas_w; px++) {
            yamd_rgba c = pixel_at(rgba, 800, px, py);
            if (same_ink(c, ink)) {
                if (found_at < 0) found_at = px;
                else extra++;
            } else if (found_at >= 0) {
                break;
            }
        }
        if (found_at != cx + (int)x || extra < 1 || extra > 4)
            yamd_test_note("caret at x=%.1f (canvas x %d): ink found at %d, %d more pixels", x, cx,
                           found_at, extra);
        YAMD_CHECK_INT(found_at, cx + (int)x);
        YAMD_CHECK(extra >= 1 && extra <= 4);
        /* And nothing to the left of it: the caret is the first ink on the
         * line, at the offset the model put it. */
        YAMD_CHECK(same_ink(pixel_at(rgba, 800, cx + (int)x - 6, py), page));
        free(rgba);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-024: the two directions are inverses. For every byte of a plain
 * document, asking where the caret is and then what a click there means must
 * give that byte back - and a click half a character to the right of a boundary
 * belongs to the next character, which is the rule every text field uses. */
/* TC-WYS-024: the two directions are inverses. For every byte of a plain
 * document, asking where the caret is and then what a click there means must
 * give that byte back - except where several bytes share one point, which the
 * renderer does make: a wrap drops the space it broke at, and a blank line has
 * no glyph at all. There a click may name any of the bytes at that point, so the
 * case asks two weaker but still falsifiable things: the bytes between the two
 * answers are whitespace, and the caret of the byte that came back is exactly
 * where the click was. */
static void case_click_round_trip(void) {
    static const char *const docs[] = {
        "hello world\n",
        "one line, no wrap\n\nsecond block here\n",
        "aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp qqqq\n"
    };
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    int d;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (d = 0; d < (int)(sizeof docs / sizeof docs[0]); d++) {
        yamd_doc_view view;
        size_t len = strlen(docs[d]), at;
        int bad = 0;
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, docs[d], len), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);
        for (at = 0; at <= len; at++) {
            double x = 0.0, y = 0.0, h = 0.0;
            size_t back = (size_t)-1;
            int shared = 0;
            if (yamd_doc_view_caret(&view, at, &x, &y, &h) != 0) continue;
            if (yamd_doc_view_hit(&view, x, y + h * 0.5, &back) != 0) continue;
            if (back != at) {
                size_t lo = at < back ? at : back, hi = at < back ? back : at, k;
                shared = 1;
                for (k = lo; k < hi; k++) {
                    unsigned char c = (unsigned char)docs[d][k];
                    if (c != ' ' && c != '\n' && c != '\r' && c != '\t') shared = 0;
                }
                if (shared) {
                    double bx = 0.0, by = 0.0, bh = 0.0;
                    if (yamd_doc_view_caret(&view, back, &bx, &by, &bh) != 0 || bx != x || by != y)
                        shared = 0;
                }
            }
            if (!shared && back != at) {
                if (!bad)
                    yamd_test_note("doc %d: caret of %u is at %.2f,%.2f; clicking there says %u", d,
                                   (unsigned)at, x, y, (unsigned)back);
                bad++;
            }
        }
        YAMD_CHECK_INT(bad, 0);
        yamd_doc_view_free(&view);
    }
    yamd_ui_destroy(ui);
}

/* TC-WYS-025: up and down move by what the reader sees. In the rendered view
 * that is a line of the layout, so the second line of a wrapped paragraph is one
 * step and the column is kept as far as the line allows - the same rule every
 * text field uses, and the reason the goal lives in the view. */
static void case_move_line(void) {
    const char *para =
        "aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii jjjj kkkk llll mmmm nnnn oooo pppp "
        "qqqq rrrr ssss tttt uuuu vvvv wwww xxxx yyyy zzzz";
    char doc[512];
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    size_t at = 0;
    double x0 = 0.0, y0 = 0.0, h0 = 0.0, x1 = 0.0, y1 = 0.0, h1 = 0.0;
    double step, xa, ya, ha, xb, yb, hb;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    snprintf(doc, sizeof doc, "%s\n\nsecond block\n", para);
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, doc, strlen(doc)), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);
    step = (double)view.layout.font_size * (double)view.layout.line_height;
    YAMD_CHECK(step > 0.0);

    /* Down from the first character: the next *display* line of the same
     * paragraph, at its start (the goal column is 0). */
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_move_line(&view, 0, 1, &at), 0);
    YAMD_CHECK(at > 0 && at < strlen(para));
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, at, &x1, &y1, &h1), 0);
    YAMD_CHECK_NEAR(y1 - y0, step, 0.51);
    YAMD_CHECK_NEAR(x1, x0, 0.01);

    /* Up from the first line of the document: nothing above, and the caret does
     * not wander to the end of the line or to another block. */
    {
        size_t same = 0;
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, 0, -1, &same), 1);
        YAMD_CHECK_INT((int)same, 0);
    }

    /* Back up: the goal column (0) takes it to the first character again. */
    YAMD_CHECK_INT(yamd_doc_view_move_line(&view, at, -1, &at), 0);
    YAMD_CHECK_INT((int)at, 0);

    /* From the middle of a long line, down keeps the column: the offset lands on
     * a boundary whose x is within one character of where it was. The bound is a
     * whole em, not a few of them - the failure this catches is "the caret went
     * to the start or the end of the line", which is hundreds of points. */
    {
        size_t mid = 48;
        double em = (double)view.layout.font_size;
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, mid, &xa, &ya, &ha), 0);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, mid, 1, &at), 0);
        YAMD_CHECK(at != mid);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, at, &xb, &yb, &hb), 0);
        YAMD_CHECK_NEAR(yb - ya, step, 0.51);
        if (xb - xa < -1.0 || xb - xa > em)
            yamd_test_note("mid-line move: x %.1f -> %.1f (one em is %.1f)", xa, xb, em);
        YAMD_CHECK(xb - xa >= -1.0 && xb - xa <= em);
    }

    /* The column is a *column*, not a count of points that happens to fit: with
     * two lines of the same width per character, moving down from the fifth
     * character must land on the fifth character, exactly. (No fonts are loaded
     * here, so every ASCII character advances by the same amount and the answer
     * does not depend on a face.) */
    {
        yamd_doc_view v2;
        yamd_doc_view_init(&v2);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&v2, "abcdefghij\n\n1234567890\n", 23), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&v2, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&v2, 4, 1, &at), 0);
        YAMD_CHECK_INT((int)at, 16); /* 12 is "123..." , plus four characters */
        YAMD_CHECK_INT(yamd_doc_view_move_line(&v2, at, -1, &at), 0);
        YAMD_CHECK_INT((int)at, 4);
        yamd_doc_view_free(&v2);
    }

    /* Up from a later block goes to the block just above, not to the top of the
     * screen: the nearest line above may be in the last block that has one. */
    {
        yamd_doc_view v3;
        size_t p2 = 0, p3 = 0, p4 = 0;
        const char *doc3 = "first\n\nsecond here\n\nthird here\n\nfourth here\n";
        yamd_doc_view_init(&v3);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&v3, doc3, strlen(doc3)), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&v3, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);
        p2 = (size_t)(strstr(doc3, "second") - doc3);
        p3 = (size_t)(strstr(doc3, "third") - doc3);
        p4 = (size_t)(strstr(doc3, "fourth") - doc3);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&v3, p4, -1, &at), 0);
        if (at != p3) yamd_test_note("up from the fourth block gave %u, wanted %u", (unsigned)at,
                                     (unsigned)p3);
        YAMD_CHECK_INT((int)at, (int)p3);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&v3, at, -1, &at), 0);
        YAMD_CHECK_INT((int)at, (int)p2);
        yamd_doc_view_free(&v3);
    }

    /* The end of the document: nowhere to go, and nothing moves. */
    {
        size_t end = strlen(doc), back = end;
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, end, 1, &back), 1);
        YAMD_CHECK_INT((int)back, (int)end);
    }

    /* A click forgets the column: the next vertical move starts from where the
     * reader pointed, not from the goal of the previous walk. */
    {
        double cx = 0.0, cy = 0.0, ch = 0.0;
        size_t far = 0;
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, 60, &cx, &cy, &ch), 0);
        YAMD_CHECK_INT(yamd_doc_view_hit(&view, cx, cy + ch * 0.5, &far), 0);
        YAMD_CHECK_INT((int)far, 60);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, far, 1, &at), 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, at, &xb, &yb, &hb), 0);
        YAMD_CHECK(xb < cx + 1.0); /* it did not keep a stale goal further right */
    }

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* TC-WYS-026: HOME, END and the page keys in the rendered view.
 *
 * A "line" is the line the reader sees: the display line the caret's box is in.
 * On a wrapped paragraph that is not the paragraph, so END must stop at the
 * line's right edge and not at the end of the block, and HOME at the column's
 * left edge - which is the margin, whatever the line's first marker is.
 *
 * A page is a screenful of those lines: on a document of one-line paragraphs,
 * where every line box is one step tall, the page is exactly `height / step - 1`
 * paragraphs down, and back up again by the same number. The app routes the
 * keys by view, so END there is the line's end and Ctrl+END the document's. */
static void case_render_home_page(void) {
    /* FR-FIND-006 */
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    char text[4096];
    size_t used = 0, p[60];
    size_t at = 0;
    int i, n;
    double step;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (i = 0; i < 60; i++) {
        p[i] = used;
        used += (size_t)snprintf(text + used, sizeof text - used, "para %03d\n\n", i);
    }
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, text, used), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);

    step = (double)view.layout.font_size * (double)view.layout.line_height;
    n = (int)(view.height / step) - 1;
    YAMD_CHECK_INT(n, 10);
    YAMD_CHECK_INT(yamd_doc_view_page(&view, p[0], 1, &at), 0);
    YAMD_CHECK_INT((int)at, (int)p[n]);
    YAMD_CHECK_INT(yamd_doc_view_page(&view, at, -1, &at), 0);
    YAMD_CHECK_INT((int)at, (int)p[0]);
    /* Both ends of the document: nowhere to go, and it says so. */
    at = p[0];
    YAMD_CHECK_INT(yamd_doc_view_page(&view, p[0], -1, &at), 1);
    YAMD_CHECK_INT(yamd_doc_view_page(&view, p[59], 1, &at), 1);
    yamd_doc_view_free(&view);

    /* A wrapped paragraph: HOME and END are its display lines' ends. */
    {
        char para[1024];
        size_t len = 0, mid = 0, line2 = 0;
        double x0 = 0.0, y0 = 0.0, h0 = 0.0;
        double xm = 0.0, ym = 0.0, hm = 0.0;
        double x1 = 0.0, y1 = 0.0, h1 = 0.0;
        size_t next = 0;
        int k;

        for (k = 0; k < 30; k++)
            len += (size_t)snprintf(para + len, sizeof para - len, "word%02d ", k);
        len += (size_t)snprintf(para + len, sizeof para - len, "\n");
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, para, len), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 8.0f, 8.0f, 384.0f, 284.0f), 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x0, &y0, &h0), 0);
        /* The first character of the second display line. */
        for (mid = 1; mid < len; mid++) {
            if (para[mid] == ' ') continue;
            if (yamd_doc_view_caret(&view, mid, &xm, &ym, &hm) == 0 && ym > y0 + 1.0) break;
        }
        YAMD_CHECK(mid < len && ym > y0 + 1.0);
        if (!(mid < len && ym > y0 + 1.0)) {
            yamd_doc_view_free(&view);
            yamd_ui_destroy(ui);
            return;
        }
        /* END: the same display line, to the right of the margin, and nothing
         * on that line is further right. */
        YAMD_CHECK_INT(yamd_doc_view_move_to(&view, mid, 1, &line2), 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, line2, &x1, &y1, &h1), 0);
        YAMD_CHECK_NEAR(y1, ym, 0.01);
        YAMD_CHECK(x1 > 24.0 + 1.0);
        if (yamd_doc_view_step(&view, line2, 1, &next) == 0) {
            double nx = 0.0, ny = 0.0, nh = 0.0;
            YAMD_CHECK_INT(yamd_doc_view_caret(&view, next, &nx, &ny, &nh), 0);
            YAMD_CHECK(ny > y1 + 0.5);
        }
        /* HOME: back to the margin, still on that line. */
        YAMD_CHECK_INT(yamd_doc_view_move_to(&view, line2, 0, &line2), 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, line2, &x1, &y1, &h1), 0);
        YAMD_CHECK_NEAR(y1, ym, 0.01);
        YAMD_CHECK_NEAR(x1, 24.0, 0.01);
        /* At the first byte the document's start already is the line's start. */
        YAMD_CHECK_INT(yamd_doc_view_move_to(&view, 0, 0, &line2), 1);
        yamd_doc_view_free(&view);
    }

    /* The app's routing by view: END is the line, Ctrl+END the document. */
    {
        yamd_ui *aui = yamd_ui_create(800, 600, 1.0f);
        yamd_app app;
        const char *doc = "first\n\nsecond here\n";
        YAMD_CHECK(aui != NULL);
        if (aui) {
            yamd_app_init(&app);
            YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, strlen(doc)), 1);
            app.doc.caret = app.doc.anchor = 7;
            for (i = 0; i < 2; i++) {
                yamd_ui_begin(aui, 1.0f / 60.0f);
                (void)yamd_app_frame(&app, aui);
                yamd_ui_end(aui);
            }
            cui_input_key(yamd_ui_ctx(aui), CUI_KEY_END, true, 0);
            yamd_ui_begin(aui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, aui);
            yamd_ui_end(aui);
            YAMD_CHECK_INT((int)app.doc.caret, 18);
            cui_input_key(yamd_ui_ctx(aui), CUI_KEY_HOME, true, 0);
            yamd_ui_begin(aui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, aui);
            yamd_ui_end(aui);
            YAMD_CHECK_INT((int)app.doc.caret, 7);
            cui_input_key(yamd_ui_ctx(aui), CUI_KEY_END, true, CUI_MOD_CTRL);
            yamd_ui_begin(aui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, aui);
            yamd_ui_end(aui);
            YAMD_CHECK_INT((int)app.doc.caret, (int)app.doc.len);
            yamd_app_free(&app);
            yamd_ui_destroy(aui);
        }
    }
    yamd_ui_destroy(ui);
}

/* TC-WYS-027: a caret scrolled out of the rendered view is not painted into
 * the canvas image. The overlay fills relative to the scroll offset and the
 * canvas clips, so a bar whose top is six points above the viewport leaves its
 * bottom rows at the top edge - the same sliver the source view drew, which the
 * reader saw as a dot. The caret's column at the top of the canvas stays the
 * page background. */
static void case_render_caret_offscreen(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char doc[2048];
    size_t used = 0, target = 0;
    double x = 0.0, y = 0.0, h = 0.0, scroll;
    const yamd_canvas *canvas;
    yamd_rgba page;
    int i, k, px = 0, py, ink = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    /* Tall enough to scroll, with the caret on a paragraph in the middle. */
    for (k = 0; k < 40; k++) {
        if (k == 10) target = used;
        used += (size_t)snprintf(doc + used, sizeof doc - used, "para %03d\n\n", k);
    }
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, used), 1);
    app.doc.caret = app.doc.anchor = target;
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(app.shell.render, 1);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, target, &x, &y, &h), 0);
    YAMD_CHECK(h > 4.0);
    YAMD_CHECK(y > 100.0);

    /* Six points more than the caret's top: its first six points are above the
     * viewport, the rest of the bar is inside it. The wheel would not undo this
     * (it does not move the caret); neither may the caret's own follow. */
    scroll = y + 6.0;
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, scroll), 0);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), scroll, 0.5);

    page = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_BACKGROUND);
    px = (int)x;
    canvas = yamd_doc_view_canvas(&app.shell.view);
    YAMD_CHECK(canvas != NULL);
    if (canvas) {
        for (py = 0; py < 4; py++) {
            const unsigned char *p =
                canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)px) * 4u;
            if (p[0] != page.r || p[1] != page.g || p[2] != page.b) ink++;
        }
        if (ink) yamd_test_note("caret column %d, top rows: %d not background", px, ink);
        YAMD_CHECK_INT(ink, 0);
    }

    /* And the bar is still painted when the line is inside the view: the guard
     * must not be a blanket "no caret in the rendered view". */
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, y - 4.0), 0);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    canvas = yamd_doc_view_canvas(&app.shell.view);
    if (canvas) {
        int ink2 = 0;
        for (py = 10; py < 10 + (int)h - 8; py++) {
            const unsigned char *p =
                canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)px) * 4u;
            if (p[0] != page.r || p[1] != page.g || p[2] != page.b) ink2++;
        }
        YAMD_CHECK(ink2 > 4);
    }

    /* And the other half of the promise: the caret scrolled out of view, Down
     * on the last line has nowhere to move and still brings the view back. */
    app.doc.caret = app.doc.anchor = (size_t)(strstr(doc, "para 039") - doc);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 0.0), 0);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), 0.0, 0.01);
    k = yamd_doc_view_block_count(&app.shell.view) - 1;
    YAMD_CHECK(yamd_doc_view_block_top(&app.shell.view, k) > (double)app.shell.canvas_h);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 0.0);
    YAMD_CHECK(yamd_doc_view_block_top(&app.shell.view, k) <
                yamd_doc_view_scroll_y(&app.shell.view) + (double)app.shell.canvas_h);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-028: the selection in the rendered view. Shift+Right walks the
 * visible caret positions (five presses over "hello", skipping nothing and
 * landing after the 'o'), leaving the anchor at the start; and the highlight is
 * painted behind the ink in the selection colour, only between the first and
 * the last selected glyph. Without a selection there is no highlight at all. */
static void case_render_selection(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *doc = "hello world\n\nsecond line\n";
    size_t a, b;
    double x0 = 0.0, y0 = 0.0, h0 = 0.0, x1 = 0.0, y1 = 0.0, h1 = 0.0;
    yamd_rgba sel, ink;
    const yamd_canvas *canvas;
    int i, px, py, inside, outside, anywhere;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, strlen(doc)), 1);
    app.doc.caret = app.doc.anchor = 0;
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(app.shell.render, 1);
    sel = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_SELECTION_BACKGROUND);

    /* No selection: no pixel of the selection colour anywhere. */
    canvas = yamd_doc_view_canvas(&app.shell.view);
    YAMD_CHECK(canvas != NULL);
    anywhere = 0;
    if (canvas) {
        for (py = 0; py < canvas->height; py++)
            for (px = 0; px < canvas->width; px++) {
                const unsigned char *p =
                    canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)px) * 4u;
                if (p[0] == sel.r && p[1] == sel.g && p[2] == sel.b) anywhere++;
            }
        YAMD_CHECK_INT(anywhere, 0);
    }

    /* Shift+Right five times: "hello" is selected, anchor at 0. */
    for (i = 0; i < 5; i++) {
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, CUI_MOD_SHIFT);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 5);
    YAMD_CHECK_INT((int)app.doc.anchor, 0);

    /* Shift+Down extends onto the next paragraph: the anchor stays, the caret
     * is in the second block. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_DOWN, true, CUI_MOD_SHIFT);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK_INT((int)app.doc.anchor, 0);
    YAMD_CHECK(app.doc.caret > 12);

    /* Back to the first line only, and look at the pixels. */
    app.doc.caret = 5;
    app.doc.anchor = 0;
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 0, &x0, &y0, &h0), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 5, &x1, &y1, &h1), 0);
    YAMD_CHECK_NEAR(y0, y1, 0.01);
    YAMD_CHECK(x1 > x0 + 10.0);
    canvas = yamd_doc_view_canvas(&app.shell.view);
    inside = 0;
    outside = 0;
    if (canvas) {
        int top = (int)(y0 - yamd_doc_view_scroll_y(&app.shell.view));
        ink = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_TEXT);
        for (py = top; py < top + (int)h0; py++) {
            if (py < 0 || py >= canvas->height) continue;
            for (px = 0; px < canvas->width; px++) {
                const unsigned char *p =
                    canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)px) * 4u;
                if (!(p[0] == sel.r && p[1] == sel.g && p[2] == sel.b)) continue;
                if (px >= (int)x0 && px <= (int)x1) inside++;
                else outside++;
            }
        }
        if (inside == 0) yamd_test_note("no selection pixel between x %.1f and %.1f", x0, x1);
        YAMD_CHECK(inside > 20);
        YAMD_CHECK_INT(outside, 0);
        /* The ink is still on top: some pixel inside the span is text, not the
         * highlight. */
        {
            int text_px = 0;
            for (py = top; py < top + (int)h0 && py < canvas->height; py++) {
                if (py < 0) continue;
                for (px = (int)x0; px <= (int)x1 && px < canvas->width; px++) {
                    const unsigned char *p =
                        canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)px) * 4u;
                    if (p[0] == ink.r && p[1] == ink.g && p[2] == ink.b) text_px++;
                }
            }
            YAMD_CHECK(text_px > 0);
        }
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void frame_only(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void wys_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

/* The shown markers of a block: the runs carrying YAMD_FONT_MARK, their text
 * copied out (up to eight) and how many there are. */
static int mark_runs(const yamd_box *box, char texts[8][16], int *count) {
    const yamd_box *child;
    if (!box) return 0;
    if (box->type == YAMD_BOX_RUN && (box->style & YAMD_FONT_MARK) && box->text) {
        if (*count < 8) {
            size_t n = strlen(box->text);
            if (n > 15) n = 15;
            memcpy(texts[*count], box->text, n);
            texts[*count][n] = '\0';
        }
        (*count)++;
    }
    for (child = box->first_child; child; child = child->next) mark_runs(child, texts, count);
    return *count;
}

static const yamd_box *find_mark_run(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == YAMD_BOX_RUN && (box->style & YAMD_FONT_MARK)) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = find_mark_run(child);
        if (hit) return hit;
    }
    return NULL;
}

/* TC-WYS-029: the marker expansion (docs/03 §3.5, loop 4). A marker is shown
 * while the caret is inside the node it belongs to - before the bold text,
 * inside it, or right after it - as a run of its own source bytes in the muted
 * ink, and the caret can stand inside it and step through it one character at a
 * time. Away from the node the markers are hidden again and the text starts at
 * the margin. The theme gives the marker run the muted token, not the text
 * ink. */
static void case_marker_expand(void) {
    /* FR-WYS-001, FR-WYS-002 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *doc = "**bold** plain\n\n# Title\n";
    size_t len = strlen(doc), plain, title;
    char texts[8][16];
    int count;
    double x = 0.0, y = 0.0, h = 0.0;
    const yamd_box *block;
    yamd_rgba muted, body;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    plain = (size_t)(strstr(doc, "plain") - doc);
    title = (size_t)(strstr(doc, "Title") - doc);
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, len), 1);

    /* The caret at the start of the paragraph: the stars are shown. */
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    count = 0;
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(block != NULL);
    mark_runs(block, texts, &count);
    /* Both stars: the opening pair and the closing pair belong to the same
     * node, so a caret inside the node shows all of its markers. */
    if (count != 2 || strcmp(texts[0], "**") != 0 || strcmp(texts[1], "**") != 0)
        yamd_test_note("marks around bold: count %d, first '%s'", count, count ? texts[0] : "");
    YAMD_CHECK_INT(count, 2);
    YAMD_CHECK_STR(texts[0], "**");
    YAMD_CHECK_STR(texts[1], "**");
    /* Which ink: the theme's muted token, resolved through the run's own box. */
    muted = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_TEXT_MUTED);
    body = yamd_theme_color(&app.shell.view.theme, YAMD_THEME_TEXT);
    YAMD_CHECK(muted.r != body.r || muted.g != body.g || muted.b != body.b);
    {
        const yamd_box *run = find_mark_run(block);
        YAMD_CHECK(run != NULL);
        if (run) {
            yamd_rgba ink = yamd_theme_foreground(&app.shell.view.theme, run, YAMD_PLACE_BODY);
            YAMD_CHECK_INT(ink.r, muted.r);
            YAMD_CHECK_INT(ink.g, muted.g);
            YAMD_CHECK_INT(ink.b, muted.b);
        }
    }
    /* The bold text has moved right by the two stars' width: before the
     * expansion its caret was at the margin. */
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 2, &x, &y, &h), 0);
    YAMD_CHECK(x > 24.0 + 1.0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 0, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 24.0, 0.01);

    /* Right steps through the shown star: 0 -> 1 -> 2, and left comes back in. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, 0);
    wys_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_RIGHT, true, 0);
    wys_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_LEFT, true, 0);
    wys_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 1);

    /* Right after the word: the closing stars are shown too, and left steps
     * back into the text (not over the marker). */
    app.doc.caret = app.doc.anchor = 6;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    count = 0;
    mark_runs(yamd_doc_view_block_box(&app.shell.view, 0), texts, &count);
    YAMD_CHECK_INT(count, 2);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_LEFT, true, 0);
    wys_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 5);

    /* Away from the node: hidden, and the bold text is back at the margin. */
    app.doc.caret = app.doc.anchor = plain + 2;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    count = 0;
    mark_runs(yamd_doc_view_block_box(&app.shell.view, 0), texts, &count);
    YAMD_CHECK_INT(count, 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 2, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 24.0, 0.01);

    /* A heading's "# " is a marker of the heading: shown while the caret is in
     * the heading, hidden from the paragraph below. */
    app.doc.caret = app.doc.anchor = title + 1;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    count = 0;
    mark_runs(yamd_doc_view_block_box(&app.shell.view, 1), texts, &count);
    YAMD_CHECK_INT(count, 1);
    YAMD_CHECK_STR(texts[0], "# ");
    app.doc.caret = app.doc.anchor = plain + 1;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    count = 0;
    mark_runs(yamd_doc_view_block_box(&app.shell.view, 1), texts, &count);
    YAMD_CHECK_INT(count, 0);

    /* Typing inside the shown marker edits the source there: the caret can sit
     * between the stars and insert. */
    app.doc.caret = app.doc.anchor = 1;
    wys_frame(&app, ui);
    YAMD_CHECK(yamd_editor_text(&app.doc, "!", 1));
    wys_frame(&app, ui);
    YAMD_CHECK(strcmp(yamd_doc_text(&app.doc), "*!*" "bold** plain\n\n# Title\n") == 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}


/* The run of a layout box whose text is exactly `text`, for asserting the style
 * the reader sees. */
static const yamd_box *wys_find_run(const yamd_box *box, const char *text) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == YAMD_BOX_RUN && box->text && strcmp(box->text, text) == 0) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = wys_find_run(child, text);
        if (hit) return hit;
    }
    return NULL;
}

/* A window accelerator through the path main.c uses: the key goes to CUI, the
 * frame returns the command, the caller applies it. */
/* The strike shortcut is platform-specific in shell.c (Ctrl+Shift+` on the
 * Mac, Alt+Shift+5 elsewhere); tests must drive the binding the product
 * actually has, not one platform's key on all three. */
#if defined(__APPLE__)
#define WYS_STRIKE_KEY CUI_KEY_GRAVE
#define WYS_STRIKE_MODS (CUI_MOD_CTRL | CUI_MOD_SHIFT)
#else
#define WYS_STRIKE_KEY CUI_KEY_5
#define WYS_STRIKE_MODS (CUI_MOD_ALT | CUI_MOD_SHIFT)
#endif

static yamd_shell_command wys_accel(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    yamd_shell_command cmd;
    cui_input_key(yamd_ui_ctx(ui), key, true, mods);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

/* TC-WYS-030: typing inside a styled node (docs/06 TC-WYS-004). The source
 * markers keep their places and the new character is part of the node: the run
 * the layout draws still carries the bold bit and its range grew by the byte
 * typed. At the end of the content the same holds; after the closing marker
 * the new character is plain. Inline code keeps its mono bit the same way. */
static void case_style_input(void) {
    /* FR-WYS-001 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const yamd_box *block, *run;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold**", 8), 1);
    app.doc.caret = app.doc.anchor = 4; /* between "bo" and "ld" */
    wys_frame(&app, ui);
    wys_frame(&app, ui);

    /* Type inside: the stars stay at 0 and at the end, the text run is bold and
     * covers the new byte. */
    yamd_ui_push_text(ui, "x");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.len, 9);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**boxld**");
    YAMD_CHECK_INT((int)app.doc.caret, 5);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(block != NULL);
    run = wys_find_run(block, "boxld");
    if (!run) yamd_test_note("no bold run 'boxld' after typing inside");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 2);
        YAMD_CHECK_INT((int)run->src_end, 7);
    }

    /* At the end of the content (before the closing marker): still inside. */
    app.doc.caret = app.doc.anchor = 7;
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "y");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**boxldy**");
    YAMD_CHECK_INT((int)app.doc.caret, 8);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "boxldy");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 2);
        YAMD_CHECK_INT((int)run->src_end, 8);
    }

    /* After the closing marker: the new character is plain, in its own run. */
    app.doc.caret = app.doc.anchor = 10;
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "z");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**boxldy**z");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "z");
    if (!run) yamd_test_note("no plain run 'z' after the closing marker");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK((run->style & YAMD_FONT_BOLD) == 0);
        YAMD_CHECK_INT((int)run->src_start, 10);
    }

    /* Inline code: typing inside keeps the mono face and the backticks. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "`code`", 6), 1);
    app.doc.caret = app.doc.anchor = 3;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "X");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "`coXde`");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "coXde");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_MONO);
        YAMD_CHECK_INT((int)run->src_start, 1);
        YAMD_CHECK_INT((int)run->src_end, 6);
    }

    /* Italic too: "*it*" with the caret before the "t". */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "*it*", 4), 1);
    app.doc.caret = app.doc.anchor = 2;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "a");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "*iat*");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "iat");
    YAMD_CHECK(run != NULL);
    if (run) YAMD_CHECK(run->style & YAMD_FONT_ITALIC);

    /* At the start of the content (after the opening stars): also inside. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold**", 8), 1);
    app.doc.caret = app.doc.anchor = 2;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "a");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**abold**");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "abold");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 2);
        YAMD_CHECK_INT((int)run->src_end, 7);
    }

    /* Typing over a selection inside the node replaces the text and keeps the
     * style: the selected word is replaced, the markers stay. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold**", 8), 1);
    app.doc.anchor = 2;
    app.doc.caret = 6;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "X");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**X**");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "X");
    YAMD_CHECK(run != NULL);
    if (run) YAMD_CHECK(run->style & YAMD_FONT_BOLD);

    /* Ctrl+B with no selection arms bold input without writing bare `****`
     * into the source: the first typed text wraps cleanly as **b** and further
     * typing extends that bold run. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "xy\n", 3), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_only(&app, ui);
    {
        yamd_shell_command cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
        YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy\n");
    YAMD_CHECK_INT(app.doc.pending_bold, 1);
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "b");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "x**b**y\n");
    YAMD_CHECK_INT(app.doc.pending_bold, 0);
    YAMD_CHECK_INT((int)app.doc.caret, 4);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "c");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "x**bc**y\n");
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "bc");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 3);
        YAMD_CHECK_INT((int)run->src_end, 5);
    }
    (void)i;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-031: the inline commands (docs/06 TC-WYS-008, loop 9). Ctrl+B wraps
 * the selection in `**`, leaves the selection on the text, and pressing it again
 * removes the markers - the source goes back to what it was and the selection
 * with it. Ctrl+I and Ctrl+Shift+` do the same with their delimiters; an inline
 * code span whose content holds a backtick uses a double fence and the padding
 * space CommonMark strips, and unwrapping gives the exact content back. With no
 * selection the command inserts an empty pair and puts the caret between the
 * halves; pressing it again removes the empty pair; a caret inside an existing
 * style removes that style's markers. */
static void case_inline_commands(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_shell_command cmd;
    size_t a = 0, b = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a bold b\n", 9), 1);
    app.doc.anchor = 2;
    app.doc.caret = 6; /* "bold" */
    frame_only(&app, ui);

    /* Bold on: stars go in around the word, the selection covers the word. */
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a **bold** b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 4);
    YAMD_CHECK_INT((int)b, 8);
    YAMD_CHECK(app.doc.modified != 0);

    /* Bold off: the same command removes the markers and the selection is back
     * on the word where it started. */
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a bold b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 6);

    /* Italic, same two presses with a single star. */
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_ITALIC);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a *bold* b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 3);
    YAMD_CHECK_INT((int)b, 7);
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a bold b\n");

    /* Inline code on and off with Ctrl+Shift+`. */
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_CODE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a `bold` b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 3);
    YAMD_CHECK_INT((int)b, 7);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a bold b\n");

    /* Content with a backtick: the fence is two ticks and padded with one space
     * on each side; unwrapping returns exactly the original text. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a`b\n", 4), 1);
    app.doc.anchor = 0;
    app.doc.caret = 3;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "``a`b``\n");
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a`b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 3);

    /* Content that starts with a backtick takes a longer fence and the padding
     * space on both sides; unwrapping gives the original back. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "`x y\n", 5), 1);
    app.doc.anchor = 0;
    app.doc.caret = 2;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "`` `x `` y\n");
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "`x y\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 2);

    /* No selection: Ctrl+B toggles the bold-input state with no source edit;
     * pressing it again disarms the state. A caret next to `**` (outside the
     * content) never unwraps the adjacent bold word. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "xy\n", 3), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy\n");
    YAMD_CHECK_INT(app.doc.pending_bold, 1);
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy\n");
    YAMD_CHECK_INT(app.doc.pending_bold, 0);
    YAMD_CHECK_INT((int)app.doc.caret, 1);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold**\n", 9), 1);
    app.doc.caret = app.doc.anchor = 0; /* on the opening `*`, outside content */
    frame_only(&app, ui);
    YAMD_CHECK_INT(yamd_format_toggle_inline(&app.doc, YAMD_FORMAT_BOLD), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**bold**\n");
    YAMD_CHECK_INT(app.doc.pending_bold, 1);
    app.doc.pending_bold = 0;

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "xy\n", 3), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_only(&app, ui);
    /* Ctrl+I with no selection: one star on each side; again removes them. */
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "x**y\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy\n");

    /* A caret inside existing bold removes the markers and stays on the same
     * character of the text. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold** x\n", 11), 1);
    app.doc.caret = app.doc.anchor = 4; /* between "o" and "l" */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "bold x\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    /* And a selection that is the bold word removes the markers too. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "**bold** x\n", 11), 1);
    app.doc.anchor = 2;
    app.doc.caret = 6;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "bold x\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 0);
    YAMD_CHECK_INT((int)b, 4);

    /* The whole toggle is one undo step: undo puts the source back. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "**bold** x\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-032: heading commands (docs/06 TC-WYS-009, loop 10). Ctrl+1..6 set
 * the heading level of the block holding the caret; Ctrl+0 removes it (and the
 * same level twice is a no-op); only that block changes; the caret keeps its
 * place in the text, shifted by the marker's change; a code block is left
 * alone. */
static void case_heading_commands(void) {
    /* FR-WYS-010 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_shell_command cmd;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "Title\n\nBody\n", 12), 1);
    app.doc.caret = app.doc.anchor = 2; /* inside "Title" */
    frame_only(&app, ui);

    cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 4);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    /* Level 2 replaces the marker, moving the caret by one more byte. */
    cmd = wys_accel(&app, ui, CUI_KEY_2, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_2);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "## Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 5);

    /* The same level again changes nothing (the command still succeeds). */
    cmd = wys_accel(&app, ui, CUI_KEY_2, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_2);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "## Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 5);

    /* Levels 3 through 6, each replacing the marker and shifting the caret. */
    cmd = wys_accel(&app, ui, CUI_KEY_3, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_3);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "### Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    cmd = wys_accel(&app, ui, CUI_KEY_4, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_4);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "#### Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 7);
    cmd = wys_accel(&app, ui, CUI_KEY_5, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_5);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "##### Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);
    cmd = wys_accel(&app, ui, CUI_KEY_6, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_6);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "###### Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 9);

    /* Ctrl+0 makes it a paragraph again. */
    cmd = wys_accel(&app, ui, CUI_KEY_0, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PARAGRAPH);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    /* Already a paragraph: no change, and still not an error. */
    cmd = wys_accel(&app, ui, CUI_KEY_0, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Title\n\nBody\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* Only the block holding the caret changes: the second paragraph here. */
    app.doc.caret = app.doc.anchor = 8; /* inside "Body" (between B and o) */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Title\n\n# Body\n");
    YAMD_CHECK_INT((int)app.doc.caret, 10);

    /* A caret at the very start of the block: the marker goes before it and
     * the caret moves with the text. */
    app.doc.caret = app.doc.anchor = 0;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_2, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "## Title\n\n# Body\n");
    YAMD_CHECK_INT((int)app.doc.caret, 3);

    /* A new, empty document has no block for the parser to hand back, but making
     * its first line a heading is still the command's job: the marker goes in at
     * the line start and the caret lands after it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# ");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* A code block has no heading marker to rewrite: untouched. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "```\ncode\n```\n", 13), 1);
    app.doc.caret = app.doc.anchor = 5;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```\ncode\n```\n");
    YAMD_CHECK_INT((int)app.doc.caret, 5);

    /* Heading with Ctrl+0 on the code block is a no-op too. */
    cmd = wys_accel(&app, ui, CUI_KEY_0, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```\ncode\n```\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-033: the style commands inside a table cell. The cell is a leaf
 * block like a paragraph (its inlines are deferred like one), so the same
 * toggle finds the strong/emph/code node inside the cell, wraps the selected
 * text in place, and keeps the selection on the text; the table's pipes are
 * untouched and the cell still lays out as a bold run. A caret inside existing
 * bold in a cell unwraps it, and a heading command inside a table leaves the
 * table alone. A selection spanning several cells is TC-WYS-035. */
static void case_table_cell_styles(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| - | - |\n| c | d |\n";
    size_t tlen = strlen(table), a = 0, b = 0;
    yamd_shell_command cmd;
    const yamd_box *block, *run;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Bold on the "c" cell: only the cell's text gets the stars. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 22;
    app.doc.caret = 23;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| **c** | d |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 24);
    YAMD_CHECK_INT((int)b, 25);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "c");
    if (!run) yamd_test_note("no 'c' run in the table after bold");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 24);
        YAMD_CHECK_INT((int)run->src_end, 25);
    }

    /* Bold off: the source and the selection return to the cell text. */
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 22);
    YAMD_CHECK_INT((int)b, 23);

    /* Italic in the same cell. */
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_ITALIC);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| *c* | d |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 23);
    YAMD_CHECK_INT((int)b, 24);
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* Inline code in the same cell. */
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_CODE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| `c` | d |\n");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "c");
    YAMD_CHECK(run != NULL);
    if (run) YAMD_CHECK(run->style & YAMD_FONT_MONO);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* The second cell is its own leaf: bold there does not touch the first. */
    app.doc.anchor = 26;
    app.doc.caret = 27;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| c | **d** |\n");

    /* A caret inside existing bold in a cell removes the markers. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| **c** | d |\n", 15), 1);
    app.doc.caret = app.doc.anchor = 4; /* the "c" between the stars */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* No selection inside a cell: Ctrl+B arms bold input with no `****` in the
     * source; a second Ctrl+B disarms it at the same caret. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.caret = app.doc.anchor = 22;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(app.doc.pending_bold, 1);
    YAMD_CHECK_INT((int)app.doc.caret, 22);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(app.doc.pending_bold, 0);
    YAMD_CHECK_INT((int)app.doc.caret, 22);

    /* A heading command inside a cell has no heading block to rewrite. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.caret = app.doc.anchor = 22;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_1);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 22);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-034: strikethrough and link commands. Alt+Shift+5 toggles `~~` the
 * same way Ctrl+B toggles `**`: wrap the selection, keep it on the text, press
 * again to remove; an empty pair and a caret inside existing strike unwrap too.
 * Ctrl+K turns the selected text into `[text]()` and puts the caret in the
 * address part, so typing goes inside the parentheses; with no selection it
 * inserts `[]()` with the caret between the brackets; inside an existing link
 * it selects the address part without editing; all of it works inside a table
 * cell as well. */
static void case_strike_link(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| - | - |\n| c | d |\n";
    size_t tlen = strlen(table), a = 0, b = 0;
    yamd_shell_command cmd;
    const yamd_box *block, *run;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* --- Strikethrough ---------------------------------------------------- */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a word b\n", 9), 1);
    app.doc.anchor = 2;
    app.doc.caret = 6;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(cmd, YAMD_CMD_STRIKE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a ~~word~~ b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 4);
    YAMD_CHECK_INT((int)b, 8);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "word");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_STRIKE);
        YAMD_CHECK_INT((int)run->src_start, 4);
        YAMD_CHECK_INT((int)run->src_end, 8);
    }
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a word b\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 6);

    /* Empty pair at the caret, and the second press takes it out. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "xy\n", 3), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "x~~~~y\n");
    YAMD_CHECK_INT((int)app.doc.caret, 3);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "xy\n");
    YAMD_CHECK_INT((int)app.doc.caret, 1);

    /* A caret inside existing strike removes the markers. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "~~word~~\n", 9), 1);
    app.doc.caret = app.doc.anchor = 4;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "word\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* --- Link: selection creates [text]() and puts the caret in the URL ----- */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a word b\n", 9), 1);
    app.doc.anchor = 2;
    app.doc.caret = 6;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_K, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_LINK);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a [word]() b\n");
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    YAMD_CHECK_INT((int)app.doc.caret, 9); /* between "(" and ")" */
    YAMD_CHECK(app.doc.modified != 0);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "word");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_LINK);
        YAMD_CHECK_INT((int)run->src_start, 3);
        YAMD_CHECK_INT((int)run->src_end, 7);
    }

    /* Typing at that caret goes into the address part. */
    yamd_ui_push_text(ui, "https://x");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a [word](https://x) b\n");
    YAMD_CHECK_INT((int)app.doc.caret, 18);

    /* --- Link: no selection inserts []() with the caret in the brackets ----- */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "ab\n", 3), 1);
    app.doc.caret = app.doc.anchor = 1;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_K, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a[]()b\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    yamd_ui_push_text(ui, "T");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a[T]()b\n");
    YAMD_CHECK_INT((int)app.doc.caret, 3);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "T");
    YAMD_CHECK(run != NULL);
    if (run) YAMD_CHECK(run->style & YAMD_FONT_LINK);

    /* --- Link: inside an existing link, selects its address part ------------ */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "[word](url)\n", 12), 1);
    app.doc.caret = app.doc.anchor = 3; /* inside the label */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_K, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "[word](url)\n");
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 7);
    YAMD_CHECK_INT((int)b, 10);
    /* An empty address leaves a collapsed caret between the parentheses. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "[word]()\n", 10), 1);
    app.doc.caret = app.doc.anchor = 2;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_K, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);
    YAMD_CHECK_INT((int)app.doc.caret, 7); /* between "(" and ")" */

    /* --- Inside a table cell: strikethrough and link stay in the cell ------- */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 22;
    app.doc.caret = 23; /* "c" */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(cmd, YAMD_CMD_STRIKE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| ~~c~~ | d |\n");
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 22);
    YAMD_CHECK_INT((int)b, 23);

    cmd = wys_accel(&app, ui, CUI_KEY_K, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_LINK);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| [c]() | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26); /* inside the cell's parentheses */
    YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-035: a selection spanning several cells of one table formats each
 * cell's selected text in place, never the pipes or the separator row. A
 * second press removes the style from every cell again; a mixed selection
 * (one cell already styled, one not) ends up uniformly styled; cells that the
 * selection only partly covers get just the selected part wrapped; the
 * selection is mapped onto the new source (including its direction) and the
 * whole batch is one undo step. */
static void case_table_cross_cell_styles(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| - | - |\n| c | d |\n";
    size_t tlen = strlen(table), a = 0, b = 0;
    yamd_shell_command cmd;
    const yamd_box *block, *run;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Bold across two cells in one row: each cell gets its own pair. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 22;
    app.doc.caret = 27; /* "c | d" */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| **c** | **d** |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 24);
    YAMD_CHECK_INT((int)b, 33);
    YAMD_CHECK(app.doc.modified != 0);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    run = wys_find_run(block, "c");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 24);
        YAMD_CHECK_INT((int)run->src_end, 25);
    }
    run = wys_find_run(block, "d");
    YAMD_CHECK(run != NULL);
    if (run) {
        YAMD_CHECK(run->style & YAMD_FONT_BOLD);
        YAMD_CHECK_INT((int)run->src_start, 32);
        YAMD_CHECK_INT((int)run->src_end, 33);
    }
    /* One command, one undo step: the whole table and the selection return. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 22);
    YAMD_CHECK_INT((int)b, 27);

    /* Pressing again removes the style from every selected cell. */
    app.doc.anchor = 22;
    app.doc.caret = 27;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| **c** | **d** |\n");
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 22);
    YAMD_CHECK_INT((int)b, 27);

    /* Across rows: the header and the body cells are wrapped, the separator
     * row (which has no cells) and the pipes are untouched. */
    app.doc.anchor = 2;
    app.doc.caret = 27; /* "a" in the header through "d" in the body */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| **a** | **b** |\n| - | - |\n| **c** | **d** |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 4);
    YAMD_CHECK_INT((int)b, 41);

    /* Partial cells: only the selected part inside each cell is wrapped. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| ab | cd |\n| -- | -- |\n", 24), 1);
    app.doc.anchor = 3; /* "b" */
    app.doc.caret = 8;  /* through "c" */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a**b** | **c**d |\n| -- | -- |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 5);
    YAMD_CHECK_INT((int)b, 14);
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| ab | cd |\n| -- | -- |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 3);
    YAMD_CHECK_INT((int)b, 8);

    /* A selection that starts and ends on the pipes around a whole row still
     * formats exactly the two cells inside it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 20; /* the "|" starting the body row */
    app.doc.caret = 29;  /* the end of that row */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| **c** | **d** |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 20);
    YAMD_CHECK_INT((int)b, 37);

    /* Mixed state: the first cell is already bold, the second is not. The
     * command wraps only the unstyled cell so both are bold, then a second
     * press removes both. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| **a** | b |\n| --- | --- |\n", 28), 1);
    app.doc.anchor = 4;  /* the "a" inside its bold node */
    app.doc.caret = 11;  /* the plain "b" */
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| **a** | **b** |\n| --- | --- |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 4);
    YAMD_CHECK_INT((int)b, 13);
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
    YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
    YAMD_CHECK_INT((int)a, 2);
    YAMD_CHECK_INT((int)b, 7);

    /* A reversed selection stays reversed through both presses. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 27;
    app.doc.caret = 22;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| **c** | **d** |\n");
    YAMD_CHECK_INT((int)app.doc.anchor, 33);
    YAMD_CHECK_INT((int)app.doc.caret, 24);
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.anchor, 27);
    YAMD_CHECK_INT((int)app.doc.caret, 22);

    /* Italic, strikethrough and inline code go through the same batch path. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, tlen), 1);
    app.doc.anchor = 22;
    app.doc.caret = 27;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| *c* | *d* |\n");
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_I, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| ~~c~~ | ~~d~~ |\n");
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, WYS_STRIKE_KEY, WYS_STRIKE_MODS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| `c` | `d` |\n");
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_GRAVE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* A selection that touches no cell text at all (only a pipe) is a no-op. */
    app.doc.anchor = 20;
    app.doc.caret = 21;
    frame_only(&app, ui);
    cmd = wys_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.anchor, 20);
    YAMD_CHECK_INT((int)app.doc.caret, 21);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-006 / TC-WYS-007: the rendered view's Enter and Backspace rules
 * (docs/03 §3.6.1, §3.6.3). Each row of both tables is driven through the
 * real key path: the document is set, the caret placed, the key queued for the
 * frame, and the resulting source bytes plus the caret after the key are
 * asserted. A rule that leaves the wrong source shape (blank line missing,
 * heading marker kept, cell merged) fails even when a looser parse would still
 * produce a paragraph. */

#define EDIT_DOC(src, where)                                                      \
    do {                                                                          \
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);         \
        app.doc.caret = app.doc.anchor = (where);                                 \
        frame_only(&app, ui);                                                     \
    } while (0)

#define EDIT_ENTER(src, where, want, want_caret)                                  \
    do {                                                                          \
        EDIT_DOC(src, where);                                                     \
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);                         \
        frame_only(&app, ui);                                                     \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                            \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                    \
        YAMD_CHECK_INT((int)app.doc.anchor, (int)(want_caret));                   \
    } while (0)

#define EDIT_SHIFT_ENTER(src, where, want, want_caret)                            \
    do {                                                                          \
        EDIT_DOC(src, where);                                                     \
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 1, 0);                         \
        frame_only(&app, ui);                                                     \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                            \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                    \
        YAMD_CHECK_INT((int)app.doc.anchor, (int)(want_caret));                   \
    } while (0)

#define EDIT_BACKSPACE(src, where, want, want_caret)                              \
    do {                                                                          \
        EDIT_DOC(src, where);                                                     \
        yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);                     \
        frame_only(&app, ui);                                                     \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                            \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                    \
        YAMD_CHECK_INT((int)app.doc.anchor, (int)(want_caret));                   \
    } while (0)

#define EDIT_DELETE(src, where, want, want_caret)                                  \
    do {                                                                          \
        EDIT_DOC(src, where);                                                     \
        yamd_ui_push_key(ui, YAMD_UI_KEY_DELETE, 0, 0, 0);                        \
        frame_only(&app, ui);                                                     \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                            \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                    \
        YAMD_CHECK_INT((int)app.doc.anchor, (int)(want_caret));                   \
    } while (0)

#define EDIT_TAB(src, where, shift, want, want_caret)                             \
    do {                                                                          \
        EDIT_DOC(src, where);                                                     \
        yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, (shift), 0);                     \
        frame_only(&app, ui);                                                     \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                            \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                    \
        YAMD_CHECK_INT((int)app.doc.anchor, (int)(want_caret));                   \
    } while (0)

static void case_enter_rules(void) {
    /* FR-CODE-006, FR-MD-003, FR-WYS-009 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Paragraph, middle of a line: a blank line splits it into two. */
    EDIT_ENTER("abcdef\n", 3, "abc\n\ndef\n", 5);
    /* Paragraph end at the end of the document: one trailing break, not three. */
    EDIT_ENTER("abc\n", 3, "abc\n\n", 5);
    /* Paragraph end before another block: the new slot goes between them. */
    EDIT_ENTER("abc\n\ndef\n", 3, "abc\n\n\n\ndef\n", 5);
    /* Paragraph start: the caret stays before the break so typing fills the
     * new paragraph above. */
    EDIT_ENTER("abc\n", 0, "\n\nabc\n", 0);
    /* Inside a paragraph, at the embedded line break: that break becomes one
     * of the two, and the caret lands at the start of the second paragraph. */
    EDIT_ENTER("abc\ndef\n", 3, "abc\n\ndef\n", 5);
    EDIT_ENTER("abc\ndef\n", 4, "abc\n\ndef\n", 5);
    /* Heading: a new paragraph follows the heading, the heading stays. */
    EDIT_ENTER("# Title\n", 3, "# Title\n\n", 9);
    EDIT_ENTER("# Title\n\nbody\n", 3, "# Title\n\n\n\nbody\n", 9);

    /* The blank line after a block is a line the caret can be seen on. Enter at
     * the end of a heading (or a paragraph) at the end of the document writes a
     * blank line no parser block owns; the caret has to move down onto it, at
     * the spot where the next paragraph will be laid out - not stay drawn at
     * the end of the heading's own line, which made Enter look like a no-op. */
    {
        const yamd_box *box;
        double cx = 0.0, cy = 0.0, ch = 0.0, nx = 0.0, ny = 0.0, nh = 0.0;
        size_t out = 0, hit = 0;

        EDIT_DOC("# Title\n", 7);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n");
        YAMD_CHECK_INT((int)app.doc.caret, 9);
        box = yamd_doc_view_block_box(&app.shell.view, 0);
        YAMD_CHECK(box != NULL);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        if (box) {
            YAMD_CHECK(cy > box->y + box->h);
            YAMD_CHECK(yamd_doc_view_total_height(&app.shell.view) >
                       box->y + box->h + ch);
        }
        /* A click on the blank line lands at the document's end, Down from the
         * heading steps onto it and Up comes back to the heading. */
        YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, cx, cy + ch * 0.5, &hit), 0);
        YAMD_CHECK_INT((int)hit, 9);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&app.shell.view, 7, 1, &out), 0);
        YAMD_CHECK_INT((int)out, 9);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&app.shell.view, 9, -1, &out), 0);
        YAMD_CHECK(out >= 2 && out <= 7);
        /* Typing on that line puts the new paragraph where the caret was drawn. */
        yamd_ui_push_text(ui, "body");
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\nbody");
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &nx, &ny, &nh), 0);
        YAMD_CHECK_NEAR(ny, cy, 0.01);

        /* The same for an ordinary paragraph at the end of the document. */
        EDIT_DOC("abc\n", 3);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc\n\n");
        YAMD_CHECK_INT((int)app.doc.caret, 5);
        box = yamd_doc_view_block_box(&app.shell.view, 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        if (box) YAMD_CHECK(cy > box->y + box->h);
    }

    /* Lists: content end starts a sibling item; middle splits into two. */
    EDIT_ENTER("- one\n", 5, "- one\n- \n", 8);
    EDIT_ENTER("- abcd\n", 4, "- ab\n- cd\n", 7);
    /* Ordered list: the next number is incremented, not copied. */
    EDIT_ENTER("1. one\n", 6, "1. one\n2. \n", 10);
    /* A task item starts a new unchecked task, whether it is checked or not. */
    EDIT_ENTER("- [ ] todo\n", 10, "- [ ] todo\n- [ ] \n", 17);
    EDIT_ENTER("- [x] done\n", 10, "- [x] done\n- [ ] \n", 17);
    /* Empty item ends the list and leaves a paragraph slot. */
    EDIT_ENTER("- one\n- ", 8, "- one\n\n", 7);
    EDIT_ENTER("- ", 2, "", 0);
    /* Item with a sub-list: the new sibling goes after the whole item so the
     * sub-list keeps its indentation. */
    EDIT_ENTER("- parent\n  - child\n", 8, "- parent\n  - child\n- ", 21);

    /* Quotes: content end starts a new quoted paragraph; an empty quote line
     * ends the quote. */
    EDIT_ENTER("> quoted\n", 8, "> quoted\n>\n> \n", 13);
    EDIT_ENTER("> quoted\n> ", 11, "> quoted\n\n", 10);

    /* Code block: a new line inherits the previous line's indent. */
    EDIT_ENTER("```c\nint a;\n  int b;\n```\n", 20,
               "```c\nint a;\n  int b;\n  \n```\n", 23);
    /* Math block source area: a new source line. */
    EDIT_ENTER("$$\nx = 1\n$$\n", 8, "$$\nx = 1\n\n$$\n", 9);

    /* Shift+Enter is a hard break in text blocks and `<br>` inside a cell. */
    EDIT_SHIFT_ENTER("abcdef\n", 3, "abc  \ndef\n", 6);
    EDIT_SHIFT_ENTER("# Title\n", 3, "# T  \nitle\n", 6);
    EDIT_SHIFT_ENTER("| a | b |\n| - | - |\n| c | d |\n", 23,
                     "| a | b |\n| - | - |\n| c<br> | d |\n", 27);

    /* Table cells: Enter moves to the next row's cell without editing; from
     * the last row it appends an empty row and lands in the same column. */
    {
        const char *table = "| a | b |\n| - | - |\n| c | d |\n| e | f |\n";
        EDIT_DOC(table, 27);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
        YAMD_CHECK_INT((int)app.doc.caret, 36);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | b |\n| - | - |\n| c | d |\n| e | f |\n|  |  |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 45);
    }

    /* One undo step restores the source and the caret before the key. */
    EDIT_DOC("- one\n", 5);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n");
    YAMD_CHECK_INT((int)app.doc.caret, 5);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-021b: the rendered caret's geometry is an invariant of the whole
 * document, not just of the cases a table happens to list.
 *
 * 1. Sweeping every byte offset of a document, the caret exists at each offset
 *    and its y never moves back up: moving forward through the source moves
 *    down the page or stays on the same line. This is the property the
 *    trailing-blank-line bug broke (the caret after Enter stayed on the
 *    heading's line instead of moving to the new one).
 * 2. When an edit command the reader expects to see changes the document and
 *    puts the caret somewhere new - Enter makes a new line, Backspace removes a
 *    marker, a heading command rewrites the prefix, typing adds a character -
 *    the caret's drawn position must change too. An edit that alters the
 *    document while leaving the caret drawn exactly where it was is invisible
 *    to the reader, which is what made Enter at the end of a heading look
 *    broken. (Commands that leave the caret offset alone, like Delete on the
 *    next character, are not part of this property.) */
static void case_caret_properties(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_doc_view view;
    yamd_app app;
    static const char *docs[] = {
        "",
        "\n\n\n",
        "abc\n",
        "abc\n\n",
        "abc\n\n\n",
        "abc\n\n\n\ndef\n",
        "This is a fairly long paragraph that should wrap across several display lines in an eight hundred pixel wide window so that the sweep has multiple lines inside one block.\n",
        "# Title\n",
        "# Title\n\nbody text\n",
        "# Title\n\n\n\nbody\n",
        "- item one\n- item two\n",
        "1. first\n2. second\n",
        "- [ ] todo\n- [x] done\n",
        "> quoted line\n> second line\n",
        "```c\nint a = 1;\nint b = 2;\n```\n",
        "```c\nint a = 1;\n\nint b = 2;\n```\n",
        "$$\nx = 1\n$$\n",
        "| a | b |\n| - | - |\n| c | d |\n| e | f |\n",
        "para one\n\n## Heading two\n\n- list a\n- list b\n\n> quote\n\n```\ncode\n```\n\nlast para\n",
        "**bold** and *italic* and `code` and [link](https://example.com) text\n",
        "line one  \nline two\n",
        "---\n"
    };
    size_t d, off;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;

    for (d = 0; d < sizeof docs / sizeof docs[0]; d++) {
        size_t len = strlen(docs[d]), seen = 0;
        double prev_y = 0.0;
        int have_prev = 0;
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, docs[d], len), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 10.0f, 10.0f, 780.0f, 580.0f), 0);
        for (off = 0; off <= len; off++) {
            double x = 0.0, y = 0.0, h = 0.0;
            int rc = yamd_doc_view_caret(&view, off, &x, &y, &h);
            if (rc != 0) {
                yamd_test_note("doc#%zu has no caret at offset %zu (rc=%d)", d, off, rc);
                YAMD_CHECK_INT(rc, 0);
                break;
            }
            if (have_prev && y + 0.001 < prev_y) {
                yamd_test_note("doc#%zu offset %zu: caret y %.2f went back up from %.2f", d, off, y,
                               prev_y);
                YAMD_CHECK(y + 0.001 >= prev_y);
            }
            YAMD_CHECK(h > 0.0);
            prev_y = y;
            have_prev = 1;
            seen++;
        }
        YAMD_CHECK(seen == len + 1);
        yamd_doc_view_free(&view);
    }

    /* The caret must be seen to move for every edit that puts it somewhere new. */
    {
#define EDIT_GEOM_KEY(src, where, key, want, want_caret)                                \
    do {                                                                                \
        double bx_ = 0.0, by_ = 0.0, bh_ = 0.0, ax_ = 0.0, ay_ = 0.0, ah_ = 0.0;       \
        int rb_, ra_;                                                                   \
        EDIT_DOC(src, where);                                                           \
        frame_only(&app, ui);                                                           \
        rb_ = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx_, &by_, &bh_);     \
        yamd_ui_push_key(ui, key, 0, 0, 0);                                             \
        frame_only(&app, ui);                                                           \
        frame_only(&app, ui);                                                           \
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);                                  \
        YAMD_CHECK_INT((int)app.doc.caret, (int)(want_caret));                           \
        ra_ = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax_, &ay_, &ah_);     \
        YAMD_CHECK_INT(rb_, 0);                                                         \
        YAMD_CHECK_INT(ra_, 0);                                                         \
        YAMD_CHECK(fabs(ax_ - bx_) > 0.01 || fabs(ay_ - by_) > 0.01);                    \
    } while (0)

        yamd_shell_command cmd;
        double bx = 0.0, by = 0.0, bh = 0.0, ax = 0.0, ay = 0.0, ah = 0.0;
        int rb, ra;

        yamd_app_init(&app);
        /* Enter: at the end of each block kind, mid-paragraph, on an existing
         * trailing blank line, and on a brand-new empty document. */
        EDIT_GEOM_KEY("# Title\n", 7, YAMD_UI_KEY_ENTER, "# Title\n\n", 9);
        EDIT_GEOM_KEY("abc\n", 3, YAMD_UI_KEY_ENTER, "abc\n\n", 5);
        EDIT_GEOM_KEY("- one\n", 5, YAMD_UI_KEY_ENTER, "- one\n- \n", 8);
        EDIT_GEOM_KEY("> quoted\n", 8, YAMD_UI_KEY_ENTER, "> quoted\n>\n> \n", 13);
        EDIT_GEOM_KEY("```c\nint a;\n  int b;\n```\n", 20, YAMD_UI_KEY_ENTER,
                      "```c\nint a;\n  int b;\n  \n```\n", 23);
        EDIT_GEOM_KEY("abcdef\n", 3, YAMD_UI_KEY_ENTER, "abc\n\ndef\n", 5);
        EDIT_GEOM_KEY("abc\n\n", 5, YAMD_UI_KEY_ENTER, "abc\n\n\n", 6);
        EDIT_GEOM_KEY("", 0, YAMD_UI_KEY_ENTER, "\n", 1);
        /* Backspace removing a block marker. */
        EDIT_GEOM_KEY("# Title\n", 2, YAMD_UI_KEY_BACKSPACE, "Title\n", 0);
        EDIT_GEOM_KEY("- one\n", 2, YAMD_UI_KEY_BACKSPACE, "one\n", 0);
        /* Typing a character moves the caret past it. */
        EDIT_DOC("abc\n", 3);
        frame_only(&app, ui);
        rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
        yamd_ui_push_text(ui, "x");
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abcx\n");
        YAMD_CHECK_INT((int)app.doc.caret, 4);
        ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah);
        YAMD_CHECK_INT(rb, 0);
        YAMD_CHECK_INT(ra, 0);
        YAMD_CHECK(ax > bx + 0.01);

        /* A space at the end of a line is an edit too: the layout hangs it
         * instead of drawing a glyph, but the caret still moves one space
         * forward so typing whitespace never looks stuck. Two spaces move by
         * two space widths, and a whitespace-only paragraph moves as well. */
        {
            double sx = 0.0, sy = 0.0, sh = 0.0, tw = 0.0, ty = 0.0, th = 0.0;
            EDIT_DOC("abc\n", 3);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc \n");
            YAMD_CHECK_INT((int)app.doc.caret, 4);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(ax > bx + 0.01);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc  \n");
            YAMD_CHECK_INT((int)app.doc.caret, 5);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &sx, &sy, &sh);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(sx > ax + 0.01);

            EDIT_DOC("abc", 3);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc ");
            YAMD_CHECK_INT((int)app.doc.caret, 4);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(ax > bx + 0.01);

            EDIT_DOC("", 0);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), " ");
            YAMD_CHECK_INT((int)app.doc.caret, 1);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &tw, &ty, &th);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(tw > bx + 0.01);

            /* A blank paragraph line after Enter reserves no block: its hanging space
             * still moves the caret. */
            EDIT_DOC("abc\n\n", 5);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc\n\n ");
            YAMD_CHECK_INT((int)app.doc.caret, 6);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &tw, &ty, &th);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(tw > bx + 0.01);

            /* A heading's hidden prefix uses the same hanging-space mapping. */
            EDIT_DOC("# title\n", 7);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_text(ui, " ");
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# title \n");
            YAMD_CHECK_INT((int)app.doc.caret, 8);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &tw, &ty, &th);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(tw > bx + 0.01);
        }

        /* Heading commands rewrite the prefix and shift the text the caret sits in. */
        EDIT_DOC("Title\n", 2);
        frame_only(&app, ui);
        rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
        cmd = wys_accel(&app, ui, CUI_KEY_1, CUI_MOD_PRIMARY);
        YAMD_CHECK_INT(cmd, YAMD_CMD_HEADING_1);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n");
        YAMD_CHECK_INT((int)app.doc.caret, 4);
        ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah);
        YAMD_CHECK_INT(rb, 0);
        YAMD_CHECK_INT(ra, 0);
        YAMD_CHECK(ax > bx + 0.01);
        /* And Ctrl+0 reverses it: the caret goes back to where it was drawn. */
        cmd = wys_accel(&app, ui, CUI_KEY_0, CUI_MOD_PRIMARY);
        YAMD_CHECK_INT(cmd, YAMD_CMD_PARAGRAPH);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Title\n");
        YAMD_CHECK_INT((int)app.doc.caret, 2);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah), 0);
        YAMD_CHECK_NEAR(ax, bx, 0.01);
        YAMD_CHECK_NEAR(ay, by, 0.01);
#undef EDIT_GEOM_KEY
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-006c: documents with no block at all - a brand-new empty file, one
 * holding only newlines, or a paragraph followed by several blank lines - get
 * the block commands and Enter run over them. The parser hands back an empty
 * block list for the first two, so every command that looks for "the block at
 * the caret" has to have an answer: a heading goes in at the line start, the
 * inline/link commands decline without changing anything, and Enter adds a
 * line the caret is visibly drawn on. Undo restores the exact original. */
static void case_edge_documents(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    static const char *docs[] = {"", "\n", "\n\n\n"};
    size_t d;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    for (d = 0; d < sizeof docs / sizeof docs[0]; d++) {
        size_t len = strlen(docs[d]);
        size_t points[2];
        points[0] = 0;
        points[1] = len;
        for (i = 0; i < 2; i++) {
            size_t where = points[i], ls = where;
            char want[64];
            double bx = 0.0, by = 0.0, bh = 0.0, ax = 0.0, ay = 0.0, ah = 0.0;
            int rb, ra;

            yamd_doc_set_text(&app.doc, docs[d], len);
            app.doc.caret = app.doc.anchor = where;
            frame_only(&app, ui);
            frame_only(&app, ui);

            /* Inline and link commands have no leaf to wrap on a blank document. */
            YAMD_CHECK_INT(yamd_format_toggle_inline(&app.doc, YAMD_FORMAT_BOLD), 0);
            YAMD_CHECK_INT(yamd_format_link(&app.doc), 0);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), docs[d]);
            YAMD_CHECK_INT((int)app.doc.caret, (int)where);

            /* Removing a heading on a document that has none is a no-op. */
            YAMD_CHECK_INT(yamd_format_heading(&app.doc, 0), 0);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), docs[d]);

            /* Making the blank line a heading puts the marker at its start. */
            while (ls > 0 && docs[d][ls - 1] != '\n') ls--;
            snprintf(want, sizeof want, "%.*s# %s", (int)ls, docs[d], docs[d] + ls);
            YAMD_CHECK_INT(yamd_format_heading(&app.doc, 1), 1);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);
            YAMD_CHECK_INT((int)app.doc.caret, (int)(ls + 2));
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_INT(yamd_doc_view_block_count(&app.shell.view), 1);
            YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), docs[d]);
            YAMD_CHECK_INT((int)app.doc.caret, (int)where);

            /* Enter adds a newline at the caret and the caret is drawn one line
             * lower than it was. */
            yamd_doc_set_text(&app.doc, docs[d], len);
            app.doc.caret = app.doc.anchor = where;
            frame_only(&app, ui);
            frame_only(&app, ui);
            rb = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh);
            yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
            frame_only(&app, ui);
            frame_only(&app, ui);
            YAMD_CHECK_INT((int)app.doc.len, (int)len + 1);
            YAMD_CHECK_INT((int)app.doc.caret, (int)where + 1);
            ra = yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah);
            YAMD_CHECK_INT(rb, 0);
            YAMD_CHECK_INT(ra, 0);
            YAMD_CHECK(ay > by + bh * 0.5);
        }
    }
    /* A paragraph followed by more than one blank line: the first and last
     * blank line sit on different display lines, a click on the last lands at
     * the document's end, and Enter adds a line the caret visibly moves down
     * onto. */
    {
        double x = 0.0, y1 = 0.0, y2 = 0.0, y3 = 0.0, h = 0.0, h2 = 0.0, h3 = 0.0;
        size_t hit = 0;
        yamd_doc_set_text(&app.doc, "abc\n\n\n", 6);
        app.doc.caret = app.doc.anchor = 5;
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 4, &x, &y1, &h), 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 5, &x, &y2, &h2), 0);
        YAMD_CHECK(y2 > y1 + h * 0.5);
        YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, x, y2 + h2 * 0.5, &hit), 0);
        YAMD_CHECK_INT((int)hit, 6);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        frame_only(&app, ui);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc\n\n\n\n");
        YAMD_CHECK_INT((int)app.doc.caret, 6);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y3, &h3), 0);
        YAMD_CHECK(y3 > y2 + h2 * 0.5);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_backspace_rules(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Heading line start with nothing above: the marker goes and it becomes a
     * paragraph. */
    EDIT_BACKSPACE("# Title\n", 2, "Title\n", 0);
    /* Heading line start with a paragraph above: it joins that paragraph and
     * loses the heading marker. */
    EDIT_BACKSPACE("prev\n\n# Title\n", 8, "prevTitle\n", 4);
    /* Paragraph line start: join with the previous paragraph, and inside a
     * paragraph join with the previous line. */
    EDIT_BACKSPACE("abc\n\ndef\n", 5, "abcdef\n", 3);
    EDIT_BACKSPACE("abc\ndef\n", 4, "abcdef\n", 3);
    /* List item line start: drop the marker (bullet, number, task box). The
     * second item of a list also gets its own paragraph break. */
    EDIT_BACKSPACE("- one\n", 2, "one\n", 0);
    EDIT_BACKSPACE("1. one\n", 3, "one\n", 0);
    EDIT_BACKSPACE("- [ ] todo\n", 6, "todo\n", 0);
    EDIT_BACKSPACE("- one\n- two\n", 8, "- one\n\ntwo\n", 7);
    /* Blockquote line start: drop the quote marker. */
    EDIT_BACKSPACE("> quoted\n", 2, "quoted\n", 0);
    /* An empty code input box retracts as a whole: Backspace at its fence
     * boundary removes the block and collapses the separator line. */
    EDIT_BACKSPACE("```\n\n```\n", 4, "", 0);
    EDIT_BACKSPACE("```\n\n```\n", 5, "", 0);
    EDIT_BACKSPACE("hello\n\n```\n\n```\n", 11, "hello\n", 6);
    EDIT_BACKSPACE("```\n\n```\n\nafter\n", 4, "after\n", 0);
    EDIT_BACKSPACE("hello\n\n```\n\n```\n\nafter\n", 11, "hello\n\nafter\n", 7);
    /* A block with code keeps its boundary: first the content goes, then the
     * empty box itself. */
    EDIT_BACKSPACE("```\nx\n```\n", 5, "```\n\n```\n", 4);
    EDIT_BACKSPACE("```\nx\n```\n", 4, "```\nx\n```\n", 4);
    /* A pair of delimiters with nothing between them goes together, whatever
     * style it is. */
    EDIT_BACKSPACE("a **** b\n", 4, "a  b\n", 2);
    EDIT_BACKSPACE("a `` b\n", 3, "a  b\n", 2);

    /* Table cell: Backspace deletes the previous character but never crosses
     * the cell edge; an empty cell is a no-op. */
    {
        const char *table = "| a | b |\n| - | - |\n| c | d |\n";
        EDIT_DOC(table, 23);
        yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n|  | d |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 22);
        yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n|  | d |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 22);
    }

    /* Not at a structural boundary: an ordinary character deletion. */
    EDIT_BACKSPACE("abc\n", 2, "ac\n", 1);

    /* One undo step restores the source and the caret before the key. */
    EDIT_DOC("prev\n\n# Title\n", 8);
    yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "prev\n\n# Title\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-007b: Delete is the mirror image of Backspace (docs/03 §3.6.3).
 * At the end of a block it merges with the block after it (a heading absorbed
 * into a paragraph loses its marker); inside a list item it merges the next
 * item; inside a quote it joins the next quoted line; a table cell never
 * crosses its edge in either direction; mid-line it is a plain character
 * deletion. */
static void case_delete_rules(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Paragraph: join the next source line, and merge the next block. */
    EDIT_DELETE("abc\ndef\n", 3, "abcdef\n", 3);
    EDIT_DELETE("abc\n\ndef\n", 3, "abcdef\n", 3);
    /* A heading absorbed into the previous paragraph loses its marker. */
    EDIT_DELETE("abc\n\n# Title\n", 3, "abcTitle\n", 3);
    /* A heading at its end absorbs the next paragraph but keeps its style;
     * a following heading loses its own marker. */
    EDIT_DELETE("# Title\n\nbody\n", 7, "# Titlebody\n", 7);
    EDIT_DELETE("# A\n\n# B\n", 3, "# AB\n", 3);

    /* List item end merges the next item into this one. */
    EDIT_DELETE("- one\n- two\n", 5, "- onetwo\n", 5);
    /* Quote line end joins the next quoted line by dropping its marker. */
    EDIT_DELETE("> a\n> b\n", 3, "> ab\n", 3);
    /* Empty inline pair goes as a pair on Delete too. */
    EDIT_DELETE("a **** b\n", 4, "a  b\n", 2);

    /* An empty code input box is removed by Delete too, leaving the same clean
     * join as Backspace. */
    EDIT_DELETE("```\n\n```\n", 4, "", 0);
    EDIT_DELETE("hello\n\n```\n\n```\n", 11, "hello\n", 6);
    EDIT_DELETE("```\n\n```\n\nafter\n", 4, "after\n", 0);

    /* Table cell: delete the character after the caret, never across a pipe;
     * an empty cell or the cell's end is a no-op. */
    {
        const char *table = "| a | b |\n| - | - |\n| c | d |\n";
        EDIT_DOC(table, 22);
        yamd_ui_push_key(ui, YAMD_UI_KEY_DELETE, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n|  | d |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 22);
        yamd_ui_push_key(ui, YAMD_UI_KEY_DELETE, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n|  | d |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 22);
        EDIT_DOC(table, 27);
        yamd_ui_push_key(ui, YAMD_UI_KEY_DELETE, 0, 0, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
        YAMD_CHECK_INT((int)app.doc.caret, 27);
    }

    /* Mid-line: ordinary character deletion. */
    EDIT_DELETE("abc\n", 1, "ac\n", 1);

    /* One undo step restores the source and caret. */
    EDIT_DOC("abc\n\n# Title\n", 3);
    yamd_ui_push_key(ui, YAMD_UI_KEY_DELETE, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc\n\n# Title\n");
    YAMD_CHECK_INT((int)app.doc.caret, 3);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Counts list items nested inside another item: proves an ordered Tab really
 * produced a nested LIST in the parse tree, not a lazy continuation line. */
static int wys_nested_items(const char *src) {
    yamd_md_options options;
    yamd_md_document *md;
    const yamd_md_node *stack[128];
    int top = 0, nested = 0;

    yamd_md_options_typora(&options);
    md = yamd_md_parse(src, strlen(src), &options);
    if (!md) return 0;
    stack[top++] = yamd_md_root_const(md);
    while (top > 0) {
        const yamd_md_node *n = stack[--top];
        const yamd_md_node *c;
        for (c = n->first_child; c; c = c->next) {
            if (c->type == YAMD_MD_ITEM && c->parent && c->parent->type == YAMD_MD_LIST &&
                c->parent->parent && c->parent->parent->type == YAMD_MD_ITEM)
                nested++;
            if (top < 128) stack[top++] = c;
        }
    }
    yamd_md_free(md);
    return nested;
}

/* TC-WYS-010: Tab and Shift+Tab (docs/03 §3.6.2). A list item indents one
 * level on Tab and outdents on Shift+Tab (outermost becomes a paragraph, with
 * a paragraph break before it when it follows another item); ordered items
 * step by their own padding; paragraph and heading Tab inserts a tab and
 * Shift+Tab is a no-op; code blocks insert two spaces and outdent the current
 * line. */
static void case_indent_rules(void) {
    /* FR-CODE-006, FR-WYS-011 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Bullet item indents under the previous item and outdents back. */
    EDIT_DOC("- one\n- two\n", 8);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n  - two\n");
    YAMD_CHECK_INT((int)app.doc.caret, 10);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n- two\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);

    /* Outermost item outdents into a paragraph; the second item needs a blank
     * line so it is not a lazy continuation of the first. */
    EDIT_TAB("- one\n- two\n", 8, 1, "- one\n\ntwo\n", 7);
    EDIT_TAB("- one\n", 4, 1, "one\n", 2);
    EDIT_TAB("- [ ] todo\n", 8, 1, "todo\n", 2);

    /* Ordered items: Tab nests the item under the one before it and renumbers
     * it to 1 so the parser reads a nested ordered list (start 1 can interrupt
     * the previous item's paragraph); Shift+Tab removes the parent's padding
     * and numbers it after the parent item (1 + 1 = 2), restoring the source
     * and caret byte for byte. */
    EDIT_DOC("1. one\n2. two\n", 10);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. one\n   1. two\n");
    YAMD_CHECK_INT((int)app.doc.caret, 13);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. one\n2. two\n");
    YAMD_CHECK_INT((int)app.doc.caret, 10);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 0);

    /* Third item nests under the second and returns as number 3. */
    EDIT_DOC("1. one\n2. two\n3. three\n", 17);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. one\n2. two\n   1. three\n");
    YAMD_CHECK_INT((int)app.doc.caret, 20);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. one\n2. two\n3. three\n");
    YAMD_CHECK_INT((int)app.doc.caret, 17);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 0);

    /* Two-digit source number: nesting shrinks "10." to "1." and the return
     * trip grows it back to "10." with the caret mapped through both edits. */
    EDIT_DOC("9. nine\n10. ten\n", 12);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "9. nine\n   1. ten\n");
    YAMD_CHECK_INT((int)app.doc.caret, 14);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "9. nine\n10. ten\n");
    YAMD_CHECK_INT((int)app.doc.caret, 12);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 0);

    /* Previous item has a two-digit number: its padding is 4, so Tab indents
     * four spaces (not the current item's padding), and Shift+Tab under a
     * two-digit parent restores a two-digit number (10 + 1 = 11). */
    EDIT_DOC("10. ten\n11. eleven\n", 12);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "10. ten\n    1. eleven\n");
    YAMD_CHECK_INT((int)app.doc.caret, 15);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
    frame_only(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "10. ten\n11. eleven\n");
    YAMD_CHECK_INT((int)app.doc.caret, 12);
    YAMD_CHECK_INT(wys_nested_items(yamd_doc_text(&app.doc)), 0);
    EDIT_TAB("10. ten\n    1. sub\n", 15, 1, "10. ten\n11. sub\n", 12);

    /* The first item of a list has nothing to nest under: Tab is a no-op. */
    EDIT_TAB("- one\n", 2, 0, "- one\n", 2);
    EDIT_TAB("1. one\n", 4, 0, "1. one\n", 4);
    /* An outermost ordered item outdents into a paragraph. */
    EDIT_TAB("1. one\n", 4, 1, "one\n", 1);

    /* A nested item outdents one level to become a sibling. */
    EDIT_TAB("- parent\n  - child\n  - child2\n", 23, 1,
             "- parent\n  - child\n- child2\n", 21);

    /* Paragraph and heading: Tab inserts a tab, Shift+Tab does nothing. */
    EDIT_TAB("abc\n", 1, 0, "a\tbc\n", 2);
    EDIT_TAB("# Title\n", 7, 0, "# Title\t\n", 8);
    EDIT_TAB("abc\n", 1, 1, "abc\n", 1);

    /* Code block: Tab inserts two spaces; Shift+Tab removes a line's indent
     * (spaces or a tab). */
    EDIT_TAB("```c\nint a;\n```\n", 11, 0, "```c\nint a;  \n```\n", 13);
    EDIT_TAB("```c\n  int a;\n```\n", 10, 1, "```c\nint a;\n```\n", 8);
    EDIT_TAB("```c\n\tint a;\n```\n", 9, 1, "```c\nint a;\n```\n", 8);

    /* Multi-line item near the materialized buffer's 64-byte capacity: the
     * first indent replacement reallocates the buffer, and the loop keeps
     * walking the remaining lines. Using the old source pointer here is a
     * use-after-free (caught by the ASan fuzz soak). The continuation line is
     * shifted by two spaces as well. */
    {
        char src[128], want[128];
        size_t n = 0, k;
        n += (size_t)snprintf(src + n, sizeof src - n, "- a\n- b\n  ");
        for (k = 0; k < 51; k++) src[n++] = 'x';
        src[n++] = '\n';
        src[n] = '\0';
        YAMD_CHECK_INT((int)n, 62); /* +1 reaches 63, > 64 after indenting */
        {
            size_t m = 0;
            m += (size_t)snprintf(want + m, sizeof want - m, "- a\n  - b\n    ");
            for (k = 0; k < 51; k++) want[m++] = 'x';
            want[m++] = '\n';
            want[m] = '\0';
        }
        EDIT_TAB(src, 6, 0, want, 8);
        /* Shift+Tab returns to the original bytes and caret. */
        yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 1, 0);
        frame_only(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
        YAMD_CHECK_INT((int)app.doc.caret, 6);
    }

    /* One undo step restores the document. */
    EDIT_DOC("- one\n- two\n", 8);
    yamd_ui_push_key(ui, YAMD_UI_KEY_TAB, 0, 0, 0);
    frame_only(&app, ui);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n- two\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-011: clicking a task checkbox toggles `[ ]` / `[x]` in the source
 * as one undo step. The click path is the real one: the box is found in the
 * painted layout tree, its centre is converted to window coordinates, and the
 * pointer is pressed and released there. The caret stays where it was (a
 * checkbox is not a caret target), the box's own state flips, and undo puts
 * the source back. */
static const yamd_box *wys_find_checkbox(const yamd_box *box, double ox, double oy, double *out_x,
                                         double *out_y) {
    const yamd_box *child;
    double ax, ay;
    if (!box) return NULL;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_CHECKBOX) {
        if (out_x) *out_x = ax + box->w * 0.5;
        if (out_y) *out_y = ay + box->h * 0.5;
        return box;
    }
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = wys_find_checkbox(child, ax, ay, out_x, out_y);
        if (hit) return hit;
    }
    return NULL;
}

static void wys_click_window(yamd_app *app, yamd_ui *ui, double x_doc, double y_doc) {
    float wx = app->shell.canvas_x + (float)x_doc;
    float wy = app->shell.canvas_y +
               (float)(y_doc - yamd_doc_view_scroll_y(&app->shell.view));
    cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    wys_frame(app, ui);
    wys_frame(app, ui);
}

static void case_task_toggle(void) {
    /* FR-WYS-013 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const yamd_box *block, *box;
    double cx = 0.0, cy = 0.0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "- [ ] task\n", 11), 1);
    app.doc.caret = app.doc.anchor = 6; /* inside the task text */
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    box = wys_find_checkbox(block, 0.0, 0.0, &cx, &cy);
    YAMD_CHECK(box != NULL);
    if (!box) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return;
    }
    YAMD_CHECK_INT(box->checked, 0);
    YAMD_CHECK_INT((int)box->src_start, 2); /* the `[` byte */
    YAMD_CHECK_INT((int)box->src_end, 5);
    YAMD_CHECK(yamd_doc_view_canvas(&app.shell.view) != NULL);
    {
        yamd_rgba snap[64];
        int sx, sy, k = 0, diff = 0;
        int px0 = (int)(24.0 + cx - 6.0);
        int py0 = (int)(cy - yamd_doc_view_scroll_y(&app.shell.view)) - 6;
        const yamd_canvas *cv = yamd_doc_view_canvas(&app.shell.view);
        for (sy = py0 + 2; sy < py0 + 10; sy++)
            for (sx = px0 + 2; sx < px0 + 10; sx++) snap[k++] = yamd_canvas_at(cv, sx, sy);

        /* Click the box: the source flips to [x], the caret stays at 6, and the
         * checked box paints an accent fill + tick over its interior. */
        wys_click_window(&app, ui, 24.0 + cx, cy);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- [x] task\n");
        YAMD_CHECK_INT((int)app.doc.caret, 6);
        YAMD_CHECK(app.doc.modified != 0);
        block = yamd_doc_view_block_box(&app.shell.view, 0);
        box = wys_find_checkbox(block, 0.0, 0.0, &cx, &cy);
        YAMD_CHECK(box != NULL);
        if (box) YAMD_CHECK_INT(box->checked, 1);
        k = 0;
        for (sy = py0 + 2; sy < py0 + 10; sy++) {
            for (sx = px0 + 2; sx < px0 + 10; sx++) {
                yamd_rgba p = yamd_canvas_at(yamd_doc_view_canvas(&app.shell.view), sx, sy);
                if (p.r != snap[k].r || p.g != snap[k].g || p.b != snap[k].b || p.a != snap[k].a)
                    diff++;
                k++;
            }
        }
        YAMD_CHECK(diff > 16);
    }

    /* Undo restores the source, and the box goes back to unchecked. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- [ ] task\n");
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    box = wys_find_checkbox(block, 0.0, 0.0, &cx, &cy);
    YAMD_CHECK(box != NULL);
    if (box) YAMD_CHECK_INT(box->checked, 0);

    /* A checked item toggles back to unchecked. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "- [x] done\n", 11), 1);
    app.doc.caret = app.doc.anchor = 6;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    block = yamd_doc_view_block_box(&app.shell.view, 0);
    box = wys_find_checkbox(block, 0.0, 0.0, &cx, &cy);
    YAMD_CHECK(box != NULL);
    if (box) {
        YAMD_CHECK_INT(box->checked, 1);
        wys_click_window(&app, ui, 24.0 + cx, cy);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- [ ] done\n");
    }

    /* Clicking the text still places the caret and does not toggle. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "- [ ] task\n", 11), 1);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    {
        double tx = 0.0, ty = 0.0, th = 0.0;
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 8, &tx, &ty, &th), 0);
        wys_click_window(&app, ui, tx, ty + th * 0.5);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- [ ] task\n");
        YAMD_CHECK_INT((int)app.doc.caret, 8);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-017: every command in the menu bar and in the right-click menu is
 * chosen through the real menu and must do what the same command does when
 * the app is handed the id directly. The menus are generated from the command
 * table, so walking the table walks every item in its documented order; the
 * keyboard drives the menu bar (F10, Right, Down, Enter) and the context menu
 * is opened with a right click on the document and driven with Down/Enter. */

/* Snapshot of everything a command can change in the app: the document, the
 * view/toggle flags, clipboard, settings, picker state and the message/title.
 * Comparing two snapshots is the "same result" TC-WYS-017 asks for. */
typedef struct wys_snapshot {
    char text[256];
    size_t caret, anchor;
    int modified, quit, render, dark, can_undo, can_redo;
    int settings_remote;
    char settings_cache_dir[512];
    int view_remote;
    char message[256];
    char title[256];
    int picker_open;
    char picker_start[512];
    char clipboard[256];
    int readonly;
    int quick_open;
    int open_picker;
    int save_as_picker;
    int export_dialog;
    int export_picker;
    int closed_count;
    int spawn_count;
    int tabs;
    int table_dialog;
    int image_picker;
    int image_ops;
    int about;
    int update;
    int update_state;
    int rc;
} wys_snapshot;

/* New Window starts another process through the launcher the app is given;
 * the menu walk must not start a real one, so the probe counts the calls. */
static int wys_spawn_calls;

static int wys_fake_spawn(void *user, const char *path, char *err, size_t err_cap) {
    (void)path;
    (void)err;
    (void)err_cap;
    (*(int *)user)++;
    return 1;
}

/* Check for Updates would otherwise reach GitHub from the test process; the
 * menu walk answers with the running version so the walk stays offline. */
static int wys_update_stub(void *user, const char *url, unsigned long long max_bytes,
                           yamd_update_progress_fn progress, void *progress_user,
                           yamd_update_cancel_fn cancelled, void *cancel_user,
                           unsigned char **data, size_t *len, char *err, size_t err_cap) {
    static const char json[] =
        "{\"tag_name\":\"v" YAMD_VERSION_STRING "\",\"html_url\":\"\",\"body\":null,"
        "\"assets\":[]}";
    size_t n = sizeof json - 1;
    (void)user;
    (void)url;
    (void)max_bytes;
    (void)progress;
    (void)progress_user;
    (void)cancelled;
    (void)cancel_user;
    if (err && err_cap) err[0] = '\0';
    *data = (unsigned char *)malloc(n);
    if (!*data) return -1;
    memcpy(*data, json, n);
    *len = n;
    return 0;
}

static void wys_take_snapshot(yamd_app *app, yamd_ui *ui, int rc, wys_snapshot *s) {
    const char *clip;
    memset(s, 0, sizeof *s);
    do { char *dst_p = s->text; size_t mn = strlen(yamd_doc_text(&app->doc)); if (mn >= sizeof s->text) mn = sizeof s->text - 1; memcpy(dst_p, yamd_doc_text(&app->doc), mn); dst_p[mn] = '\0'; } while (0);
    s->caret = app->doc.caret;
    s->anchor = app->doc.anchor;
    s->modified = app->doc.modified;
    s->quit = app->quit;
    s->render = app->shell.render;
    s->dark = app->shell.dark;
    s->can_undo = yamd_doc_can_undo(&app->doc);
    s->can_redo = yamd_doc_can_redo(&app->doc);
    s->settings_remote = app->settings.remote_images;
    do { char *dst_p = s->settings_cache_dir; size_t mn = strlen(app->settings.cache_dir); if (mn >= sizeof s->settings_cache_dir) mn = sizeof s->settings_cache_dir - 1; memcpy(dst_p, app->settings.cache_dir, mn); dst_p[mn] = '\0'; } while (0);
    s->view_remote = yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app->shell.view));
    do { char *dst_p = s->message; size_t mn = strlen(app->message); if (mn >= sizeof s->message) mn = sizeof s->message - 1; memcpy(dst_p, app->message, mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = s->title; size_t mn = strlen(app->title); if (mn >= sizeof s->title) mn = sizeof s->title - 1; memcpy(dst_p, app->title, mn); dst_p[mn] = '\0'; } while (0);
    s->picker_open = app->shell.cache_picker_open ? 1 : 0;
    do { char *dst_p = s->picker_start; size_t mn = strlen(app->shell.cache_picker_start); if (mn >= sizeof s->picker_start) mn = sizeof s->picker_start - 1; memcpy(dst_p, app->shell.cache_picker_start, mn); dst_p[mn] = '\0'; } while (0);
    clip = yamd_ui_clipboard(ui);
    do { char *dst_p = s->clipboard; size_t mn = strlen(clip ? clip : ""); if (mn >= sizeof s->clipboard) mn = sizeof s->clipboard - 1; memcpy(dst_p, clip ? clip : "", mn); dst_p[mn] = '\0'; } while (0);
    s->readonly = yamd_doc_readonly(&app->doc);
    s->quick_open = app->shell.quick_open_open ? 1 : 0;
    s->open_picker = app->shell.open_picker_open ? 1 : 0;
    s->save_as_picker = app->shell.save_as_picker_open ? 1 : 0;
    s->export_dialog = app->shell.export_dialog_open ? 1 : 0;
    s->export_picker = app->shell.export_picker_open ? 1 : 0;
    s->closed_count = app->closed_count;
    s->spawn_count = wys_spawn_calls;
    s->tabs = yamd_app_tab_count(app);
    s->table_dialog = app->shell.table_dialog_open ? 1 : 0;
    s->image_picker = app->shell.image_picker_open ? 1 : 0;
    s->image_ops = app->shell.image_ops_open ? 1 : 0;
    s->about = app->shell.about_open ? 1 : 0;
    s->update = app->shell.update_open ? 1 : 0;
    s->update_state = app->shell.update_state;
    s->rc = rc;
}

static void wys_compare_snapshots(const wys_snapshot *a, const wys_snapshot *b) {
    YAMD_CHECK_STR(a->text, b->text);
    YAMD_CHECK_INT(a->caret, b->caret);
    YAMD_CHECK_INT(a->anchor, b->anchor);
    YAMD_CHECK_INT(a->modified, b->modified);
    YAMD_CHECK_INT(a->quit, b->quit);
    YAMD_CHECK_INT(a->render, b->render);
    YAMD_CHECK_INT(a->dark, b->dark);
    YAMD_CHECK_INT(a->can_undo, b->can_undo);
    YAMD_CHECK_INT(a->can_redo, b->can_redo);
    YAMD_CHECK_INT(a->settings_remote, b->settings_remote);
    YAMD_CHECK_STR(a->settings_cache_dir, b->settings_cache_dir);
    YAMD_CHECK_INT(a->view_remote, b->view_remote);
    YAMD_CHECK_STR(a->message, b->message);
    YAMD_CHECK_STR(a->title, b->title);
    YAMD_CHECK_INT(a->picker_open, b->picker_open);
    YAMD_CHECK_STR(a->picker_start, b->picker_start);
    YAMD_CHECK_STR(a->clipboard, b->clipboard);
    YAMD_CHECK_INT(a->readonly, b->readonly);
    YAMD_CHECK_INT(a->quick_open, b->quick_open);
    YAMD_CHECK_INT(a->open_picker, b->open_picker);
    YAMD_CHECK_INT(a->save_as_picker, b->save_as_picker);
    YAMD_CHECK_INT(a->export_dialog, b->export_dialog);
    YAMD_CHECK_INT(a->export_picker, b->export_picker);
    YAMD_CHECK_INT(a->closed_count, b->closed_count);
    YAMD_CHECK_INT(a->spawn_count, b->spawn_count);
    YAMD_CHECK_INT(a->tabs, b->tabs);
    YAMD_CHECK_INT(a->table_dialog, b->table_dialog);
    YAMD_CHECK_INT(a->image_picker, b->image_picker);
    YAMD_CHECK_INT(a->image_ops, b->image_ops);
    YAMD_CHECK_INT(a->about, b->about);
    YAMD_CHECK_INT(a->update, b->update);
    YAMD_CHECK_INT(a->update_state, b->update_state);
    YAMD_CHECK_INT(a->rc, b->rc);
}

static void wys_tap_key(yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    cui_input_key(ctx, key, false, 0);
}

static yamd_shell_command wys_frame_cmd(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

/* A command's initial state, matching the availability rule its table row
 * declares: path for Save/New, a selection for Cut/Copy, text on the
 * clipboard for Paste, an undo/redo entry, and a paragraph for the style
 * commands. `context_mode` prepares the caret where a right click will land
 * (inside the selection for Cut/Copy so the right click keeps it). */
static void wys_cmd_prepare(yamd_app *app, yamd_ui *ui, const char *tmp,
                            const yamd_cmd_entry *entry, int context_mode) {
    char cfg[1024], path[1024];
    const char *doc_text = "hello world\n";

    yamd_app_init(app);
    wys_spawn_calls = 0;
    yamd_app_set_window_spawner(app, wys_fake_spawn, &wys_spawn_calls);
    yamd_app_set_update_net(app, wys_update_stub, NULL);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", tmp);
    do { char *dst_p = app->settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app->settings_path) mn = sizeof app->settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    snprintf(path, sizeof path, "%s/doc.md", tmp);
    if (!context_mode && (entry->avail == YAMD_CMD_AVAIL_PATH || entry->id == YAMD_CMD_NEW ||
                          entry->id == YAMD_CMD_SAVE))
        (void)yamd_doc_set_path(&app->doc, path);
    (void)yamd_doc_set_text(&app->doc, doc_text, strlen(doc_text));
    if (context_mode) {
        app->doc.caret = app->doc.anchor = 2;
    } else {
        app->doc.caret = app->doc.anchor = 5;
    }
    if (entry->avail == YAMD_CMD_AVAIL_SELECTION) {
        app->doc.anchor = 0;
        app->doc.caret = 5;
    } else if (entry->avail == YAMD_CMD_AVAIL_CLIPBOARD) {
        yamd_ui_clipboard_set(ui, "PASTE");
    } else if (entry->avail == YAMD_CMD_AVAIL_UNDO) {
        app->doc.caret = app->doc.anchor = 5;
        (void)yamd_doc_insert(&app->doc, "!", 1);
    } else if (entry->avail == YAMD_CMD_AVAIL_REDO) {
        app->doc.caret = app->doc.anchor = 5;
        (void)yamd_doc_insert(&app->doc, "!", 1);
        (void)yamd_doc_undo(&app->doc);
    }
}

static int wys_menu_ordinal(const yamd_cmd_entry *entry) {
    int n = 0;
    size_t i;
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        if (e == entry) break;
        if ((e->place & YAMD_CMD_IN_MENU) && e->menu == entry->menu) n++;
    }
    return n;
}

static int wys_context_ordinal(const yamd_cmd_entry *entry, yamd_cmd_context kind) {
    int n = 0;
    size_t i;
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        if (e == entry) break;
        if (yamd_cmd_in_context(e, kind)) n++;
    }
    return n;
}

/* Drives the menu bar to the `menu`th menu's `item_index`th item. Automatic
 * menu items are numbered in table order (separators are not items). */
static yamd_shell_command wys_menu_pick(yamd_app *app, yamd_ui *ui, yamd_cmd_menu menu,
                                        int item_index) {
    int m = (int)menu - 1, i;
    wys_tap_key(ui, CUI_KEY_F10);
    (void)wys_frame_cmd(app, ui);
    for (i = 0; i < m; i++) {
        wys_tap_key(ui, CUI_KEY_RIGHT);
        (void)wys_frame_cmd(app, ui);
    }
    wys_tap_key(ui, CUI_KEY_DOWN); /* opens the menu on its first item */
    (void)wys_frame_cmd(app, ui);
    for (i = 0; i < item_index; i++) {
        wys_tap_key(ui, CUI_KEY_DOWN);
        (void)wys_frame_cmd(app, ui);
    }
    wys_tap_key(ui, CUI_KEY_ENTER);
    return wys_frame_cmd(app, ui);
}

/* Opens the right-click menu at a document offset (window coordinates). */
static int wys_context_open(yamd_app *app, yamd_ui *ui, size_t doc_offset) {
    double x = 0.0, y = 0.0, h = 0.0;
    float wx, wy;
    if (yamd_doc_view_caret(&app->shell.view, doc_offset, &x, &y, &h) != 0) return 0;
    wx = app->shell.canvas_x + (float)x;
    wy = app->shell.canvas_y +
         (float)(y - yamd_doc_view_scroll_y(&app->shell.view) + h * 0.5);
    cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
    (void)wys_frame_cmd(app, ui); /* hover: the canvas is the hit target next frame */
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_RIGHT, true);
    (void)wys_frame_cmd(app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_RIGHT, false);
    return 1;
}

static yamd_shell_command wys_context_pick(yamd_app *app, yamd_ui *ui, size_t doc_offset,
                                           int item_index) {
    int i;
    if (!wys_context_open(app, ui, doc_offset)) return YAMD_CMD_NONE;
    /* The context menu opens with no highlighted item (-1), so reaching item
     * i takes i+1 Down presses. */
    for (i = 0; i < item_index + 1; i++) {
        wys_tap_key(ui, CUI_KEY_DOWN);
        (void)wys_frame_cmd(app, ui);
    }
    wys_tap_key(ui, CUI_KEY_ENTER);
    return wys_frame_cmd(app, ui);
}

/* The last item of the open context menu: one Up from the initial -1 lands
 * on it, which names the set of items the menu actually built. */
static yamd_shell_command wys_context_pick_last(yamd_app *app, yamd_ui *ui, size_t doc_offset) {
    if (!wys_context_open(app, ui, doc_offset)) return YAMD_CMD_NONE;
    wys_tap_key(ui, CUI_KEY_UP);
    (void)wys_frame_cmd(app, ui);
    wys_tap_key(ui, CUI_KEY_ENTER);
    return wys_frame_cmd(app, ui);
}

static void wys_warm(yamd_app *app, yamd_ui *ui) {
    int i;
    for (i = 0; i < 2; i++) (void)wys_frame_cmd(app, ui);
}

/* Left-clicks at a document offset (window coordinates), updating hover first
 * so the canvas is the hit target before the press lands. */
static int wys_left_click_at(yamd_app *app, yamd_ui *ui, size_t doc_offset) {
    double x = 0.0, y = 0.0, h = 0.0;
    float wx, wy;
    if (yamd_doc_view_caret(&app->shell.view, doc_offset, &x, &y, &h) != 0) return 0;
    wx = app->shell.canvas_x + (float)x;
    wy = app->shell.canvas_y +
         (float)(y - yamd_doc_view_scroll_y(&app->shell.view) + h * 0.5);
    cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
    (void)wys_frame_cmd(app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
    (void)wys_frame_cmd(app, ui);
    cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
    (void)wys_frame_cmd(app, ui);
    return 1;
}

/* TC-WYS-017d: the menu bar's items carry icons from CUI's set. Every row
 * the table places in a menu draws ink in the 16pt icon column to the left of
 * its label; the rect is read back through the same id scopes the menu bar
 * pushes (titlebar -> menubar -> the menu's popup id). */
static cui_rect wys_menu_item_rect(cui_ctx *ctx, const char *menu_label,
                                   const char *item_label) {
    cui_rect r;
    cui_id tid, pid;
    cui_push_id(ctx, "titlebar");
    cui_push_id(ctx, "menubar");
    tid = cui_make_id(ctx, menu_label);
    pid = tid ^ 0x3E40B4u;
    cui_push_id_int(ctx, (int)pid);
    r = cui_get_rect(ctx, cui_make_id(ctx, item_label));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* A menu row with an icon has ink in the 16pt icon column, then a 10pt gap,
 * then the label: seven blank columns separate the two. Returns the number of
 * columns inked in the icon column, 0 when there is no icon, -1 when the gap
 * is missing. */
static int wys_icon_ink(const unsigned char *rgba, int width, int height, cui_rect r) {
    int x0 = (int)(r.x + 0.5f), y0 = (int)(r.y + 0.5f);
    int y1 = (int)(r.y + r.h + 0.5f);
    int x, y, g, n = 0, first = -1, last = -1;
    int col[96];
    yamd_rgba bg;
    if (y1 > height) y1 = height;
    if (y0 < 0 || y0 + 6 >= y1 - 6 || x0 < 0 || x0 + 92 > width) return 0;
    bg = pixel_at(rgba, width, x0 + 3, y0 + (y1 - y0) / 2);
    for (x = 0; x < 96; x++) col[x] = 0;
    for (y = y0 + 6; y < y1 - 6; y++) {
        for (x = 0; x < 92 && x0 + x < width; x++) {
            yamd_rgba c = pixel_at(rgba, width, x0 + x, y);
            int d = (int)c.r - (int)bg.r, e = (int)c.g - (int)bg.g,
                f = (int)c.b - (int)bg.b;
            if (d < 0) d = -d;
            if (e < 0) e = -e;
            if (f < 0) f = -f;
            if (d + e + f > 24) {
                col[x] = 1;
                if (first < 0 || x < first) first = x;
                if (x > last) last = x;
            }
        }
    }
    if (first < 0 || last < 36 || first < 8 || first > 20) return 0;
    for (x = first; x <= 27; x++) n += col[x];
    for (g = 24; g <= 38; g++) {
        int ok = 1;
        for (x = g; x < g + 7 && x < 92; x++)
            if (col[x]) ok = 0;
        if (ok && last >= g + 7) return n;
    }
    return -1;
}

static void case_menu_icons(void) {
    static const char *const k_menu_labels[] = { "File", "Edit", "View",
                                                 "Format", "Export", "Help" };
    yamd_ui *ui = yamd_ui_create(800, 1000, 1.0f);
    yamd_app app;
    unsigned char *rgba;
    cui_ctx *ctx;
    int m, k, i, tested = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    rgba = (unsigned char *)malloc(800u * 1000u * 4u);
    YAMD_CHECK(rgba != NULL);
    if (!rgba) {
        yamd_ui_destroy(ui);
        return;
    }
    yamd_app_init(&app);
    ctx = yamd_ui_ctx(ui);
    wys_warm(&app, ui);

    for (m = 0; m < 6; m++) {
        yamd_cmd_menu menu = (yamd_cmd_menu)(m + 1);
        const char *menu_label = yamd_i18n_tr(k_menu_labels[m]);
        wys_tap_key(ui, CUI_KEY_F10);
        (void)wys_frame_cmd(&app, ui);
        for (k = 0; k < m; k++) {
            wys_tap_key(ui, CUI_KEY_RIGHT);
            (void)wys_frame_cmd(&app, ui);
        }
        wys_tap_key(ui, CUI_KEY_DOWN);
        (void)wys_frame_cmd(&app, ui);
        for (k = 0; k < 24; k++) (void)wys_frame_cmd(&app, ui);
        yamd_ui_render(ui, rgba, 800, 1000);

        for (i = 0; i < (int)yamd_cmd_table_count; i++) {
            const yamd_cmd_entry *entry = &yamd_cmd_table[i];
            const char *label;
            cui_rect r;
            int ink;
            if (!(entry->place & YAMD_CMD_IN_MENU) || entry->menu != menu) continue;
            label = yamd_i18n_tr(entry->label);
            r = wys_menu_item_rect(ctx, menu_label, label);
            if (!(r.w > 0.0f && r.h > 0.0f))
                yamd_test_note("menu %s item %s: no rect (%.1f x %.1f)", menu_label, label,
                               (double)r.w, (double)r.h);
            YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
            if (!(r.w > 0.0f && r.h > 0.0f)) continue;
            ink = wys_icon_ink(rgba, 800, 1000, r);
            if (ink < 4)
                yamd_test_note("menu %s item %s: icon ink %d at %.1f,%.1f %.1fx%.1f", menu_label,
                               label, ink, (double)r.x, (double)r.y, (double)r.w, (double)r.h);
            YAMD_CHECK(ink >= 4);
            tested++;
        }
        wys_tap_key(ui, CUI_KEY_ESCAPE);
        (void)wys_frame_cmd(&app, ui);
        wys_tap_key(ui, CUI_KEY_ESCAPE);
        (void)wys_frame_cmd(&app, ui);
    }
    YAMD_CHECK(tested >= 50);
    free(rgba);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-039: a menu taller than the window scrolls inside its own panel.
 * The Format menu has 17 rows; in a tall window every row lies inside the
 * panel; in a short one the panel stops above the window's bottom margin
 * (and below the menu bar), keeps all rows clipped to its own rect, and the
 * wheel or keyboard traversal brings the last row into view. */
static cui_rect wys_menu_panel_rect(cui_ctx *ctx, const char *menu_label) {
    cui_id tid, pid;
    cui_rect r;
    cui_push_id(ctx, "titlebar");
    cui_push_id(ctx, "menubar");
    tid = cui_make_id(ctx, menu_label);
    pid = tid ^ 0x3E40B4u;
    r = cui_get_rect(ctx, pid);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void wys_open_format_menu(yamd_app *app, yamd_ui *ui) {
    int k;
    (void)wys_frame_cmd(app, ui);
    (void)wys_frame_cmd(app, ui);
    wys_tap_key(ui, CUI_KEY_F10);
    (void)wys_frame_cmd(app, ui);
    for (k = 0; k < 3; k++) {
        wys_tap_key(ui, CUI_KEY_RIGHT);
        (void)wys_frame_cmd(app, ui);
    }
    wys_tap_key(ui, CUI_KEY_DOWN);
    (void)wys_frame_cmd(app, ui);
    for (k = 0; k < 12; k++) (void)wys_frame_cmd(app, ui);
}

static void case_menu_overflow(void) {
    const char *ml = yamd_i18n_tr("Format");
    const char *tl = yamd_i18n_tr("Table");
    int hts[2] = { 1000, 560 };
    int pass;

    for (pass = 0; pass < 2; pass++) {
        int w = 800, h = hts[pass];
        yamd_ui *ui = yamd_ui_create(w, h, 1.0f);
        yamd_app app;
        cui_ctx *ctx;
        cui_rect p, t;
        size_t i;
        int rows = 0;

        YAMD_CHECK(ui != NULL);
        if (!ui) return;
        yamd_app_init(&app);
        ctx = yamd_ui_ctx(ui);
        wys_open_format_menu(&app, ui);
        p = wys_menu_panel_rect(ctx, ml);
        YAMD_CHECK(p.h > 100.0f && p.w > 100.0f);
        YAMD_CHECK(p.y >= 35.0f);                 /* stays under the menu bar */
        YAMD_CHECK(p.y + p.h <= (float)h - 7.5f); /* inside the window margin */

        if (pass == 0) {
            /* Tall window: no clipping, every Format row lies in the panel. */
            YAMD_CHECK(p.h >= 590.0f);
            for (i = 0; i < yamd_cmd_table_count; i++) {
                const yamd_cmd_entry *e = &yamd_cmd_table[i];
                cui_rect r;
                if (!(e->place & YAMD_CMD_IN_MENU) || e->menu != YAMD_CMD_MENU_FORMAT) continue;
                r = wys_menu_item_rect(ctx, ml, yamd_i18n_tr(e->label));
                YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
                YAMD_CHECK(r.y >= p.y - 0.5f && r.y + r.h <= p.y + p.h + 0.5f);
                rows++;
            }
            YAMD_CHECK(rows >= 17);
        } else {
            /* Short window: panel is capped; wheel brings the last row in. */
            YAMD_CHECK(p.h < 590.0f);
            t = wys_menu_item_rect(ctx, ml, tl);
            YAMD_CHECK(t.y + t.h > p.y + p.h); /* starts below the fold */
            cui_input_mouse_move(ctx, p.x + 40.0f, p.y + 80.0f);
            (void)wys_frame_cmd(&app, ui);
            (void)wys_frame_cmd(&app, ui);
            cui_input_scroll(ctx, 0.0f, -5.0f);
            for (i = 0; i < 12; i++) (void)wys_frame_cmd(&app, ui);
            t = wys_menu_item_rect(ctx, ml, tl);
            YAMD_CHECK(t.y >= p.y - 0.5f && t.y + t.h <= p.y + p.h + 0.5f);

            /* Fresh menu: pressing Down through the rows scrolls Table into view. */
            wys_tap_key(ui, CUI_KEY_ESCAPE);
            (void)wys_frame_cmd(&app, ui);
            wys_tap_key(ui, CUI_KEY_ESCAPE);
            (void)wys_frame_cmd(&app, ui);
            wys_open_format_menu(&app, ui);
            for (i = 0; i < 16; i++) {
                int f;
                wys_tap_key(ui, CUI_KEY_DOWN);
                (void)wys_frame_cmd(&app, ui);
                for (f = 0; f < 3; f++) (void)wys_frame_cmd(&app, ui);
            }
            for (i = 0; i < 12; i++) (void)wys_frame_cmd(&app, ui);
            p = wys_menu_panel_rect(ctx, ml);
            t = wys_menu_item_rect(ctx, ml, tl);
            YAMD_CHECK(t.y >= p.y - 0.5f && t.y + t.h <= p.y + p.h + 0.5f);
        }
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }
}

/* TC-WYS-017 (menu bar): walk every row that belongs to the menu bar. A row
 * marked LATER must stay disabled (choosing it returns no command); every
 * other row is selected through the menu and then carried out, and the app
 * state must equal a fresh app given the same command directly. */
static void case_menu_commands(void) {
    /* FR-CMD-003 */
    char tmp[512];
    size_t i;
    int tested = 0, later = 0;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *entry = &yamd_cmd_table[i];
        yamd_app dapp, mapp;
        yamd_ui *dui, *mui;
        wys_snapshot ds, ms;
        yamd_shell_command cmd;
        int rc, ordinal, rc_direct;

        if (!(entry->place & YAMD_CMD_IN_MENU)) continue;
        dui = yamd_ui_create(800, 600, 1.0f);
        mui = yamd_ui_create(800, 600, 1.0f);
        YAMD_CHECK(dui != NULL && mui != NULL);
        if (!dui || !mui) {
            if (dui) yamd_ui_destroy(dui);
            if (mui) yamd_ui_destroy(mui);
            continue;
        }
        if (entry->avail == YAMD_CMD_AVAIL_LATER) {
            /* A documented command from a later milestone is disabled in the
             * menu: choosing it yields no command and changes nothing. */
            wys_cmd_prepare(&mapp, mui, tmp, entry, 0);
            wys_warm(&mapp, mui);
            ordinal = wys_menu_ordinal(entry);
            cmd = wys_menu_pick(&mapp, mui, entry->menu, ordinal);
            YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);
            YAMD_CHECK_STR(yamd_doc_text(&mapp.doc), "hello world\n");
            yamd_app_free(&mapp);
            yamd_ui_destroy(dui);
            yamd_ui_destroy(mui);
            later++;
            continue;
        }

        /* Direct command. */
        wys_cmd_prepare(&dapp, dui, tmp, entry, 0);
        wys_warm(&dapp, dui);
        rc_direct = yamd_app_command(&dapp, entry->id);
        /* The direct command must itself do its documented operation; the
         * menu comparison below only proves the two entry points agree. */
        switch (entry->id) {
        case YAMD_CMD_NEW:
        case YAMD_CMD_NEW_TAB:
            YAMD_CHECK_STR(yamd_doc_text(&dapp.doc), "");
            YAMD_CHECK(dapp.doc.path == NULL);
            YAMD_CHECK_INT(yamd_app_tab_count(&dapp), 2);
            break;
        case YAMD_CMD_UNDO:
            YAMD_CHECK_STR(yamd_doc_text(&dapp.doc), "hello world\n");
            break;
        case YAMD_CMD_REDO:
            YAMD_CHECK_STR(yamd_doc_text(&dapp.doc), "hello! world\n");
            break;
        case YAMD_CMD_ABOUT:
            YAMD_CHECK_INT(dapp.shell.about_open, 1);
            break;
        case YAMD_CMD_CHECK_UPDATE:
            YAMD_CHECK_INT(dapp.shell.update_open, 1);
            YAMD_CHECK_INT(dapp.shell.update_state, YAMD_UPDATE_UI_CHECKING);
            YAMD_CHECK_INT(dapp.shell.update_can_download, 0);
            YAMD_CHECK_STR(dapp.shell.update_version, "");
            break;
        case YAMD_CMD_CHOOSE_CACHE_DIR:
            YAMD_CHECK(dapp.shell.cache_picker_open);
            break;
        case YAMD_CMD_TOGGLE_DARK:
            YAMD_CHECK_INT(dapp.shell.dark, 1);
            break;
        case YAMD_CMD_SOURCE_MODE:
            YAMD_CHECK_INT(dapp.shell.render, 0);
            break;
        case YAMD_CMD_QUICK_OPEN:
            YAMD_CHECK_INT(dapp.shell.quick_open_open, 1);
            break;
        case YAMD_CMD_PREFERENCES:
            YAMD_CHECK_INT(dapp.shell.preferences_open, 1);
            break;
        case YAMD_CMD_CODE_BLOCK:
            YAMD_CHECK(strstr(yamd_doc_text(&dapp.doc), "```") != NULL);
            break;
        case YAMD_CMD_TABLE:
            YAMD_CHECK_INT(dapp.shell.table_dialog_open, 1);
            YAMD_CHECK_INT((int)dapp.shell.table_rows, 3);
            YAMD_CHECK_INT((int)dapp.shell.table_cols, 3);
            break;
        case YAMD_CMD_IMAGE:
            YAMD_CHECK_INT(dapp.shell.image_picker_open, 1);
            break;
        case YAMD_CMD_IMAGE_OPS:
            YAMD_CHECK_INT(dapp.shell.image_ops_open, 1);
            YAMD_CHECK_INT(dapp.shell.image_op_pending, 0);
            break;
        case YAMD_CMD_OPEN:
            YAMD_CHECK_INT(dapp.shell.open_picker_open, 1);
            break;
        case YAMD_CMD_SAVE_AS:
            YAMD_CHECK_INT(dapp.shell.save_as_picker_open, 1);
            break;
        case YAMD_CMD_EXPORT:
            YAMD_CHECK_INT(dapp.shell.export_dialog_open, 1);
            YAMD_CHECK_INT(dapp.shell.export_picker_open, 0);
            YAMD_CHECK_INT(dapp.shell.export_visible, 0);
            YAMD_CHECK_INT(dapp.shell.export_work.format, YAMD_EXPORT_HTML);
            YAMD_CHECK_STR(dapp.shell.export_work.head_extra, "");
            break;
        case YAMD_CMD_EXPORT_VISIBLE:
            YAMD_CHECK_INT(dapp.shell.export_dialog_open, 1);
            YAMD_CHECK_INT(dapp.shell.export_picker_open, 0);
            YAMD_CHECK_INT(dapp.shell.export_visible, 1);
            break;
        case YAMD_CMD_EXPORT_LAST:
            YAMD_CHECK_INT(dapp.shell.export_dialog_open, 0);
            YAMD_CHECK_INT(dapp.shell.export_picker_open, 1);
            break;
        case YAMD_CMD_REOPEN_CLOSED:
            YAMD_CHECK_INT(rc_direct, 0);
            YAMD_CHECK(strstr(dapp.message, "closed") != NULL);
            break;
        case YAMD_CMD_NEW_WINDOW:
            YAMD_CHECK_INT(wys_spawn_calls, 1);
            YAMD_CHECK_STR(dapp.message, "Opened a new window");
            break;
        case YAMD_CMD_READ_ONLY:
            YAMD_CHECK_INT(yamd_doc_readonly(&dapp.doc), 1);
            break;
        case YAMD_CMD_SIDEBAR_TOGGLE:
            YAMD_CHECK_INT(dapp.sidebar.visible, 1);
            break;
        case YAMD_CMD_SIDEBAR_OUTLINE:
            YAMD_CHECK_INT(dapp.sidebar.visible, 1);
            YAMD_CHECK_INT(dapp.sidebar.panel, YAMD_SIDEBAR_OUTLINE);
            break;
        case YAMD_CMD_SIDEBAR_FILES:
            YAMD_CHECK_INT(dapp.sidebar.visible, 1);
            YAMD_CHECK_INT(dapp.sidebar.panel, YAMD_SIDEBAR_FILES);
            break;
        case YAMD_CMD_SIDEBAR_TREE:
            YAMD_CHECK_INT(dapp.sidebar.visible, 1);
            YAMD_CHECK_INT(dapp.sidebar.panel, YAMD_SIDEBAR_TREE);
            break;
        case YAMD_CMD_TOGGLE_REMOTE_IMAGES:
            YAMD_CHECK_INT(dapp.settings.remote_images, 1);
            break;
        case YAMD_CMD_SAVE: {
            char buf[64];
            size_t n = 0;
            FILE *f = fopen(dapp.doc.path, "rb");
            YAMD_CHECK(f != NULL);
            if (f) {
                n = fread(buf, 1, sizeof buf - 1, f);
                buf[n] = '\0';
                fclose(f);
            }
            YAMD_CHECK_STR(buf, "hello world\n");
            break;
        }
        default: break;
        }
        if (yamd_cmd_export_format(entry->id) >= 0) {
            YAMD_CHECK_INT(dapp.shell.export_dialog_open, 0);
            YAMD_CHECK_INT(dapp.shell.export_picker_open, 1);
            YAMD_CHECK_INT(dapp.shell.export_work.format, yamd_cmd_export_format(entry->id));
        }
        wys_take_snapshot(&dapp, dui, rc_direct, &ds);

        /* The same row chosen through the menu bar. */
        wys_cmd_prepare(&mapp, mui, tmp, entry, 0);
        wys_warm(&mapp, mui);
        ordinal = wys_menu_ordinal(entry);
        cmd = wys_menu_pick(&mapp, mui, entry->menu, ordinal);
        YAMD_CHECK_INT(cmd, entry->id);
        rc = cmd != YAMD_CMD_NONE ? yamd_app_command(&mapp, cmd) : -1;
        wys_take_snapshot(&mapp, mui, rc, &ms);
        wys_compare_snapshots(&ds, &ms);
        if (entry->id == YAMD_CMD_SAVE) {
            FILE *f = fopen(mapp.doc.path, "rb");
            YAMD_CHECK(f != NULL);
            if (f) fclose(f);
        }
        tested++;

        yamd_app_free(&dapp);
        yamd_app_free(&mapp);
        yamd_ui_destroy(dui);
        yamd_ui_destroy(mui);
    }
    YAMD_CHECK_INT(tested, 72);
    YAMD_CHECK_INT(later, 0);

    /* The undo/redo commands also have accelerators: Ctrl+Z, Ctrl+Shift+Z and
     * Ctrl+Y reach the same commands and change the document accordingly. */
    {
        yamd_app a;
        yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
        yamd_shell_command cmd;
        YAMD_CHECK(ui != NULL);
        if (ui) {
            yamd_app_init(&a);
            snprintf(a.settings_path, sizeof a.settings_path, "%s/config.jsonc", tmp);
            YAMD_CHECK_INT(yamd_doc_set_text(&a.doc, "hello world\n", 12), 1);
            a.doc.caret = a.doc.anchor = 5;
            YAMD_CHECK_INT(yamd_doc_insert(&a.doc, "!", 1), 1);
            wys_warm(&a, ui);
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_Z, true, CUI_MOD_PRIMARY);
            cmd = wys_frame_cmd(&a, ui);
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_Z, false, CUI_MOD_PRIMARY);
            YAMD_CHECK_INT(cmd, YAMD_CMD_UNDO);
            YAMD_CHECK_INT(yamd_app_command(&a, cmd), 1);
            YAMD_CHECK_STR(yamd_doc_text(&a.doc), "hello world\n");
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_Z, true,
                          CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
            cmd = wys_frame_cmd(&a, ui);
            cui_input_key(yamd_ui_ctx(ui), CUI_KEY_Z, false,
                          CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
            YAMD_CHECK_INT(cmd, YAMD_CMD_REDO);
            YAMD_CHECK_INT(yamd_app_command(&a, cmd), 1);
            YAMD_CHECK_STR(yamd_doc_text(&a.doc), "hello! world\n");
            yamd_app_free(&a);
            yamd_ui_destroy(ui);
        }
    }
    yamd_test_temp_cleanup(tmp);
}

/* TC-WYS-017 (context menu): every item the right-click menu shows for a
 * paragraph is chosen through that menu and must match the command executed
 * directly. Cut/Copy keep their selection because the click lands inside it. */
static void case_context_menu_commands(void) {
    /* FR-CMD-004 */
    char tmp[512];
    size_t i;
    int tested = 0;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *entry = &yamd_cmd_table[i];
        yamd_app dapp, mapp;
        yamd_ui *dui, *mui;
        wys_snapshot ds, ms;
        yamd_shell_command cmd;
        int ordinal, rc_direct, rc;

        if (!yamd_cmd_in_context(entry, YAMD_CMD_CTX_TEXT)) continue;
        dui = yamd_ui_create(800, 600, 1.0f);
        mui = yamd_ui_create(800, 600, 1.0f);
        YAMD_CHECK(dui != NULL && mui != NULL);
        if (!dui || !mui) {
            if (dui) yamd_ui_destroy(dui);
            if (mui) yamd_ui_destroy(mui);
            continue;
        }

        wys_cmd_prepare(&dapp, dui, tmp, entry, 1);
        wys_warm(&dapp, dui);
        rc_direct = yamd_app_command(&dapp, entry->id);
        wys_take_snapshot(&dapp, dui, rc_direct, &ds);

        wys_cmd_prepare(&mapp, mui, tmp, entry, 1);
        wys_warm(&mapp, mui);
        ordinal = wys_context_ordinal(entry, YAMD_CMD_CTX_TEXT);
        cmd = wys_context_pick(&mapp, mui, 2, ordinal);
        YAMD_CHECK_INT(cmd, entry->id);
        rc = cmd != YAMD_CMD_NONE ? yamd_app_command(&mapp, cmd) : -1;
        wys_take_snapshot(&mapp, mui, rc, &ms);
        wys_compare_snapshots(&ds, &ms);
        tested++;

        yamd_app_free(&dapp);
        yamd_app_free(&mapp);
        yamd_ui_destroy(dui);
        yamd_ui_destroy(mui);
    }
    YAMD_CHECK_INT(tested, 15);
    yamd_test_temp_cleanup(tmp);
}

/* TC-WYS-017 (context by block type): a code block's right-click menu holds
 * only the clipboard items, and Copy from it still copies the selected code.
 * Right clicking outside the selection moves the caret there; inside it keeps
 * the selection. */
static void case_context_menu_blocks(void) {
    /* FR-CMD-004 */
    char tmp[512];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    int copy_ordinal = 0, count = 0, leaked = 0;
    size_t i;
    double cx = 0.0, cy = 0.0, ch = 0.0;
    const char *code_doc = "```\ncode\n```\n";

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        if (!yamd_cmd_in_context(e, YAMD_CMD_CTX_CLIP)) continue;
        if (e->id == YAMD_CMD_COPY) copy_ordinal = count;
        if (e->id == YAMD_CMD_CUT || e->id == YAMD_CMD_COPY || e->id == YAMD_CMD_PASTE)
            count++;
        else
            leaked++;
    }
    YAMD_CHECK_INT(count, 3);
    YAMD_CHECK_INT(leaked, 0);

    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, code_doc, strlen(code_doc)), 1);
    app.doc.anchor = 4; /* "code" */
    app.doc.caret = 8;
    wys_warm(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 5, &cx, &cy, &ch), 0);
    cmd = wys_context_pick(&app, ui, 5, copy_ordinal);
    YAMD_CHECK_INT(cmd, YAMD_CMD_COPY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "code");
    YAMD_CHECK_INT((int)app.doc.anchor, 4);
    YAMD_CHECK_INT((int)app.doc.caret, 8);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    /* The code block menu has exactly Cut/Copy/Paste: its last item is
     * Paste. A menu that ignored the block kind would end with Paragraph. */
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, code_doc, strlen(code_doc)), 1);
    app.doc.anchor = app.doc.caret = 5;
    yamd_ui_clipboard_set(ui, "X");
    wys_warm(&app, ui);
    cmd = wys_context_pick_last(&app, ui, 5);
    YAMD_CHECK_INT(cmd, YAMD_CMD_PASTE);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    /* A table's menu has the inline styles plus the table editing commands
     * and no heading or Paragraph item: its last item is Delete column. */
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    {
        const char *table = "| a | b |\n| - | - |\n| c | d |\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    }
    app.doc.anchor = app.doc.caret = 2;
    wys_warm(&app, ui);
    cmd = wys_context_pick_last(&app, ui, 2);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_DELETE_COL);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    /* Right click moves the caret only when the click is outside the
     * selection. */
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world\n", 12), 1);
    app.doc.caret = app.doc.anchor = 9;
    wys_warm(&app, ui);
    YAMD_CHECK(wys_context_open(&app, ui, 2));
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT((int)app.doc.anchor, 2);
    wys_tap_key(ui, CUI_KEY_ESCAPE);
    (void)wys_frame_cmd(&app, ui);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* TC-WYS-017e: the right-click menu hugs its items. Its panel takes the
 * widest row's natural width (at least the 180pt menu minimum), not the
 * width of the canvas component that anchors a mouse-positioned popup. */
static void case_context_menu_width(void) {
    /* FR-CMD-004 */
    char tmp[512];
    yamd_ui *ui;
    yamd_app app;
    cui_ctx *ctx;
    cui_rect menu;
    cui_id pid;
    float canvas_w;
    int i;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world\n", 12), 1);
    app.doc.caret = app.doc.anchor = 2;
    wys_warm(&app, ui);
    canvas_w = app.shell.canvas_w;
    YAMD_CHECK(canvas_w > 500.0f);
    YAMD_CHECK(wys_context_open(&app, ui, 2));
    /* One settled frame keeps the popup open at rest, then measure it. */
    (void)wys_frame_cmd(&app, ui);
    ctx = yamd_ui_ctx(ui);
    pid = cui_make_id(ctx, "editor-context") ^ 0xC7Cu;
    menu = cui_get_rect(ctx, pid);
    YAMD_CHECK(menu.w >= 180.0f);
    YAMD_CHECK(menu.w < canvas_w - 100.0f);
    YAMD_CHECK(menu.w <= 320.0f);
    /* The menu still selects through the real menu after the width change. */
    for (i = 0; i < 2; i++) {
        wys_tap_key(ui, CUI_KEY_DOWN);
        (void)wys_frame_cmd(&app, ui);
    }
    wys_tap_key(ui, CUI_KEY_ENTER);
    YAMD_CHECK_INT(wys_frame_cmd(&app, ui), YAMD_CMD_COPY);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* TC-WYS-017f: a left click back on the editor canvas dismisses the right-click
 * menu. The canvas is only the anchor the popup was opened through, not a menu
 * trigger that keeps the panel alive. */
static void case_context_menu_dismiss_click(void) {
    /* FR-CMD-004 */
    char tmp[512];
    yamd_ui *ui;
    yamd_app app;
    int i;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "hello world\n", 12), 1);
    app.doc.caret = app.doc.anchor = 2;
    wys_warm(&app, ui);
    YAMD_CHECK(wys_context_open(&app, ui, 2));
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK(wys_left_click_at(&app, ui, 9));
    for (i = 0; i < 30; i++) (void)wys_frame_cmd(&app, ui);
    /* With the menu dismissed, Down/Enter is ordinary editing and chooses no
     * command; a still-open menu would answer them with an item. */
    wys_tap_key(ui, CUI_KEY_DOWN);
    (void)wys_frame_cmd(&app, ui);
    wys_tap_key(ui, CUI_KEY_ENTER);
    YAMD_CHECK_INT(wys_frame_cmd(&app, ui), YAMD_CMD_NONE);
    /* The next right-click still opens the menu fresh. */
    YAMD_CHECK(wys_context_open(&app, ui, 2));
    (void)wys_frame_cmd(&app, ui);
    wys_tap_key(ui, CUI_KEY_DOWN);
    (void)wys_frame_cmd(&app, ui);
    wys_tap_key(ui, CUI_KEY_DOWN);
    (void)wys_frame_cmd(&app, ui);
    wys_tap_key(ui, CUI_KEY_ENTER);
    YAMD_CHECK_INT(wys_frame_cmd(&app, ui), YAMD_CMD_COPY);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* TC-WYS-016: the input-method path. Committed text is delivered the way the
 * platform delivers it (`cui_input_text`, not the internal push helper), goes
 * through the canvas capture into the document at the caret, and the candidate
 * window is told where the caret is in window points every frame the canvas
 * owns input. The candidate rectangle is checked against the caret the view
 * actually paints, in both the rendered and the source view. */
typedef struct wys_ime_probe {
    int calls;
    int changes;
    int have;
    cui_rect last;
} wys_ime_probe;

static void wys_ime_record(void *user, cui_rect caret) {
    wys_ime_probe *p = (wys_ime_probe *)user;
    p->calls++;
    if (!p->have || caret.x != p->last.x || caret.y != p->last.y || caret.w != p->last.w ||
        caret.h != p->last.h) {
        p->changes++;
        p->last = caret;
        p->have = 1;
    }
}

static void wys_ime_install(yamd_ui *ui, wys_ime_probe *probe, cui_platform_iface *iface) {
    memset(iface, 0, sizeof *iface);
    iface->user = probe;
    iface->set_text_input_rect = wys_ime_record;
    cui_set_platform(yamd_ui_ctx(ui), iface);
}

/* The rectangle the shell should have reported: the painted caret in window
 * points, clamped to the canvas the same way paint_document does. */
static void wys_ime_expect(const yamd_app *app, float *x, float *y, float *h) {
    float cx, cy, ch;
    if (app->shell.render) {
        double gx = 0.0, gy = 0.0, gh = 0.0;
        if (yamd_doc_view_caret(&app->shell.view, app->doc.caret, &gx, &gy, &gh) != 0) {
            *x = *y = *h = -1.0f;
            return;
        }
        cx = app->shell.canvas_x + (float)gx;
        cy = app->shell.canvas_y +
             (float)(gy - yamd_doc_view_scroll_y(&app->shell.view));
        ch = (float)gh;
    } else {
        cx = app->shell.canvas_x + app->shell.editor.caret_x;
        cy = app->shell.canvas_y + app->shell.editor.caret_y;
        ch = app->shell.editor.caret_h;
    }
    if (ch > 0.0f && ch <= app->shell.canvas_h) {
        if (cy < app->shell.canvas_y) cy = app->shell.canvas_y;
        if (cy + ch > app->shell.canvas_y + app->shell.canvas_h)
            cy = app->shell.canvas_y + app->shell.canvas_h - ch;
    }
    if (cx < app->shell.canvas_x) cx = app->shell.canvas_x;
    if (cx > app->shell.canvas_x + app->shell.canvas_w)
        cx = app->shell.canvas_x + app->shell.canvas_w;
    *x = cx;
    *y = cy;
    *h = ch;
}

static void wys_ime_check_at(const yamd_app *app, const wys_ime_probe *probe) {
    float x, y, h;
    YAMD_CHECK(probe->have);
    wys_ime_expect(app, &x, &y, &h);
    YAMD_CHECK(x >= 0.0f);
    if (!probe->have || x < 0.0f) return;
    YAMD_CHECK_NEAR(probe->last.x, x, 0.01);
    YAMD_CHECK_NEAR(probe->last.y, y, 0.01);
    YAMD_CHECK_NEAR(probe->last.w, 2.0, 0.01);
    YAMD_CHECK_NEAR(probe->last.h, h, 0.01);
}

static void case_ime_commit(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    wys_ime_probe probe;
    cui_platform_iface iface;
    float x0 = 0.0f, y0 = 0.0f, h0 = 0.0f;
    float x1 = 0.0f;
    int changes;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    memset(&probe, 0, sizeof probe);
    wys_ime_install(ui, &probe, &iface);
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "abc", 3), 1);
    app.doc.caret = app.doc.anchor = 3;

    /* Two frames: the first gives the canvas focus, the second paints and
     * reports the caret. With the caret parked at the end of "abc" the
     * candidate window sits on that caret. */
    wys_warm(&app, ui);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK(probe.calls > 0);
    wys_ime_check_at(&app, &probe);
    x0 = probe.last.x;
    y0 = probe.last.y;
    h0 = probe.last.h;

    /* Frames with no input must not jitter the candidate rectangle. */
    changes = probe.changes;
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_INT(probe.changes, changes);

    /* Committed IME text arrives through the platform entry point: it is
     * captured on the way in, inserted at the caret, and the caret moves past
     * the text by the next painted frame. */
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    cui_input_text(yamd_ui_ctx(ui), "中文");
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc");
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc中文");
    YAMD_CHECK_INT((int)app.doc.caret, 9);
    YAMD_CHECK_INT((int)app.doc.anchor, 9);
    YAMD_CHECK(app.doc.modified != 0);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    wys_frame_cmd(&app, ui);
    wys_ime_check_at(&app, &probe);
    YAMD_CHECK(probe.last.x > x0 + 1.0);
    YAMD_CHECK_NEAR(probe.last.y, y0, 0.01);
    YAMD_CHECK_NEAR(probe.last.h, h0, 0.01);

    /* A second commit continues at the new caret (continuous input). */
    x1 = probe.last.x;
    cui_input_text(yamd_ui_ctx(ui), "测试");
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc中文测试");
    YAMD_CHECK_INT((int)app.doc.caret, 15);
    wys_ime_check_at(&app, &probe);
    YAMD_CHECK(probe.last.x > x1 + 1.0);
    YAMD_CHECK_NEAR(probe.last.y, y0, 0.01);

    /* Backspace after a commit deletes one grapheme and leaves the candidate
     * window on the new caret. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_BACKSPACE, true, 0);
    wys_frame_cmd(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_BACKSPACE, false, 0);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc中文测");
    YAMD_CHECK_INT((int)app.doc.caret, 12);
    wys_ime_check_at(&app, &probe);

    /* Replacing a selection with committed text: "abc" with all three bytes
     * selected becomes "中文", caret after it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "abc", 3), 1);
    app.doc.anchor = 0;
    app.doc.caret = 3;
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    cui_input_text(yamd_ui_ctx(ui), "中文");
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "中文");
    YAMD_CHECK_INT((int)app.doc.caret, 6);
    wys_ime_check_at(&app, &probe);

    /* The source view reports its own caret: same text, same commit path,
     * candidate rectangle in the window space of the source canvas. */
    app.shell.render = 0;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "abc", 3), 1);
    app.doc.caret = app.doc.anchor = 3;
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    wys_ime_check_at(&app, &probe);
    x0 = probe.last.x;
    cui_input_text(yamd_ui_ctx(ui), "中文");
    wys_frame_cmd(&app, ui);
    wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "abc中文");
    YAMD_CHECK_INT((int)app.doc.caret, 9);
    wys_ime_check_at(&app, &probe);
    YAMD_CHECK(probe.last.x > x0 + 1.0);
    app.shell.render = 1;

    /* With no canvas focus, committed text is not the document's (CUI keeps
     * it for a focused field); the candidate hook is not called either. */
    cui_focus_id(yamd_ui_ctx(ui), 0);
    wys_frame_cmd(&app, ui);
    {
        int calls = probe.calls;
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "z", 1), 1);
        app.doc.caret = app.doc.anchor = 0;
        wys_frame_cmd(&app, ui);
        calls = probe.calls;
        cui_input_text(yamd_ui_ctx(ui), "中文");
        wys_frame_cmd(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "z");
        YAMD_CHECK_INT(probe.calls, calls);
        YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static double percentile(const double *sorted, int n, double fraction) {
    int index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return sorted[index];
}

/* TC-WYS-018: one key on the 10 MB document, through the same frame a window
 * runs, ten thousand times (docs/05 NFR-PERF-011/014, docs/06 §6.5.5).
 *
 * The mix alternates typing, Backspace and left/right movement around a fixed
 * point in the middle of D-L: every eight keys insert and delete two characters
 * one position apart and return the caret, so the document and the caret end
 * where they started while the edit path is exercised inside a paragraph, not
 * on a block boundary. The clock
 * half holds P50/P99/P99.9 to NFR-PERF-011; the structural half says the edit
 * really happened and that no full parse or index rebuild occurred while it
 * did - a timing number on a path that fell back to re-parsing 10 MB every key
 * would be a different measurement, not a slower one. */
#define WYS_EDIT_KEYS 10000
#define WYS_EDIT_BUDGET_P50_MS 6.0
#define WYS_EDIT_BUDGET_P99_MS 8.0
#define WYS_EDIT_BUDGET_P999_MS 16.7
#if defined(__SANITIZE_ADDRESS__)
#define WYS_EDIT_TIMED 0
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define WYS_EDIT_TIMED 0
#endif
#endif
#ifndef WYS_EDIT_TIMED
#define WYS_EDIT_TIMED 1
#endif

#if WYS_EDIT_TIMED
static int wys_edit_timing_enabled(void) {
    const char *v = getenv("YAMD_TEST_TIMING");
    return !(v && strcmp(v, "0") == 0);
}
#endif

static unsigned long long wys_text_hash(const char *text, size_t len) {
    unsigned long long h = 1469598103934665603ull;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= (unsigned char)text[i];
        h *= 1099511628211ull;
    }
    return h;
}

static void case_edit_latency(void) {
    char dir[512], path[600];
    const char *argv[8];
    yamd_app app;
    yamd_ui *ui;
    double *samples;
    double parse_before, index_before, total_before, sum = 0.0, p50, p99, p999;
    size_t start_len, mid = 0;
    unsigned rev_before;
    unsigned long long hash_before;
    char saved_mid_byte;
    int i, keys = WYS_EDIT_KEYS, rc, blocks_before, laid;

    if (yamd_test_temp_dir(dir, sizeof dir) != 0) {
        YAMD_CHECK(0);
        return;
    }
    snprintf(path, sizeof path, "%s/D-L.md", dir);
    argv[0] = YAMD_DATASET_PATH;
    argv[1] = "--kind";
    argv[2] = "D-L";
    argv[3] = "--seed";
    argv[4] = "1";
    argv[5] = "--out";
    argv[6] = path;
    argv[7] = NULL;
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    if (rc != 0) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    /* This case measures the edit path, not periodic file I/O: keep recovery
     * snapshots and timed autosave out of the measured frames. */
    app.settings_path[0] = '\0';
    app.settings.auto_save_interval = 0;
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.shell.render, 1);
    ui = yamd_ui_create(1080, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    /* One frame to parse and index, then put the caret inside a paragraph near
     * the middle and scroll it on screen. */
    wys_frame_cmd(&app, ui);
    {
        const char *base = yamd_doc_text(&app.doc);
        mid = app.doc.len / 2;
        while (mid < app.doc.len && base[mid] != ' ') mid++;
        if (mid >= app.doc.len) mid = app.doc.len / 2;
    }
    app.doc.caret = app.doc.anchor = mid;
    {
        double total = yamd_doc_view_total_height(&app.shell.view);
        yamd_doc_view_scroll_to(&app.shell.view,
                                total * (double)mid / (double)(app.doc.len ? app.doc.len : 1));
        wys_frame_cmd(&app, ui);
        {
            double x = 0.0, y = 0.0, h = 0.0;
            if (yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h) == 0)
                yamd_doc_view_scroll_to(&app.shell.view, y - 200.0 > 0 ? y - 200.0 : 0.0);
            wys_frame_cmd(&app, ui);
        }
    }
    start_len = app.doc.len;
    saved_mid_byte = yamd_doc_text(&app.doc)[mid];
    rev_before = app.doc.revision;
    total_before = yamd_doc_view_total_height(&app.shell.view);
    hash_before = wys_text_hash(yamd_doc_text(&app.doc), start_len);
    parse_before = yamd_doc_view_parse_ms(&app.shell.view);
    index_before = yamd_doc_view_index_ms(&app.shell.view);
    blocks_before = yamd_doc_view_block_count(&app.shell.view);
    YAMD_CHECK(blocks_before > 50000);
    YAMD_CHECK(parse_before > 0.0);

    samples = (double *)malloc(sizeof *samples * (size_t)keys);
    YAMD_CHECK(samples != NULL);
    if (!samples) {
        yamd_ui_destroy(ui);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
#if !WYS_EDIT_TIMED
    keys = 1000; /* sanitizer build: still walks the incremental path, no clock verdict */
#else
    if (!wys_edit_timing_enabled()) keys = 1000;
#endif

    for (i = 0; i < keys; i++) {
        double t0;
        switch (i % 8) {
        case 0: yamd_ui_push_text(ui, "a"); break;
        case 1: yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0); break;
        case 2: yamd_ui_push_key(ui, YAMD_UI_KEY_RIGHT, 0, 0, 0); break;
        case 3: yamd_ui_push_text(ui, "b"); break;
        case 4: yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0); break;
        case 5: yamd_ui_push_key(ui, YAMD_UI_KEY_LEFT, 0, 0, 0); break;
        case 6: yamd_ui_push_key(ui, YAMD_UI_KEY_RIGHT, 0, 0, 0); break;
        default: yamd_ui_push_key(ui, YAMD_UI_KEY_LEFT, 0, 0, 0); break;
        }
        t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        samples[i] = (yamd_clock_system() - t0) * 1000.0;
        sum += samples[i];
    }

    /* The keys landed: each eight-key cycle inserts and deletes two
     * characters, so the document text and the laid-out height end exactly
     * where they started, while the revision counter proves every edit ran.
     * (The caret can drift a few bytes where left/right step over hidden
     * markup, which is why the restored text is checked, not the offset.) */
    YAMD_CHECK_INT((int)(app.doc.len - start_len), 0);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(app.doc.revision >= rev_before + (unsigned)keys / 2);
    YAMD_CHECK(app.doc.caret > 0 && app.doc.caret < app.doc.len);
    YAMD_CHECK_INT(yamd_doc_text(&app.doc)[mid], saved_mid_byte);
    YAMD_CHECK(wys_text_hash(yamd_doc_text(&app.doc), app.doc.len) == hash_before);
    YAMD_CHECK_NEAR(yamd_doc_view_total_height(&app.shell.view), total_before, 0.01);
    /* No edit fell back to a full parse or a fresh index: the two one-shot
     * timings are still the ones taken around the open frame. */
    YAMD_CHECK(yamd_doc_view_parse_ms(&app.shell.view) == parse_before);
    YAMD_CHECK(yamd_doc_view_index_ms(&app.shell.view) == index_before);
    YAMD_CHECK_INT(yamd_doc_view_block_count(&app.shell.view), blocks_before);
    laid = yamd_doc_view_laid_count(&app.shell.view);
    YAMD_CHECK(laid > 0);
    YAMD_CHECK(laid < 200);

    qsort(samples, (size_t)keys, sizeof samples[0], compare_double);
    p50 = percentile(samples, keys, 0.50);
    p99 = percentile(samples, keys, 0.99);
    p999 = percentile(samples, keys, 0.999);
#if WYS_EDIT_TIMED
    if (wys_edit_timing_enabled()) {
        YAMD_CHECK(p50 <= WYS_EDIT_BUDGET_P50_MS);
        YAMD_CHECK(p99 <= WYS_EDIT_BUDGET_P99_MS);
        YAMD_CHECK(p999 <= WYS_EDIT_BUDGET_P999_MS);
    } else {
        yamd_test_note("shared-runner timing: the edit times above are measured, not judged");
    }
#else
    yamd_test_note("sanitizer build: the edit times above are measured, not judged");
#endif
    yamd_test_note("D-L 1080x720: keys=%d blocks=%d laid=%d median=%.2f p99=%.2f p99.9=%.2f "
                   "max=%.2f mean=%.2f ms",
                   keys, blocks_before, laid, p50, p99, p999, samples[keys - 1],
                   sum / (double)keys);

    free(samples);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-WYS-019 smoke: random keys and editing commands over the M4 model. The
 * full acceptance run is the separate `yamd_wys_fuzz` CTest executable at one
 * million operations; this in-process batch keeps `yamd_tests` fast while
 * giving the suite a deterministic replay if the fuzzer regresses. */
static void case_wys_fuzz_smoke(void) {
    yamd_wys_fuzz_stats st;
    char err[512];
    int rc;

    err[0] = '\0';
    rc = yamd_wys_fuzz_run(20000, 20261216ull, &st, err, sizeof err, 1);
    if (rc != 0) yamd_test_note("%s", err);
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK_INT((int)st.iterations, 20000);
    /* The run actually reached every operation class and every invariant. */
    YAMD_CHECK(st.text_ops > 2000);
    YAMD_CHECK(st.key_ops > 3000);
    YAMD_CHECK(st.command_ops > 1000);
    YAMD_CHECK(st.command_edits > 100);
    YAMD_CHECK(st.edit_steps > 2000);
    YAMD_CHECK(st.i1_checks > 20000);
    YAMD_CHECK(st.i3_checks > 20000);
    YAMD_CHECK(st.i5_checks > 1000);
    YAMD_CHECK(st.i8_checks > 20000);
    YAMD_CHECK(st.undo_steps > 1000);
    YAMD_CHECK(st.redo_steps > 1000);
    YAMD_CHECK(st.undo_cmds > 0);
}

/* ---- caret blink (TC-WYS-037) ---- */

static void blink_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static int blink_caret_ink(yamd_app *app, yamd_ui *ui, unsigned char *rgba) {
    int px, py;
    yamd_rgba at, blank;
    yamd_ui_render(ui, rgba, 800, 600);
    if (app->shell.render) {
        double x = 0.0, y = 0.0, h = 0.0;
        if (yamd_doc_view_caret(&app->shell.view, app->doc.caret, &x, &y, &h) != 0) return -1;
        px = (int)app->shell.canvas_x + (int)x;
        py = (int)app->shell.canvas_y +
             (int)(y - yamd_doc_view_scroll_y(&app->shell.view) + h * 0.5);
    } else {
        px = (int)(app->shell.canvas_x + app->shell.editor.caret_x);
        py = (int)(app->shell.canvas_y + app->shell.editor.caret_y +
                   app->shell.editor.caret_h * 0.5f);
    }
    /* The caret is two points wide; four points right of its start the line is
     * blank (the caret sits between spaces), whichever renderer drew it and
     * whatever that renderer's exact ink token is. */
    at = pixel_at(rgba, 800, px + 1, py);
    blank = pixel_at(rgba, 800, px + 5, py);
    return same_ink(at, blank) ? 0 : 1;
}

/* TC-WYS-037: the caret blinks. After activity it is solid; idle for 0.53s it
 * disappears for 0.53s and returns; moving the caret resets it to visible. Both
 * the rendered view (overlay bar) and the source view (CUI rect) follow the
 * same phase, and an idle frame schedules the next toggle through CUI's
 * wakeup instead of asking for continuous redraws. */
static void case_caret_blink(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    unsigned char *rgba;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    rgba = (unsigned char *)malloc(800u * 600u * 4u);
    YAMD_CHECK(rgba != NULL);
    if (!rgba) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return;
    }
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a    b\n", 7), 1);
    app.doc.caret = app.doc.anchor = 3; /* between spaces, clear of glyphs */
    blink_frame(&app, ui);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 1);
    YAMD_CHECK(cui_next_wakeup(yamd_ui_ctx(ui)) > 0.01f &&
               cui_next_wakeup(yamd_ui_ctx(ui)) <= 0.531f);
    /* 32 more frames (33 total, 0.55s): the blink's dark half. */
    for (i = 0; i < 32; i++) blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.caret_blink_on, 0);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 0);
    /* 32 more frames: visible again. */
    for (i = 0; i < 32; i++) blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.caret_blink_on, 1);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 1);
    /* Moving the caret during the dark half resets it to visible at once. */
    for (i = 0; i < 32; i++) blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.caret_blink_on, 0);
    app.doc.caret = app.doc.anchor = 2;
    blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.caret_blink_on, 1);
    blink_frame(&app, ui); /* still in the fresh cycle's visible half */
    YAMD_CHECK_INT(app.shell.caret_blink_on, 1);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 1);
    /* Source mode uses the same clock and visibility flag. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.editor.caret_visible, 1);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 1);
    for (i = 0; i < 32; i++) blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.editor.caret_visible, 0);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 0);
    for (i = 0; i < 32; i++) blink_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.editor.caret_visible, 1);
    YAMD_CHECK_INT(blink_caret_ink(&app, ui, rgba), 1);

    free(rgba);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-038: marker characters only become blocks once a space follows them.
 * Typing "-", "1." or ">" on a line is ordinary paragraph text; adding the
 * space turns it into an empty list item ("- ", "1. ") or quote ("> "). An
 * empty list item or quote line is still a line of the rendered document:
 * it has a body line of height (so the next block does not draw over it and
 * the quote bar covers it) and keeps the caret inside itself, after the
 * marker instead of below the whole block. */
static void case_empty_marker_lines(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const yamd_box *b;
    double x, y, h, top;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* "-" alone is a paragraph character, not a list item. */
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "-");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "-");
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) {
        YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_PARAGRAPH);
        YAMD_CHECK_NEAR(b->h, 25.6, 0.01);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK(y >= top && y < top + 25.6);

    /* The space turns the same line into an empty list item. */
    yamd_ui_push_text(ui, " ");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- ");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) {
        YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_LIST);
        YAMD_CHECK_NEAR(b->h, 25.6, 0.01);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 48.0, 0.01);
    YAMD_CHECK(y >= top && y < top + 25.6);
    YAMD_CHECK_NEAR(y, top + 4.8, 0.01);

    /* "1." is the ordered counterpart: plain text until the space arrives. */
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "1.");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1.");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_PARAGRAPH);
    yamd_ui_push_text(ui, " ");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. ");
    YAMD_CHECK_INT((int)app.doc.caret, 3);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) {
        YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_LIST);
        YAMD_CHECK_NEAR(b->h, 25.6, 0.01);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 48.0, 0.01);
    YAMD_CHECK(y >= top && y < top + 25.6);

    /* An empty second item owns its own row under the first item. */
    yamd_doc_set_text(&app.doc, "- a\n- ", 6);
    app.doc.caret = app.doc.anchor = 6;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) YAMD_CHECK_NEAR(b->h, 51.2, 0.01);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 48.0, 0.01);
    YAMD_CHECK(y >= top + 25.6 && y < top + 51.2);

    /* ">" alone is ordinary text too: Enter after it starts a new paragraph
     * instead of treating the line as a quote. */
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, ">");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), ">");
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_PARAGRAPH);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), ">\n\n");
    YAMD_CHECK_INT((int)app.doc.caret, 3);

    /* The space starts the quote, and it draws its bar before any text. */
    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "> ");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "> ");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) {
        YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_QUOTE);
        YAMD_CHECK_NEAR(b->h, 45.6, 0.01); /* 25.6 + 2 x 10 inner vertical padding */
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 48.0, 0.01);
    YAMD_CHECK(y >= top + 10.0 && y < top + 10.0 + 25.6);

    /* Enter in a quote: the new quoted line is inside the quote box, below the
     * first paragraph, so the bar covers the caret's line. */
    yamd_doc_set_text(&app.doc, "> quoted\n", 9);
    app.doc.caret = app.doc.anchor = 8;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "> quoted\n>\n> \n");
    YAMD_CHECK_INT((int)app.doc.caret, 13);
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    top = yamd_doc_view_block_top(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) {
        YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_QUOTE);
        YAMD_CHECK(b->h > 50.0);
    }
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    YAMD_CHECK_NEAR(x, 48.0, 0.01);
    YAMD_CHECK(y > top + 35.6);
    YAMD_CHECK(y + h <= top + 10.0 + 63.2 + 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-WYS-040: leading spaces stay paragraph text in Typora-mode editing. A
 * line typed as several spaces followed by words used to flip into an
 * indented code block; fenced code (Ctrl+Shift+K / ```) is the only code
 * block syntax there. The leading spaces stay visible and the caret advances
 * through them into the text. */
static void case_indented_text_not_code(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const yamd_box *b;
    double x0 = 0, y0 = 0, h0 = 0, x1 = 0, y1 = 0, h1 = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    yamd_doc_set_text(&app.doc, "", 0);
    app.doc.caret = app.doc.anchor = 0;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    yamd_ui_push_text(ui, "    ");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "    ");
    YAMD_CHECK_INT((int)app.doc.caret, 4);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x0, &y0, &h0), 0);

    yamd_ui_push_text(ui, "单独的");
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "    单独的");
    YAMD_CHECK_INT((int)app.doc.caret, (int)(4 + strlen("单独的")));
    YAMD_CHECK_INT(yamd_md_block_count(app.shell.view.md), 1);
    if (yamd_md_block_count(app.shell.view.md) == 1) {
        size_t bs = 0, be = 0;
        const yamd_md_node *node = yamd_md_block_at(app.shell.view.md, 0, &bs, &be);
        YAMD_CHECK(node != NULL);
        if (node) YAMD_CHECK_INT((int)node->type, (int)YAMD_MD_PARAGRAPH);
        YAMD_CHECK_INT((int)bs, 0);
    }
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_PARAGRAPH);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x1, &y1, &h1), 0);
    YAMD_CHECK(x1 > x0 + 0.01);

    /* A second deeply indented line is paragraph continuation, not code. */
    {
        const char *two = "    单独的\n    第二行\n";
        yamd_doc_set_text(&app.doc, two, strlen(two));
        app.doc.caret = app.doc.anchor = strlen(two);
    }
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_INT(yamd_md_block_count(app.shell.view.md), 1);
    if (yamd_md_block_count(app.shell.view.md) == 1) {
        size_t bs = 0, be = 0;
        const yamd_md_node *node = yamd_md_block_at(app.shell.view.md, 0, &bs, &be);
        YAMD_CHECK(node != NULL);
        if (node) YAMD_CHECK_INT((int)node->type, (int)YAMD_MD_PARAGRAPH);
    }
    b = yamd_doc_view_block_box(&app.shell.view, 0);
    YAMD_CHECK(b != NULL);
    if (b) YAMD_CHECK_INT((int)b->role, YAMD_BOX_ROLE_PARAGRAPH);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Walks the laid-out runs of block `index` and concatenates their text into
 * `buf` (for asserting which source bytes are visible on the canvas). */
static void wys_block_run_text(const yamd_box *b, char *buf, size_t cap) {
    const yamd_box *c;
    if (!b || cap == 0) return;
    if (b->type == YAMD_BOX_RUN && b->text) strncat(buf, b->text, cap - strlen(buf) - 1);
    for (c = b->first_child; c; c = c->next) {
        wys_block_run_text(c, buf, cap);
        if (strlen(buf) >= cap - 1) break;
    }
}

static int wys_find_key(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command cmd;
    cui_input_key(ctx, key, true, mods);
    cmd = wys_frame_cmd(app, ui);
    cui_input_key(ctx, key, false, mods);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0); /* release Ctrl/Shift so fields accept text */
    if (cmd != YAMD_CMD_NONE) yamd_app_command(app, cmd);
    (void)wys_frame_cmd(app, ui);
    return cmd;
}

/* TC-FIND-001: literal search counts all matches, highlights them on the
 * canvas, Ctrl+F opens the bar, typing in the field finds immediately, F3 /
 * Shift+F3 cycle, Esc closes the bar leaving the current match selected. */
static void case_find_literal_bar(void) {
    /* FR-FIND-001 */
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1100, 800, 1.0f);
    cui_ctx *ctx = ui ? yamd_ui_ctx(ui) : NULL;
    const char *text = "中文 abc 中文 Chinese 中文 Abc ab\n";
    size_t expect_s = 0, expect_e = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, text, strlen(text)), 1);
    app.doc.caret = app.doc.anchor = 0;
    wys_warm(&app, ui);

    /* Pure literal search helper: non-overlapping, case and whole-word. */
    {
        yamd_text_span *sp = NULL;
        int n = yamd_search_text_find(text, strlen(text), "中文", 1, 0, &sp);
        YAMD_CHECK_INT(n, 3);
        YAMD_CHECK(sp != NULL);
        free(sp);
        sp = NULL;
        n = yamd_search_text_find(text, strlen(text), "abc", 0, 1, &sp);
        YAMD_CHECK_INT(n, 2);
        free(sp);
        sp = NULL;
        n = yamd_search_text_find(text, strlen(text), "ab", 1, 1, &sp);
        YAMD_CHECK_INT(n, 1);
        free(sp);
        sp = NULL;
        n = yamd_search_text_find(text, strlen(text), "", 0, 0, &sp);
        YAMD_CHECK_INT(n, 0);
        YAMD_CHECK(sp == NULL);
    }

    /* Real Ctrl+F shortcut reaches the command table entry. */
    YAMD_CHECK_INT(wys_find_key(&app, ui, CUI_KEY_F, CUI_MOD_PRIMARY), YAMD_CMD_FIND);
    YAMD_CHECK(app.shell.find_open);
    YAMD_CHECK_FALSE(yamd_shell_modal_open(&app.shell));

    /* Type the query into the focused find input through CUI text events. */
    cui_input_text(ctx, "中文");
    (void)wys_frame_cmd(&app, ui); /* input sees text and marks CUI_CHANGED */
    (void)wys_frame_cmd(&app, ui); /* app drains find_count_dirty after build */
    YAMD_CHECK_INT(app.shell.find_match_count, 3);
    YAMD_CHECK_INT(app.shell.find_match_index, 0);
    YAMD_CHECK_INT(app.doc.anchor, 0);
    YAMD_CHECK_INT((int)(app.doc.caret - app.doc.anchor), 6);
    YAMD_CHECK_INT((int)app.shell.view.match_count, 3);
    YAMD_CHECK(app.shell.view.match_spans != NULL);

    /* F3 advances with wrap; Shift+F3 goes back. */
    wys_find_key(&app, ui, CUI_KEY_F3, 0);
    YAMD_CHECK_INT(app.shell.find_match_index, 1);
    wys_find_key(&app, ui, CUI_KEY_F3, 0);
    YAMD_CHECK_INT(app.shell.find_match_index, 2);
    wys_find_key(&app, ui, CUI_KEY_F3, 0);
    YAMD_CHECK_INT(app.shell.find_match_index, 0);
    wys_find_key(&app, ui, CUI_KEY_F3, CUI_MOD_SHIFT);
    YAMD_CHECK_INT(app.shell.find_match_index, 2);
    expect_s = app.shell.find_matches[2].start;
    expect_e = app.shell.find_matches[2].end;
    YAMD_CHECK_INT((int)app.doc.anchor, (int)expect_s);
    YAMD_CHECK_INT((int)app.doc.caret, (int)expect_e);

    /* Esc closes the bar and keeps the current match selected. */
    wys_tap_key(ui, CUI_KEY_ESCAPE);
    (void)wys_frame_cmd(&app, ui);
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_FALSE(app.shell.find_open);
    YAMD_CHECK(app.doc.anchor == expect_s && app.doc.caret == expect_e);
    YAMD_CHECK_INT(cui_focused_id(ctx), app.shell.canvas_id);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-FIND-004: replace all runs in one transaction, leaving no match behind
 * and restoring every original byte with a single undo. Replace One replaces
 * only the selected match. */
static void case_find_replace_transaction(void) {
    /* FR-FIND-002 */
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1100, 800, 1.0f);
    const char *src = "foo food foo foo\n";

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = 0;
    wys_warm(&app, ui);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REPLACE), 1);
    YAMD_CHECK(app.shell.find_open);
    YAMD_CHECK_INT(app.shell.find_replace_mode, 1);
    do { char *dst_p = app.shell.find_query; size_t mn = strlen("foo"); if (mn >= sizeof app.shell.find_query) mn = sizeof app.shell.find_query - 1; memcpy(dst_p, "foo", mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = app.shell.find_replacement; size_t mn = strlen("bar"); if (mn >= sizeof app.shell.find_replacement) mn = sizeof app.shell.find_replacement - 1; memcpy(dst_p, "bar", mn); dst_p[mn] = '\0'; } while (0);
    app.shell.find_whole_word = 1;
    app.shell.find_count_dirty = 1;
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_INT(app.shell.find_match_count, 3); /* word "food" excluded */

    /* Replace One replaces the first match and moves to the next one. */
    app.shell.find_action = YAMD_FIND_ACT_REPLACE_ONE;
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "bar food foo foo\n");
    YAMD_CHECK_INT(app.shell.find_match_count, 2);
    YAMD_CHECK_INT(app.shell.find_match_index, 0);

    /* Replace All replaces the remaining two together in one undo step. */
    app.shell.find_action = YAMD_FIND_ACT_REPLACE_ALL;
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "bar food bar bar\n");
    YAMD_CHECK_INT(app.shell.find_match_count, 0);
    YAMD_CHECK(app.doc.modified);

    /* ONE undo reverts both Replace All edits while keeping Replace One's
     * edit; a second undo then reverts Replace One and empties the stack. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "bar food foo foo\n");
    YAMD_CHECK(yamd_doc_can_undo(&app.doc));
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "foo food foo foo\n");
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&app.doc));

    /* The read-only guard blocks replacement. */
    app.doc.readonly_user = 1;
    do { char *dst_p = app.shell.find_query; size_t mn = strlen("foo"); if (mn >= sizeof app.shell.find_query) mn = sizeof app.shell.find_query - 1; memcpy(dst_p, "foo", mn); dst_p[mn] = '\0'; } while (0);
    app.shell.find_count_dirty = 1;
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK(app.shell.find_match_count > 0);
    app.shell.find_action = YAMD_FIND_ACT_REPLACE_ALL;
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "foo food foo foo\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-FIND-005: a match inside a link's hidden URL expands the link's source
 * markers on the canvas so the URL text is visible while the match is current. */
static void case_find_hidden_url_expands(void) {
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1100, 800, 1.0f);
    const char *src = "详见 [文档](https://example.com/guide) 链接。\n";
    const char *needle = "example.com";
    const char *hit = strstr(src, needle);
    char shown[512];
    size_t pos;

    YAMD_CHECK(ui != NULL && hit != NULL);
    if (!ui || !hit) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = 0;
    wys_warm(&app, ui);

    /* Before searching, the URL is hidden from the laid-out runs. */
    pos = (size_t)(hit - src);
    shown[0] = '\0';
    wys_block_run_text(yamd_doc_view_block_box(&app.shell.view, 0), shown, sizeof shown);
    YAMD_CHECK(strstr(shown, needle) == NULL);

    do { char *dst_p = app.shell.find_query; size_t mn = strlen(needle); if (mn >= sizeof app.shell.find_query) mn = sizeof app.shell.find_query - 1; memcpy(dst_p, needle, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_FIND), 1);
    YAMD_CHECK_INT(app.shell.find_match_count, 1);
    YAMD_CHECK_INT((int)app.doc.anchor, (int)pos);
    (void)wys_frame_cmd(&app, ui);
    (void)wys_frame_cmd(&app, ui);
    shown[0] = '\0';
    wys_block_run_text(yamd_doc_view_block_box(&app.shell.view, 0), shown, sizeof shown);
    YAMD_CHECK(strstr(shown, needle) != NULL);
    YAMD_CHECK(app.shell.view.match_count == 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Total darkness (background minus ink) summed over one line's vertical band. */
static long long wys_line_darkness(const yamd_canvas *cv, double y_doc, double h, double scroll_y) {
    int y0 = (int)floor(y_doc - scroll_y) - 4;
    int y1 = (int)ceil(y_doc + h - scroll_y) + 4;
    int x, y;
    long long sum = 0;
    if (y0 < 0) y0 = 0;
    if (y1 > cv->height) y1 = cv->height;
    for (y = y0; y < y1; y++) {
        for (x = 24; x < cv->width - 24; x++) {
            yamd_rgba c = yamd_canvas_at(cv, x, y);
            int d = 765 - ((int)c.r + (int)c.g + (int)c.b);
            if (d > 0) sum += d;
        }
    }
    return sum;
}

/* TC-FIND-009: focus mode fades text in blocks other than the caret's block,
 * leaves the focused block unchanged, and never alters layout geometry. */
static void case_focus_mode_dimming(void) {
    /* FR-WYS-004 */
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1200, 900, 1.0f);
    char md[2048];
    char *w = md;
    double x = 0, y = 0, h = 0, ax = 0, ay = 0, ah = 0, other_y = 0, other_y_after = 0;
    long long ink_other_off, ink_other_on, ink_active_off, ink_active_on;
    size_t p1_pos, p5_pos;
    int p;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (p = 0; p < 8; p++) {
        int n = snprintf(w, (size_t)(md + sizeof md - w), "Paragraph %d with enough visible text for dimming checks.\n\n", p);
        w += n;
    }
    yamd_app_init(&app);
    YAMD_CHECK(yamd_app_load_fonts(&app) != NULL);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, md, (size_t)(w - md)), 1);
    p1_pos = (size_t)(strstr(md, "Paragraph 1") - md);
    p5_pos = (size_t)(strstr(md, "Paragraph 5") - md);
    app.doc.caret = app.doc.anchor = p1_pos + 2;
    app.shell.render = 1;
    app.shell.view.follow = 1;
    wys_warm(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_paint(&app.shell.view, ui, 0, 0, 1000, 800), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, p1_pos + 2, &x, &y, &h), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, p5_pos + 2, &x, &other_y, &h), 0);
    ink_active_off = wys_line_darkness(&app.shell.view.canvas, y, h, app.shell.view.scroll_y);
    ink_other_off = wys_line_darkness(&app.shell.view.canvas, other_y, h, app.shell.view.scroll_y);
    YAMD_CHECK(ink_active_off > 1000);
    YAMD_CHECK(ink_other_off > 1000);

    /* Real F8 key opens focus mode through the keymap and command table. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        yamd_shell_command cmd;
        cui_input_key(ctx, CUI_KEY_F8, true, 0);
        cmd = wys_frame_cmd(&app, ui);
        cui_input_key(ctx, CUI_KEY_F8, false, 0);
        YAMD_CHECK_INT(cmd, YAMD_CMD_FOCUS_MODE);
        if (cmd != YAMD_CMD_NONE) YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    }
    YAMD_CHECK_INT(app.shell.view.focus_mode, 1);
    YAMD_CHECK_INT(yamd_doc_view_paint(&app.shell.view, ui, 0, 0, 1000, 800), 0);

    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, p1_pos + 2, &ax, &ay, &ah), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, p5_pos + 2, &x, &y, &h), 0);
    ink_active_on = wys_line_darkness(&app.shell.view.canvas, ay, ah, app.shell.view.scroll_y);
    ink_other_on = wys_line_darkness(&app.shell.view.canvas, y, h, app.shell.view.scroll_y);
    other_y_after = y;

    YAMD_CHECK(ink_other_on < ink_other_off * 0.45);
    YAMD_CHECK(ink_active_on > ink_active_off * 0.85);
    YAMD_CHECK(other_y_after == other_y); /* focus mode never changes layout */

    /* F8 again switches focus mode back off. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_FOCUS_MODE), 1);
    YAMD_CHECK_INT(app.shell.view.focus_mode, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-FIND-010: typewriter mode keeps the caret's line at the viewport's middle
 * as the caret moves; strict mode also re-centres after wheel scrolling. */
static void case_typewriter_centering(void) {
    /* FR-WYS-005 */
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1200, 900, 1.0f);
    char md[4096];
    char *w = md;
    int p;
    double x = 0, y = 0, h = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    for (p = 0; p < 90; p++) {
        int n = snprintf(w, (size_t)(md + sizeof md - w), "line %d sample text\n\n", p);
        w += n;
    }
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, md, (size_t)(w - md)), 1);
    app.doc.caret = app.doc.anchor = 400;
    app.shell.render = 1;
    wys_warm(&app, ui);

    /* F9 via real shortcut. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_input_key(ctx, CUI_KEY_F9, true, 0);
        {
            yamd_shell_command cmd = wys_frame_cmd(&app, ui);
            cui_input_key(ctx, CUI_KEY_F9, false, 0);
            YAMD_CHECK_INT(cmd, YAMD_CMD_TYPEWRITER_MODE);
            if (cmd != YAMD_CMD_NONE) yamd_app_command(&app, cmd);
        }
    }
    YAMD_CHECK_INT(app.shell.view.typewriter, 1);
    (void)wys_frame_cmd(&app, ui);
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    {
        double screen_mid = y + h * 0.5 - app.shell.view.scroll_y;
        double vp_mid = app.shell.view.height * 0.5;
        YAMD_CHECK(screen_mid > vp_mid - 35.0 && screen_mid < vp_mid + 35.0);
    }

    /* Move the caret a few lines down: its line returns to the fixed middle. */
    app.doc.caret = app.doc.anchor = 400 + 10 * 19;
    app.shell.view.caret = app.doc.caret;
    (void)wys_frame_cmd(&app, ui);
    (void)wys_frame_cmd(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    {
        double screen_mid = y + h * 0.5 - app.shell.view.scroll_y;
        double vp_mid = app.shell.view.height * 0.5;
        YAMD_CHECK(screen_mid > vp_mid - 35.0 && screen_mid < vp_mid + 35.0);
    }

    /* Strict centre-keeping (Shift+F9) snaps back after wheel scrolling. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TYPEWRITER_STRICT), 1);
    YAMD_CHECK_INT(app.shell.view.typewriter_strict, 1);
    (void)yamd_doc_view_scroll_by(&app.shell.view, 180.0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&app.shell.view, ui, 0, 0, 1000, 800), 0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &x, &y, &h), 0);
    {
        double screen_mid = y + h * 0.5 - app.shell.view.scroll_y;
        double vp_mid = app.shell.view.height * 0.5;
        YAMD_CHECK(screen_mid > vp_mid - 35.0 && screen_mid < vp_mid + 35.0);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-FIND-002: regular-expression search matches and groups, Regex option in
 * the find bar, $1 group replacement (one undo restores all), and invalid
 * patterns reporting an error without touching the document. */
static void case_find_regex_search(void) {
    /* FR-FIND-002 */
    const char *sample = "id=12 item-345 end\n中文abc 中文 1234 abc ABC\n";
    yamd_text_span *sp = NULL;
    char err[128];
    char repl[256];
    yamd_regex *re;
    int n;

    /* \d+ finds all digit runs with exact UTF-8-aligned byte spans. */
    re = yamd_regex_compile("\\d+", 1, err, sizeof err);
    YAMD_CHECK(re != NULL);
    if (!re) return;
    n = yamd_regex_find(re, sample, strlen(sample), 0, &sp);
    YAMD_CHECK_INT(n, 3);
    YAMD_CHECK(n == 3 && sp[0].end - sp[0].start == 2 && sp[1].end - sp[1].start == 3);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    /* Capturing groups and $1/$2/$$/$0 expansion. */
    re = yamd_regex_compile("([a-z]+)-(\\d+)", 1, err, sizeof err);
    YAMD_CHECK(re != NULL);
    if (!re) return;
    n = yamd_regex_find(re, "item-345 other-7", 16, 0, &sp);
    YAMD_CHECK_INT(n, 2);
    YAMD_CHECK_INT(yamd_regex_expand_at(re, "item-345 other-7", 16, sp[0].start, 0,
                                       "$2:$1/$0/$$", repl, sizeof repl), 19);
    YAMD_CHECK_STR(repl, "345:item/item-345/$");
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    /* Greedy vs lazy quantifiers and leftmost-first alternation. */
    re = yamd_regex_compile("a.*b", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "ab ab", 5, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 1);
    if (n == 1) YAMD_CHECK(sp[0].start == 0 && sp[0].end == 5);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    re = yamd_regex_compile("a.*?b", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "ab ab", 5, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 2);
    if (n == 2) YAMD_CHECK(sp[0].start == 0 && sp[0].end == 2 && sp[1].start == 3 && sp[1].end == 5);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    re = yamd_regex_compile("(?:ab|cd)+", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "zabcdaby", 8, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 1);
    if (n == 1) YAMD_CHECK(sp[0].start == 1 && sp[0].end == 7);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    /* Inline (?i) flag and non-participating group expands to empty. */
    re = yamd_regex_compile("(?i:ab)c|(x)", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "ABc ABC x", 9, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 2);
    if (n == 2) {
        YAMD_CHECK_INT(yamd_regex_expand_at(re, "ABc ABC x", 9, sp[0].start, 0,
                                            "<$1>", repl, sizeof repl), 2);
        YAMD_CHECK_STR(repl, "<>");
        YAMD_CHECK_INT(yamd_regex_expand_at(re, "ABc ABC x", 9, sp[1].start, 0,
                                            "<$1>", repl, sizeof repl), 3);
        YAMD_CHECK_STR(repl, "<x>");
    }
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    /* Dot and character classes consume whole UTF-8 characters. */
    re = yamd_regex_compile(".", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "中文", 6, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 2);
    if (n == 2) YAMD_CHECK(sp[0].start == 0 && sp[0].end == 3 && sp[1].start == 3 && sp[1].end == 6);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    re = yamd_regex_compile("[中文]+", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "中文ab中", 11, 0, &sp) : -1;
    YAMD_CHECK_INT(n, 2);
    if (n == 2) YAMD_CHECK(sp[0].start == 0 && sp[0].end == 6 && sp[1].start == 8 && sp[1].end == 11);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    re = yamd_regex_compile("\\bfoo\\b", 1, err, sizeof err);
    n = re ? yamd_regex_find(re, "foo food foo", 12, 1, &sp) : -1;
    YAMD_CHECK_INT(n, 2);
    free(sp);
    sp = NULL;
    yamd_regex_free(re);

    /* Invalid syntax returns NULL with a diagnostic. */
    YAMD_CHECK(yamd_regex_compile("(", 1, err, sizeof err) == NULL);
    YAMD_CHECK(err[0] != '\0');
    YAMD_CHECK(yamd_regex_compile("[a-", 1, err, sizeof err) == NULL);
    YAMD_CHECK(yamd_regex_compile("a{5,2}", 1, err, sizeof err) == NULL);
    YAMD_CHECK(yamd_regex_compile("*abc", 1, err, sizeof err) == NULL);

    /* End-to-end find bar with Regex flag + $1 Replace All in one undo. */
    {
        yamd_app app;
        yamd_ui *ui = yamd_ui_create(1100, 800, 1.0f);
        const char *src = "v1=10 v2=20\n";
        YAMD_CHECK(ui != NULL);
        if (!ui) return;
        yamd_app_init(&app);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
        app.doc.caret = app.doc.anchor = 0;
        wys_warm(&app, ui);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_FIND), 1);
        snprintf(app.shell.find_query, sizeof app.shell.find_query, "v(\\d)=(\\d+)");
        app.shell.find_regex = 1;
        app.shell.find_count_dirty = 1;
        (void)wys_frame_cmd(&app, ui);
        YAMD_CHECK_INT(app.shell.find_match_count, 2);
        YAMD_CHECK_FALSE(app.shell.find_regex_error);

        /* Invalid regex clears highlights and shows error, never mutates doc. */
        snprintf(app.shell.find_query, sizeof app.shell.find_query, "(unclosed");
        app.shell.find_count_dirty = 1;
        (void)wys_frame_cmd(&app, ui);
        YAMD_CHECK_INT(app.shell.find_match_count, 0);
        YAMD_CHECK(app.shell.find_regex_error != 0);
        YAMD_CHECK_INT(app.shell.view.match_count, 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);
        app.shell.find_action = YAMD_FIND_ACT_REPLACE_ALL;
        (void)wys_frame_cmd(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

        /* Valid regex replacement with group references, one undo restores. */
        snprintf(app.shell.find_query, sizeof app.shell.find_query, "v(\\d)=(\\d+)");
        snprintf(app.shell.find_replacement, sizeof app.shell.find_replacement, "$2:$1");
        app.shell.find_replace_mode = 1;
        app.shell.find_count_dirty = 1;
        (void)wys_frame_cmd(&app, ui);
        YAMD_CHECK_FALSE(app.shell.find_regex_error);
        YAMD_CHECK_INT(app.shell.find_match_count, 2);
        app.shell.find_action = YAMD_FIND_ACT_REPLACE_ALL;
        (void)wys_frame_cmd(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "10:1 20:2\n");
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }
}

/* TC-FIND-003: pathological nested quantifiers over a long non-matching string
 * finish within 100 ms (linear-time NFA, no exponential backtracking). */
static void case_find_regex_pathological(void) {
    size_t alen = 40000;
    char *text = (char *)malloc(alen + 8);
    yamd_text_span *sp = NULL;
    yamd_regex *re;
    char err[128];
    double t0, t1;
    int n;

    YAMD_CHECK(text != NULL);
    if (!text) return;
    memset(text, 'a', alen);
    text[alen] = 'X';
    text[alen + 1] = '\0';

    re = yamd_regex_compile("(a+)+$", 1, err, sizeof err);
    YAMD_CHECK(re != NULL);
    if (!re) { free(text); return; }
    t0 = yamd_clock_system();
    n = yamd_regex_find(re, text, alen + 1, 0, &sp);
    t1 = yamd_clock_system();
    free(sp);
    sp = NULL;
    yamd_test_note("pathological (a+)+$ over %u bytes: %.2f ms, matches=%d",
                   (unsigned)(alen + 1), (t1 - t0) * 1000.0, n);
    YAMD_CHECK_INT(n, 0);
    YAMD_CHECK((t1 - t0) * 1000.0 < 100.0);
    yamd_regex_free(re);

    /* Second classic ReDoS shape with alternation overlap. */
    re = yamd_regex_compile("^(a|aa)+b", 1, err, sizeof err);
    YAMD_CHECK(re != NULL);
    if (re) {
        t0 = yamd_clock_system();
        n = yamd_regex_find(re, text, alen + 1, 0, &sp);
        t1 = yamd_clock_system();
        free(sp);
        yamd_test_note("pathological ^(a|aa)+b: %.2f ms, matches=%d",
                       (t1 - t0) * 1000.0, n);
        YAMD_CHECK_INT(n, 0);
        YAMD_CHECK((t1 - t0) * 1000.0 < 100.0);
        yamd_regex_free(re);
    }
    free(text);
}


static const yamd_box *m12_find_type(const yamd_box *b, yamd_box_type t) {
    const yamd_box *c;
    if (!b) return NULL;
    if (b->type == t) return b;
    for (c = b->first_child; c; c = c->next) {
        const yamd_box *hit = m12_find_type(c, t);
        if (hit) return hit;
    }
    return NULL;
}

static const yamd_box *m12_find_role(const yamd_box *b, yamd_box_role r) {
    const yamd_box *c;
    if (!b) return NULL;
    if (b->role == r) return b;
    for (c = b->first_child; c; c = c->next) {
        const yamd_box *hit = m12_find_role(c, r);
        if (hit) return hit;
    }
    return NULL;
}

static const yamd_box *m12_find_error_run(const yamd_box *b) {
    const yamd_box *c;
    if (!b) return NULL;
    if (b->type == YAMD_BOX_RUN && b->role == YAMD_BOX_ROLE_ERROR) return b;
    for (c = b->first_child; c; c = c->next) {
        const yamd_box *hit = m12_find_error_run(c);
        if (hit) return hit;
    }
    return NULL;
}

static int m12_count_type(const yamd_box *b, yamd_box_type t) {
    const yamd_box *c;
    int n = (b && b->type == t) ? 1 : 0;
    if (!b) return 0;
    for (c = b->first_child; c; c = c->next) n += m12_count_type(c, t);
    return n;
}

static int m12_lines_contain(const yamd_box *box, const char *needle) {
    const yamd_box *line;
    for (line = box ? box->first_child : NULL; line; line = line->next) {
        char *txt = yamd_layout_line_text(line);
        int ok = txt && strstr(txt, needle) != NULL;
        free(txt);
        if (ok) return 1;
    }
    return 0;
}

/* TC-MATH-012 (L3): click a collapsed formula to enter source editing with a
 * live preview underneath, edit TeX and see the preview update, see a
 * positioned error message while the TeX is broken, and collapse back to
 * result-only when the caret leaves. Also exercises the shared source+preview
 * component on a diagram block. */
static void case_math_edit_state(void) {
    /* FR-DIA-006, FR-MATH-001, FR-MATH-006, FR-WYS-023 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_doc_view *view;
    const char *src_md =
        "Intro\n\n$$\nx^2 + 1\n$$\n\n```mermaid\ngraph TD\nA-->B\n```\n\nOutro\n";
    const yamd_md_node *mnode, *dnode;
    const yamd_box *box, *src, *prev, *erun, *preview;
    size_t intro, outro, a, at;
    double top;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    view = &app.shell.view;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src_md, strlen(src_md)), 1);
    intro = (size_t)(strstr(yamd_doc_text(&app.doc), "Intro") - yamd_doc_text(&app.doc));
    outro = (size_t)(strstr(yamd_doc_text(&app.doc), "Outro") - yamd_doc_text(&app.doc));
    app.doc.caret = app.doc.anchor = intro + 1;
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_block_count(view), 4);
    mnode = yamd_md_block_at(view->md, 1, NULL, NULL);
    YAMD_CHECK(mnode != NULL && mnode->type == YAMD_MD_MATH_BLOCK);

    /* Collapsed: formula preview only, no source card or source runs. */
    box = yamd_doc_view_block_box(view, 1);
    YAMD_CHECK(box != NULL && m12_find_type(box, YAMD_BOX_SCRIPT) != NULL);
    YAMD_CHECK(m12_find_role(box, YAMD_BOX_ROLE_CODE) == NULL);
    YAMD_CHECK_INT(m12_count_type(box, YAMD_BOX_RUN), 0);

    /* Click the formula preview: caret lands in its TeX body and the shared
     * source+preview component appears. */
    top = yamd_doc_view_block_top(view, 1);
    wys_click_window(&app, ui, 24.0 + 30.0, top + (box ? box->h : 20.0) * 0.5);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    mnode = yamd_md_block_at(view->md, 1, NULL, NULL);
    YAMD_CHECK(mnode != NULL);
    if (mnode)
        YAMD_CHECK(app.doc.caret >= mnode->content_start && app.doc.caret < mnode->content_end);
    box = yamd_doc_view_block_box(view, 1);
    src = box ? box->first_child : NULL;
    prev = src ? src->next : NULL;
    YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
    YAMD_CHECK(m12_lines_contain(src, "x^2"));
    YAMD_CHECK(prev != NULL && m12_find_type(prev, YAMD_BOX_SCRIPT) != NULL);

    /* Modify the TeX source: the preview updates to show a fraction. */
    {
        const char *ntex = "\\frac{m}{n}+7";
        const char *full = yamd_doc_text(&app.doc);
        const char *hit = strstr(full, "x^2 + 1");
        YAMD_CHECK(hit != NULL);
        a = hit ? (size_t)(hit - full) : 0;
        YAMD_CHECK_INT(yamd_doc_replace(&app.doc, a, a + strlen("x^2 + 1"), ntex, strlen(ntex)), 1);
        app.doc.caret = app.doc.anchor = a + 2;
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        box = yamd_doc_view_block_box(view, 1);
        src = box ? box->first_child : NULL;
        preview = src ? src->next : NULL;
        YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
        YAMD_CHECK(preview != NULL && m12_find_type(preview, YAMD_BOX_FRAC) != NULL);

        /* Break the TeX: an error line with position appears under the source,
         * and disappears again once the TeX is fixed. */
        {
            const char *bad = "\\frac{a}{b";
            const char *cur = strstr(yamd_doc_text(&app.doc), ntex);
            YAMD_CHECK(cur != NULL);
            at = cur ? (size_t)(cur - yamd_doc_text(&app.doc)) : a;
            YAMD_CHECK_INT(yamd_doc_replace(&app.doc, at, at + strlen(ntex), bad, strlen(bad)), 1);
            app.doc.caret = app.doc.anchor = at + 2;
            wys_frame(&app, ui);
            wys_frame(&app, ui);
            wys_frame(&app, ui);
            box = yamd_doc_view_block_box(view, 1);
            src = box ? box->first_child : NULL;
            erun = m12_find_error_run(src ? src->next : NULL);
            YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
            YAMD_CHECK(src && src->next && src->next->type == YAMD_BOX_LINE &&
                       src->next->role == YAMD_BOX_ROLE_ERROR && src->next->y >= src->h - 0.01);
            YAMD_CHECK(erun != NULL && erun->text != NULL);
            if (erun && erun->text) {
                YAMD_CHECK(strstr(erun->text, "Formula error at line ") != NULL);
                YAMD_CHECK(strstr(erun->text, "column ") != NULL);
                YAMD_CHECK(strstr(erun->text, "unclosed group") != NULL);
            }
        }
        {
            const char *good = "\\frac{a}{b}";
            const char *cur = strstr(yamd_doc_text(&app.doc), "\\frac{a}{b");
            at = cur ? (size_t)(cur - yamd_doc_text(&app.doc)) : a;
            YAMD_CHECK_INT(yamd_doc_replace(&app.doc, at, at + strlen("\\frac{a}{b"),
                                           good, strlen(good)), 1);
            app.doc.caret = app.doc.anchor = at + 3;
            wys_frame(&app, ui);
            wys_frame(&app, ui);
            wys_frame(&app, ui);
            box = yamd_doc_view_block_box(view, 1);
            src = box ? box->first_child : NULL;
            prev = src ? src->next : NULL;
            YAMD_CHECK(prev != NULL && prev->role != YAMD_BOX_ROLE_ERROR);
            YAMD_CHECK(prev != NULL && m12_find_type(prev, YAMD_BOX_FRAC) != NULL);
        }
    }

    /* Move the caret out: source card hides, only the updated formula remains. */
    {
        const char *full = yamd_doc_text(&app.doc);
        outro = (size_t)(strstr(full, "Outro") - full);
        app.doc.caret = app.doc.anchor = outro + 1;
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        box = yamd_doc_view_block_box(view, 1);
        YAMD_CHECK(box != NULL && m12_find_type(box, YAMD_BOX_FRAC) != NULL);
        YAMD_CHECK(m12_find_role(box, YAMD_BOX_ROLE_CODE) == NULL);
        YAMD_CHECK_INT(m12_count_type(box, YAMD_BOX_RUN), 0);
    }

    /* Diagram shares the same source+preview component (TC-MATH-012 refactor). */
    dnode = yamd_md_block_at(view->md, 2, NULL, NULL);
    YAMD_CHECK(dnode != NULL && dnode->type == YAMD_MD_DIAGRAM_BLOCK);
    box = yamd_doc_view_block_box(view, 2);
    YAMD_CHECK(box != NULL && m12_count_type(box, YAMD_BOX_DIAGRAM_NODE) == 2);
    top = yamd_doc_view_block_top(view, 2);
    wys_click_window(&app, ui, 24.0 + 30.0, top + (box ? box->h : 40.0) * 0.5);
    wys_frame(&app, ui);
    wys_frame(&app, ui);
    box = yamd_doc_view_block_box(view, 2);
    src = box ? box->first_child : NULL;
    prev = src ? src->next : NULL;
    YAMD_CHECK(src != NULL && src->role == YAMD_BOX_ROLE_CODE);
    YAMD_CHECK(prev != NULL && m12_count_type(prev, YAMD_BOX_DIAGRAM_NODE) == 2);

    {
        const char *full = yamd_doc_text(&app.doc);
        const char *hit = strstr(full, "A-->B");
        const char *nline = "A-->B\nB-->C";
        YAMD_CHECK(hit != NULL);
        at = hit ? (size_t)(hit - full) : 0;
        YAMD_CHECK_INT(yamd_doc_replace(&app.doc, at, at + 5, nline, strlen(nline)), 1);
        app.doc.caret = app.doc.anchor = at + 3;
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        box = yamd_doc_view_block_box(view, 2);
        src = box ? box->first_child : NULL;
        prev = src ? src->next : NULL;
        YAMD_CHECK(prev != NULL && m12_count_type(prev, YAMD_BOX_DIAGRAM_NODE) == 3);
    }

    {
        const char *full = yamd_doc_text(&app.doc);
        intro = (size_t)(strstr(full, "Intro") - full);
        app.doc.caret = app.doc.anchor = intro + 1;
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        wys_frame(&app, ui);
        box = yamd_doc_view_block_box(view, 2);
        YAMD_CHECK(box != NULL && m12_count_type(box, YAMD_BOX_DIAGRAM_NODE) == 3);
        YAMD_CHECK(m12_find_role(box, YAMD_BOX_ROLE_CODE) == NULL);
        YAMD_CHECK_INT(m12_count_type(box, YAMD_BOX_RUN), 0);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_typora_default_format_commands(void);

static const yamd_test_case k_cases[] = {
    { "TC-WYS-012", "原子覆盖：已知文档的原子形状，以及 I3 在全部块上成立", 2, case_atom_shape },
    { "TC-WYS-012b", "原子覆盖：I3 在 22 篇手写文档与 1000 篇随机文档上成立", 2, case_atom_cover },
    { "TC-WYS-012c", "覆盖算术：洞、重叠、少尾、越界、空表都被报出来", 2, case_cover_arithmetic },
    { "TC-WYS-020", "源码视图之外：每段的 run 带着自己的源码范围，且恰好拼出它的文本原子", 3, case_run_ranges },
    { "TC-WYS-020b", "run 的形状：标记不在任何 run 里，代码块与引用也是", 5, case_run_shape },
    { "TC-WYS-021", "光标位置：左边缘、每个字符一个前进量、标记吸附、折行与代码块", 5, case_caret_geometry },
    { "TC-WYS-021b", "光标几何性质：全偏移 y 不倒退；回车/退格/标题/输入后光标位置必变", 5, case_caret_properties },
    { "TC-WYS-022", "光标跟随：移到文档末尾视图跟到底，滚轮一档不被撤销", 3, case_caret_follow },
    { "TC-WYS-023", "光标上屏：那一行的第一个墨点正好在光标的位置", 4, case_caret_pixels },
    { "TC-WYS-037", "光标闪烁：静止 0.53 秒亮灭交替并调度下一次唤醒，活动重置为可见，渲染视图与源码视图同步闪烁", 4, case_caret_blink },
    { "TC-WYS-038", "标记需空格：-、1.、> 单打为普通字符，补空格后才成为列表/引用；空列表项/空引用行光标留本行、引用竖条覆盖空行", 5, case_empty_marker_lines },
    { "TC-WYS-040", "缩进普通文本：行首连续空格加文字仍是显示前导空格的段落，不变成缩进代码块", 4, case_indented_text_not_code },
    { "TC-WYS-024", "点击与光标互逆：每个字节的光标位置点回去还是那个字节", 5, case_click_round_trip },
    { "TC-WYS-025", "上下键：按显示行移动，列按行允许的程度保留", 5, case_move_line },
    { "TC-WYS-026", "HOME/END/翻页：渲染态按显示行，END 是行尾不是段尾，Ctrl 才是文档两端", 5, case_render_home_page },
    { "TC-WYS-027", "渲染态的光标滚出视野也不画：画布顶上不留半截横条", 4, case_render_caret_offscreen },
    { "TC-WYS-028", "渲染态选区：Shift 沿可见位置扩展，高亮在墨迹之下且只落在选中字上", 5, case_render_selection },
    { "TC-MATH-012", "编辑状态：点击公式进入源码编辑、改源码预览更新、错误提示位置、移出只显示结果，图表共用部件", 3,
      case_math_edit_state },
    { "TC-WYS-029", "标记展开：光标所在节点显示标记（灰色、可停、可逐字走过），离开即隐藏", 5, case_marker_expand },
    { "TC-WYS-030", "样式内输入：在粗体/斜体/行内代码内部打字保持样式，标记位置不变，样式外是普通字", 5, case_style_input },
    { "TC-WYS-031", "行内命令：Ctrl+B/I/Shift+` 包裹选区、再按取消；空样式与光标在样式内也能取消", 5, case_inline_commands },
    { "TC-WYS-032", "标题命令：Ctrl+1..6 与 Ctrl+0 只改光标所在块，光标随标记长度移动，代码块不动", 5, case_heading_commands },
    { "TC-WYS-033", "表格单元格内的样式命令：加粗/斜体/行内代码就地包裹与取消，标题命令不动表", 5, case_table_cell_styles },
    { "TC-WYS-034", "删除线与链接命令：~~ 包裹取消，Ctrl+K 建 [text]() 光标在地址处，已有链接选地址，单元格内也成立", 5, case_strike_link },
    { "TC-WYS-035", "跨格选区批量格式化：选中多格时逐格包裹/取消、混合态统一加样式、选区与撤销保持", 5, case_table_cross_cell_styles },
    { "TC-WYS-006", "回车规则表：段落/标题/列表/任务/子列表/引用/代码/数学/表格与 Shift+Enter 硬换行", 5, case_enter_rules },
    { "TC-WYS-006c", "边界文档：0 块/仅空行/文末多空行上的标题、行内、链接与回车命令及撤销", 5, case_edge_documents },
    { "TC-WYS-007", "退格规则表：段落与标题行首合并、列表与引用去标记、空样式成对删除、单元格边界", 5, case_backspace_rules },
    { "TC-WYS-007b", "Delete 对称规则：行尾合并、标题被并入失样式、列表/引用/表格方向相反", 5, case_delete_rules },
    { "TC-WYS-010", "Tab 与缩进：列表项增/减一级、最外层变段落、段落/标题/代码块 Tab 与 Shift+Tab", 5, case_indent_rules },
    { "TC-WYS-011", "任务复选框：点击切换 [ ]/[x]、光标不动、框体状态与像素变化、撤销恢复", 5, case_task_toggle },
    { "TC-WYS-016", "输入法提交：经 cui_input_text 提交中文字符串，文档出现该文字、光标在其后、候选窗跟随光标", 3, case_ime_commit },
    { "TC-FIND-001", "字面查找：匹配总数与高亮、Ctrl+F 打开查找条、输入即查、F3/Shift+F3 跳转、Esc 留选区", 3, case_find_literal_bar },
    { "TC-FIND-004", "全部替换与替换当前：全部替换为一个事务、零残留、一次撤销全部恢复、只读拦截", 3, case_find_replace_transaction },
    { "TC-FIND-005", "隐藏标记中的匹配：匹配落在链接隐藏 URL 中时展开链接源文本并高亮", 3, case_find_hidden_url_expands },
    { "TC-FIND-002", "正则查找：正则与分组匹配、查找条 Regex 开关、$1 分组替换一次撤销、无效正则安全报错", 3, case_find_regex_search },
    { "TC-FIND-003", "病态表达式：嵌套量词与重叠分支在长非匹配文本上 100ms 内线性返回", 1, case_find_regex_pathological },
    { "TC-FIND-009", "专注模式：F8 开启后当前块以外文字淡化、当前块保持清晰且排版不变", 3, case_focus_mode_dimming },
    { "TC-FIND-010", "打字机模式：F9 开启后当前行保持在视口中线，严格居中下滚轮后也回中", 3, case_typewriter_centering },
    { "TC-WYS-017", "命令入口：菜单栏与右键菜单的每个命令经真实菜单触发，结果与直接执行命令一致", 3, case_menu_commands },
    { "TC-WYS-017b", "右键菜单：段落菜单的每个命令经真实右键菜单触发，结果与直接执行命令一致", 3, case_context_menu_commands },
    { "TC-WYS-017c", "右键菜单按块类型过滤：代码块只显示 Cut/Copy/Paste，复制仍取选中代码，右键移动光标", 3, case_context_menu_blocks },
    { "TC-WYS-017d", "菜单图标：菜单栏六个菜单的每个菜单项都在图标列画出 CUI 图标", 3, case_menu_icons },
    { "TC-WYS-017e", "右键菜单宽度贴合菜单项内容，不继承锚点画布的宽度", 3, case_context_menu_width },
    { "TC-WYS-017f", "右键菜单打开后左键点击编辑区画布即关闭，不影响下一次右键打开", 3, case_context_menu_dismiss_click },
    { "TC-WYS-039", "菜单溢出：长菜单面板覆盖全部菜单项；矮窗口下停在菜单栏下并在面板内滚动，滚轮与键盘可把末项滚入视野", 4, case_menu_overflow },
    { "TC-WYS-018", "编辑延迟：D-L 上 1 万次按键，P50≤6、P99≤8、P99.9≤16.7 毫秒且不触发全量重解析", 6, case_edit_latency },
    { "TC-WYS-019-SMOKE", "模糊测试烟测：2 万次随机按键与编辑命令，I1/I3/I5/I8 保持（完整 100 万次由 yamd_wys_fuzz 运行）", 2, case_wys_fuzz_smoke },
    { "TC-CMD-001-TYPORA", "Typora 默认快捷键新增命令端到端：下划线/引用/数学块/列表/缩进/标题级别/清除格式/选择删除词/跳到选区/缩放与只读保护（FR-CMD-001）", 4,
      case_typora_default_format_commands }
};

static void typo_set_doc(yamd_app *app, yamd_ui *ui, const char *src, size_t a, size_t b) {
    YAMD_CHECK_INT(yamd_doc_set_text(&app->doc, src, strlen(src)), 1);
    app->doc.anchor = a;
    app->doc.caret = b;
    frame_only(app, ui);
}

static yamd_shell_command typo_accel(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    yamd_shell_command cmd;
    cui_input_key(yamd_ui_ctx(ui), key, true, mods);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    /* The window message loop runs the command returned by yamd_app_frame. */
    if (cmd != YAMD_CMD_NONE) yamd_app_command(app, cmd);
    cui_input_key(yamd_ui_ctx(ui), key, false, mods);
    frame_only(app, ui);
    return cmd;
}

static void case_typora_default_format_commands(void) {
    /* FR-CMD-001, FR-FIND-006, FR-MD-019, FR-WYS-007, FR-WYS-010, FR-WYS-011, FR-WYS-012, FR-WYS-014, FR-WYS-015 */
    yamd_doc doc;
    size_t a, b;
    /* Core format functions on plain documents. */
    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "hello world", 11), 1);
    doc.anchor = 0; doc.caret = 5;
    YAMD_CHECK_INT(yamd_format_toggle_inline(&doc, YAMD_FORMAT_UNDERLINE), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "<u>hello</u> world");
    YAMD_CHECK_INT(yamd_format_toggle_inline(&doc, YAMD_FORMAT_UNDERLINE), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello world");
    doc.caret = doc.anchor = 0;
    YAMD_CHECK_INT(yamd_format_toggle_inline(&doc, YAMD_FORMAT_UNDERLINE), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "<u></u>hello world");
    YAMD_CHECK_INT(doc.caret, 3);

    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "alpha\nbeta\n", 11), 1);
    doc.anchor = 0; doc.caret = 9;
    YAMD_CHECK_INT(yamd_format_quote(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "> alpha\n> beta\n");
    doc.anchor = 0; doc.caret = strlen("> alpha\n> beta");
    YAMD_CHECK_INT(yamd_format_quote(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "alpha\nbeta\n");

    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "", 0), 1);
    doc.caret = doc.anchor = 0;
    YAMD_CHECK_INT(yamd_format_math_block(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "$$\n\n$$");
    YAMD_CHECK_INT((int)doc.caret, 3);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "x+1", 3), 1);
    doc.anchor = 0; doc.caret = 3;
    YAMD_CHECK_INT(yamd_format_math_block(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "$$\nx+1\n$$");

    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "one\ntwo\n", 8), 1);
    doc.anchor = 0; doc.caret = 7;
    YAMD_CHECK_INT(yamd_format_list(&doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "- one\n- two\n");
    YAMD_CHECK_INT(yamd_format_list(&doc, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "1. one\n1. two\n");
    doc.anchor = 0; doc.caret = strlen("1. one\n1. two");
    YAMD_CHECK_INT(yamd_format_list(&doc, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "one\ntwo\n");

    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "## Title", 8), 1);
    doc.caret = doc.anchor = 4;
    YAMD_CHECK_INT(yamd_format_heading_step(&doc, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "# Title");
    YAMD_CHECK_INT(yamd_format_heading_step(&doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "## Title");
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "###### T", 9), 1);
    doc.caret = doc.anchor = 3;
    YAMD_CHECK_INT(yamd_format_heading_step(&doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "T");

    {
        const char *src = "**bold** *it* `c` ~~s~~ <u>u</u> [l](http://x)";
        YAMD_CHECK_INT(yamd_doc_set_text(&doc, src, strlen(src)), 1);
        doc.anchor = 0; doc.caret = doc.len;
        YAMD_CHECK_INT(yamd_format_clear_inline(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), "bold it c s u l");
        YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&doc), src);
    }

    {
        const char *src = "a **bold** b";
        const char *hit = strstr(src, "bold");
        YAMD_CHECK_INT(yamd_doc_set_text(&doc, src, strlen(src)), 1);
        doc.caret = doc.anchor = (size_t)(hit - src) + 2;
        YAMD_CHECK_INT(yamd_format_style_range(&doc, &a, &b), 1);
        YAMD_CHECK_INT((int)(b - a), 4);
        YAMD_CHECK_INT(strncmp(yamd_doc_text(&doc) + a, "bold", 4), 0);
    }
    yamd_doc_free(&doc);

    /* End-to-end through real window accelerators and yamd_app_command. */
    {
        char tmp[512];
        yamd_app app;
        yamd_ui *ui;
        YAMD_CHECK_INT(yamd_test_temp_dir(tmp, sizeof tmp), 0);
        ui = yamd_ui_create(900, 650, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (!ui) return;
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        app.settings.auto_save_interval = 0;
        frame_only(&app, ui);

        typo_set_doc(&app, ui, "hello", 0, 5);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_U, CUI_MOD_PRIMARY), YAMD_CMD_UNDERLINE);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "<u>hello</u>");

        typo_set_doc(&app, ui, "line", 0, 4);
#if defined(__APPLE__)
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_Q, CUI_MOD_PRIMARY | CUI_MOD_ALT),
                       YAMD_CMD_QUOTE);
#else
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_Q, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                       YAMD_CMD_QUOTE);
#endif
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "> line");

        typo_set_doc(&app, ui, "x+1", 0, 3);
#if defined(__APPLE__)
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_B, CUI_MOD_PRIMARY | CUI_MOD_ALT),
                       YAMD_CMD_MATH_BLOCK);
#else
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_M, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                       YAMD_CMD_MATH_BLOCK);
#endif
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "$$\nx+1\n$$");

        typo_set_doc(&app, ui, "one\n", 0, 3);
#if defined(__APPLE__)
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_O,
                                  CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_ORDERED_LIST);
#else
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_LEFT_BRACKET,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_ORDERED_LIST);
#endif
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "1. one\n");

        typo_set_doc(&app, ui, "one\n", 0, 3);
#if defined(__APPLE__)
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_U,
                                  CUI_MOD_PRIMARY | CUI_MOD_ALT), YAMD_CMD_UNORDERED_LIST);
#else
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_RIGHT_BRACKET,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_UNORDERED_LIST);
#endif
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n");

        /* Second item nests under the first (a lone first item intentionally
         * has nothing to nest under per edit_rules.c). */
        typo_set_doc(&app, ui, "- one\n- two\n", 8, 8);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_LEFT_BRACKET, CUI_MOD_PRIMARY),
                       YAMD_CMD_INDENT);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n  - two\n");
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_RIGHT_BRACKET, CUI_MOD_PRIMARY),
                       YAMD_CMD_OUTDENT);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "- one\n- two\n");

        typo_set_doc(&app, ui, "## H", 2, 2);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_EQUAL, CUI_MOD_PRIMARY),
                       YAMD_CMD_HEADING_PROMOTE);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# H");
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_MINUS, CUI_MOD_PRIMARY),
                       YAMD_CMD_HEADING_DEMOTE);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "## H");

        typo_set_doc(&app, ui, "**b**", 0, 5);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_BACKSLASH, CUI_MOD_PRIMARY),
                       YAMD_CMD_CLEAR_FORMAT);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "b");

        typo_set_doc(&app, ui, "one\ntwo\n", 5, 5);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_L, CUI_MOD_PRIMARY),
                       YAMD_CMD_SELECT_LINE);
        YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
        YAMD_CHECK_INT((int)a, 4);
        YAMD_CHECK_INT((int)b, 8);

        typo_set_doc(&app, ui, "alpha beta", 2, 2);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_D, CUI_MOD_PRIMARY),
                       YAMD_CMD_SELECT_WORD);
        YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
        YAMD_CHECK_INT((int)a, 0);
        YAMD_CHECK_INT((int)b, 5);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_D, CUI_MOD_PRIMARY | CUI_MOD_SHIFT),
                       YAMD_CMD_DELETE_WORD);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), " beta");

        typo_set_doc(&app, ui, "a **bold** b", 6, 6);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_E, CUI_MOD_PRIMARY),
                       YAMD_CMD_SELECT_STYLE_RANGE);
        YAMD_CHECK_INT(yamd_doc_selection(&app.doc, &a, &b), 1);
        YAMD_CHECK_INT((int)(b - a), 4);
        YAMD_CHECK_INT(strncmp(yamd_doc_text(&app.doc) + a, "bold", 4), 0);

        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_J, CUI_MOD_PRIMARY),
                       YAMD_CMD_JUMP_TO_SELECTION);

#if !defined(__APPLE__)
        {
        double base, sz;
        base = (double)app.settings.font_size;
        yamd_doc_view_set_font_size(&app.shell.view, base);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_EQUAL,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_ZOOM_IN);
        sz = yamd_doc_view_font_size(&app.shell.view);
        YAMD_CHECK(sz > base);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_MINUS,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_ZOOM_OUT);
        YAMD_CHECK(fabs(yamd_doc_view_font_size(&app.shell.view) - base) < 0.01);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_MINUS,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_ZOOM_OUT);
        YAMD_CHECK(yamd_doc_view_font_size(&app.shell.view) < base);
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_0,
                                  CUI_MOD_PRIMARY | CUI_MOD_SHIFT), YAMD_CMD_ZOOM_RESET);
        YAMD_CHECK(fabs(yamd_doc_view_font_size(&app.shell.view) - base) < 0.01);
        }
#endif

        /* Read-only blocks text mutations, never selection or zoom. */
        typo_set_doc(&app, ui, "plain", 0, 5);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_READ_ONLY), 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDERLINE), 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "plain");
        YAMD_CHECK_INT(typo_accel(&app, ui, CUI_KEY_L, CUI_MOD_PRIMARY),
                       YAMD_CMD_SELECT_LINE);
        YAMD_CHECK_INT(yamd_doc_has_selection(&app.doc), 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_READ_ONLY), 1);

        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(tmp);
    }
}

const yamd_test_suite yamd_suite_wys = { "wys", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
