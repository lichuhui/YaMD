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

#include "core/font.h"
#include "core/md.h"
#include "core/model.h"
#include "fixtures/fixture_random.h"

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

static const yamd_test_case k_cases[] = {
    { "TC-WYS-012", "原子覆盖：已知文档的原子形状，以及 I3 在全部块上成立", 2, case_atom_shape },
    { "TC-WYS-012b", "原子覆盖：I3 在 22 篇手写文档与 1000 篇随机文档上成立", 2, case_atom_cover },
    { "TC-WYS-012c", "覆盖算术：洞、重叠、少尾、越界、空表都被报出来", 2, case_cover_arithmetic }
};

const yamd_test_suite yamd_suite_wys = { "wys", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
