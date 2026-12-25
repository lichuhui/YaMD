/* M7 pure-logic cases: the math parser/layout and the diagram parser/layout
 * (docs/06 §6.5.8, TC-MATH-001/002/003/004/006/007/008/009 and TC-DIA-001/002/003).
 * These are layout-shape checks, not pixel snapshots; the font and render
 * modules arrive with M3/M7 integration.
 */
#include "test.h"

#include "core/diag.h"
#include "core/display.h"
#include "core/font.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/layout.h"
#include "core/math.h"
#include "core/md.h"

#include "font_fixture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "m7_reference_fixture.h"

static const yamd_box *find_box(const yamd_box *box, yamd_box_type type, int *index) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == type) {
        if (*index == 0) return box;
        (*index)--;
    }
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *found = find_box(child, type, index);
        if (found) return found;
    }
    return NULL;
}

static int count_boxes(const yamd_box *box, yamd_box_type type) {
    const yamd_box *child;
    int count = box && box->type == type ? 1 : 0;
    if (!box) return 0;
    for (child = box->first_child; child; child = child->next) {
        count += count_boxes(child, type);
    }
    return count;
}

static void case_math_parse(void) {
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse("x^2 + \\frac{a}{b}", strlen("x^2 + \\frac{a}{b}"), &error);
    char *dump;
    YAMD_CHECK(node != NULL);
    if (!node) return;
    dump = yamd_math_dump(node);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "script") != NULL);
        YAMD_CHECK(strstr(dump, "symbol \"x\"") != NULL);
        YAMD_CHECK(strstr(dump, "frac") != NULL);
        YAMD_CHECK(strstr(dump, "symbol \"a\"") != NULL);
        free(dump);
    }
    yamd_math_free(node);
    node = yamd_math_parse("\\frac{a}{b", 10, &error);
    YAMD_CHECK(node == NULL);
    YAMD_CHECK(error.set);
    YAMD_CHECK(error.position > 0);
}

static void case_math_layout(void) {
    yamd_math_error error;
    yamd_math_node *node;
    yamd_box *box;
    const yamd_box *script;
    int index;

    node = yamd_math_parse("x^2 + y_1", strlen("x^2 + y_1"), &error);
    YAMD_CHECK(node != NULL);
    if (!node) return;
    box = yamd_math_layout(node);
    YAMD_CHECK(box != NULL);
    if (box) {
        index = 0;
        script = find_box(box, YAMD_BOX_SCRIPT, &index);
        YAMD_CHECK(script != NULL);
        if (script && script->first_child && script->first_child->next) {
            const yamd_box *base = script->first_child;
            const yamd_box *sup = base->next;
            YAMD_CHECK(sup->y < base->y);
            YAMD_CHECK(sup->w > 0.0);
        }
        yamd_box_free(box);
    }
    yamd_math_free(node);
}

static void case_math_frac(void) {
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse("\\frac{a}{b}", strlen("\\frac{a}{b}"), &error);
    yamd_box *box;
    const yamd_box *frac;
    const yamd_box *rule;
    int index;
    YAMD_CHECK(node != NULL);
    if (!node) return;
    box = yamd_math_layout(node);
    YAMD_CHECK(box != NULL);
    if (!box) {
        yamd_math_free(node);
        return;
    }
    index = 0;
    frac = find_box(box, YAMD_BOX_FRAC, &index);
    YAMD_CHECK(frac != NULL);
    if (frac) {
        const yamd_box *num = frac->first_child;
        const yamd_box *den = NULL;
        index = 0;
        rule = find_box(frac, YAMD_BOX_RULE, &index);
        YAMD_CHECK(rule != NULL);
        if (num) den = num->next ? num->next->next : NULL;
        if (rule && num) {
            double expected = num->w > (den ? den->w : 0.0) ? num->w : (den ? den->w : 0.0);
            YAMD_CHECK_NEAR(rule->w, expected, 0.01);
            YAMD_CHECK(rule->y > num->y);
        }
    }
    yamd_box_free(box);
    yamd_math_free(node);
}

static void case_math_sqrt_delim(void) {
    yamd_math_error error;
    yamd_math_node *node;
    yamd_box *box;
    const yamd_box *sqrt_box;
    const yamd_box *delim;
    int index;
    node = yamd_math_parse("\\sqrt{x+1}", 10, &error);
    YAMD_CHECK(node != NULL);
    if (node) {
        box = yamd_math_layout(node);
        YAMD_CHECK(box != NULL);
        if (box) {
            index = 0;
            sqrt_box = find_box(box, YAMD_BOX_SQRT, &index);
            YAMD_CHECK(sqrt_box != NULL);
            if (sqrt_box && sqrt_box->first_child && sqrt_box->first_child->next) {
                const yamd_box *content = sqrt_box->first_child->next;
                YAMD_CHECK(sqrt_box->h >= content->h + 2.0);
            }
            yamd_box_free(box);
        }
        yamd_math_free(node);
    }
    node = yamd_math_parse("\\left(\\frac{a}{b}\\right)", strlen("\\left(\\frac{a}{b}\\right)"), &error);
    YAMD_CHECK(node != NULL);
    if (!node) return;
    box = yamd_math_layout(node);
    YAMD_CHECK(box != NULL);
    if (box) {
        const yamd_box *frac;
        index = 0;
        delim = find_box(box, YAMD_BOX_DELIM, &index);
        YAMD_CHECK(delim != NULL);
        index = 0;
        frac = find_box(box, YAMD_BOX_FRAC, &index);
        YAMD_CHECK(frac != NULL);
        if (delim && frac) YAMD_CHECK(delim->h >= frac->h);
        yamd_box_free(box);
    }
    yamd_math_free(node);
}

/* TC-MATH-005: a big operator in display style carries its limits above and
 * below the glyph, and the glyph itself is set larger than body text. The
 * distinction matters: `x^2` puts the exponent to the right, `\sum^{n}` stacks
 * it. Both come out of the same SCRIPT node, so the layout has to look at the
 * base's type rather than at the script itself. */
static void case_math_bigop(void) {
    const char *tex = "\\sum_{i=1}^{n} i";
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
    yamd_box *box;
    const yamd_box *op;
    const yamd_box *glyph = NULL;
    const yamd_box *sup = NULL;
    const yamd_box *sub = NULL;
    const yamd_box *child;
    int index;
    YAMD_CHECK(node != NULL);
    if (!node) return;
    box = yamd_math_layout(node);
    YAMD_CHECK(box != NULL);
    if (!box) {
        yamd_math_free(node);
        return;
    }
    index = 0;
    op = find_box(box, YAMD_BOX_BIGOP, &index);
    YAMD_CHECK(op != NULL);
    if (op) {
        for (child = op->first_child; child; child = child->next) {
            if (child->type == YAMD_BOX_TEXT) {
                glyph = child;
            } else if (!sup) {
                sup = child;
            } else if (!sub) {
                sub = child;
            }
        }
        YAMD_CHECK(glyph != NULL);
        YAMD_CHECK(sup != NULL);
        YAMD_CHECK(sub != NULL);
        if (glyph) YAMD_CHECK(glyph->h > YAMD_BOX_FONT_SIZE * 1.2);
        if (glyph && sup) YAMD_CHECK(sup->y + sup->h <= glyph->y + 0.01);
        if (glyph && sub) YAMD_CHECK(sub->y >= glyph->y + glyph->h - 0.01);
    }
    /* The operator with its limits is one atom: no separate script box. */
    index = 0;
    YAMD_CHECK(find_box(box, YAMD_BOX_SCRIPT, &index) == NULL);
    yamd_box_free(box);
    {
        /* ...and one script node in the tree. `_` and `^` used to build a
         * second SCRIPT around the first, so the sub hung off the inner node
         * and the dump read inside-out. */
        char *dump = yamd_math_dump(node);
        int scripts = 0;
        const char *at = dump;
        YAMD_CHECK(dump != NULL);
        while (dump && (at = strstr(at, "script")) != NULL) {
            scripts++;
            at++;
        }
        YAMD_CHECK_INT(scripts, 1);
        free(dump);
    }
    yamd_math_free(node);
}

static void case_math_matrix(void) {
    const char *tex = "\\begin{matrix}a&b&c\\\\d&e&f\\\\g&h&i\\end{matrix}";
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
    yamd_math_node *matrix_node;
    yamd_box *box;
    const yamd_box *matrix;
    int index;
    YAMD_CHECK(node != NULL);
    if (!node) return;
    matrix_node = node->type == YAMD_MATH_MATRIX ? node : node->first_child;
    YAMD_CHECK(matrix_node != NULL);
    if (matrix_node) {
        YAMD_CHECK_INT(matrix_node->rows, 3);
        YAMD_CHECK_INT(matrix_node->cols, 3);
    }
    box = yamd_math_layout(node);
    YAMD_CHECK(box != NULL);
    if (box) {
        index = 0;
        matrix = find_box(box, YAMD_BOX_MATRIX, &index);
        YAMD_CHECK(matrix != NULL);
        if (matrix) {
            const yamd_box *cell = matrix->first_child;
            double x0 = cell ? cell->x : 0.0;
            YAMD_CHECK_INT(count_boxes(matrix, YAMD_BOX_TEXT), 9);
            YAMD_CHECK(cell != NULL);
            if (cell && cell->next && cell->next->next && cell->next->next->next) {
                YAMD_CHECK_NEAR(cell->next->next->next->x, x0, 0.01);
            }
        }
        yamd_box_free(box);
    }
    yamd_math_free(node);
}

static void case_flow_layout(void) {
    /* FR-DIA-003 */
    const char *source = "graph TD\nA[Start] --> B[Work]\nB --> C[Done]\n";
    yamd_diag *diag = yamd_diag_parse(source, strlen(source), 0);
    yamd_box *box;
    char *dump;
    YAMD_CHECK(diag != NULL);
    if (!diag) return;
    dump = yamd_diag_dump(diag);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "node A \"Start\" layer=0") != NULL);
        YAMD_CHECK(strstr(dump, "node B \"Work\" layer=1") != NULL);
        YAMD_CHECK(strstr(dump, "node C \"Done\" layer=2") != NULL);
        free(dump);
    }
    box = yamd_diag_layout(diag);
    YAMD_CHECK(box != NULL);
    if (box) {
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DIAGRAM_NODE), 3);
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DIAGRAM_EDGE), 2);
        {
            int index = 0;
            const yamd_box *a = find_box(box, YAMD_BOX_DIAGRAM_NODE, &index);
            index = 1;
            const yamd_box *b = find_box(box, YAMD_BOX_DIAGRAM_NODE, &index);
            index = 2;
            const yamd_box *c = find_box(box, YAMD_BOX_DIAGRAM_NODE, &index);
            if (a && b && c) {
                YAMD_CHECK(b->y > a->y);
                YAMD_CHECK(c->y > b->y);
            }
        }
        yamd_box_free(box);
    }
    yamd_diag_free(diag);
}

static void case_sequence_layout(void) {
    /* FR-DIA-002, FR-DIA-003 */
    const char *source =
        "sequenceDiagram\nparticipant A as Alice\nparticipant B as Bob\n"
        "participant C as Carol\nA->>B: hello\nB->>C: world\n";
    yamd_diag *diag = yamd_diag_parse(source, strlen(source), 0);
    yamd_box *box;
    YAMD_CHECK(diag != NULL);
    if (!diag) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(diag), YAMD_DIAG_SEQUENCE);
    box = yamd_diag_layout(diag);
    YAMD_CHECK(box != NULL);
    if (box) {
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DIAGRAM_ACTOR), 3);
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DIAGRAM_MESSAGE), 2);
        yamd_box_free(box);
    }
    yamd_diag_free(diag);
}

static void case_mermaid_compat(void) {
    /* FR-DIA-003, FR-MD-023 */
    const char *graph = "graph LR\nA-->B\nB-->C\n";
    const char *flowchart = "flowchart LR\nA-->B\nB-->C\n";
    yamd_diag *a = yamd_diag_parse(graph, strlen(graph), 0);
    yamd_diag *b = yamd_diag_parse(flowchart, strlen(flowchart), 0);
    char *da;
    char *db;
    YAMD_CHECK(a != NULL && b != NULL);
    if (!a || !b) return;
    da = yamd_diag_dump(a);
    db = yamd_diag_dump(b);
    YAMD_CHECK(da != NULL && db != NULL);
    if (da && db) YAMD_CHECK(strcmp(da, db) == 0);
    free(da);
    free(db);
    yamd_diag_free(a);
    yamd_diag_free(b);
}

/* TC-MATH-008: `\label` records a name and changes nothing else. The renderer
 * numbers formulas in document order and resolves `\ref` from that same pass
 * (docs/07 FR-MATH-004), so the kernel's whole job is to keep the name reachable
 * in the tree and stay out of layout's way. The command-name boundary that
 * `\label` needs is the same one `\right` needs against `\rightarrow`, so both
 * are checked here. */
static void case_math_label(void) {
    const char *plain = "x^2+\\frac{a}{b}";
    const char *tagged = "x^2+\\frac{a}{b}\\label{eq:quad}";
    yamd_math_error error;
    yamd_math_node *untagged = yamd_math_parse(plain, strlen(plain), &error);
    yamd_math_node *labelled;
    yamd_box *box_untagged;
    yamd_box *box_labelled;
    YAMD_CHECK(untagged != NULL);
    if (!untagged) return;
    labelled = yamd_math_parse(tagged, strlen(tagged), &error);
    YAMD_CHECK(labelled != NULL);
    if (labelled) {
        const char *name = yamd_math_label(labelled);
        char *dump;
        YAMD_CHECK(name != NULL);
        if (name) YAMD_CHECK(strcmp(name, "eq:quad") == 0);
        dump = yamd_math_dump(labelled);
        YAMD_CHECK(dump != NULL);
        if (dump) {
            YAMD_CHECK(strstr(dump, "label \"eq:quad\"") != NULL);
            /* The dump must still describe the formula, not just the label. */
            YAMD_CHECK(strstr(dump, "frac") != NULL);
            free(dump);
        }
    }
    YAMD_CHECK(yamd_math_label(untagged) == NULL);

    /* Zero width: the two formulas lay out to the same size and the same number
     * of glyph boxes. A label that shifted the baseline would move every
     * following atom on the line. */
    box_untagged = yamd_math_layout(untagged);
    box_labelled = labelled ? yamd_math_layout(labelled) : NULL;
    YAMD_CHECK(box_untagged != NULL && box_labelled != NULL);
    if (box_untagged && box_labelled) {
        YAMD_CHECK_NEAR(box_untagged->w, box_labelled->w, 0.01);
        YAMD_CHECK_NEAR(box_untagged->h, box_labelled->h, 0.01);
        YAMD_CHECK_INT(count_boxes(box_labelled, YAMD_BOX_TEXT),
                       count_boxes(box_untagged, YAMD_BOX_TEXT));
    }
    if (box_untagged) yamd_box_free(box_untagged);
    if (box_labelled) yamd_box_free(box_labelled);
    if (labelled) yamd_math_free(labelled);
    yamd_math_free(untagged);

    /* A label inside a script hangs off base/sup/sub, not off the child list, so
     * the lookup has to walk both kinds of edge. */
    {
        const char *nested = "x^{\\label{eq:exp}2}";
        yamd_math_node *node = yamd_math_parse(nested, strlen(nested), &error);
        const char *name;
        YAMD_CHECK(node != NULL);
        name = yamd_math_label(node);
        YAMD_CHECK(name != NULL);
        if (name) YAMD_CHECK(strcmp(name, "eq:exp") == 0);
        yamd_math_free(node);
    }

    /* `\labelsep` is a different command: a name ends at a non-letter. Read
     * greedily, it is one unknown symbol rather than a label followed by junk. */
    {
        const char *other = "x\\labelsep";
        yamd_math_node *node = yamd_math_parse(other, strlen(other), &error);
        YAMD_CHECK(node != NULL);
        if (node) {
            YAMD_CHECK(yamd_math_label(node) == NULL);
            yamd_math_free(node);
        }
    }

    /* The same boundary inside `\left...\right`: without it `\right` matches the
     * prefix of `\rightarrow`, the group closes at the arrow and the arrow's
     * tail is left over as loose atoms. So the check has to look at what ended up
     * inside the delimiter - just finding a DELIM box is not enough, because the
     * mangled tree also has one. */
    {
        const char *tex = "\\left(x\\rightarrow y\\right)";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        char *dump;
        YAMD_CHECK(node != NULL);
        if (!node) return;
        dump = yamd_math_dump(node);
        YAMD_CHECK(dump != NULL);
        if (dump) {
            YAMD_CHECK(strstr(dump, "symbol \"\xe2\x86\x92\"") != NULL);
            YAMD_CHECK(strstr(dump, "\\right") == NULL);
            free(dump);
        }
        {
            yamd_box *box = yamd_math_layout(node);
            int index = 0;
            YAMD_CHECK(box != NULL);
            if (box) {
                YAMD_CHECK(find_box(box, YAMD_BOX_DELIM, &index) != NULL);
                yamd_box_free(box);
            }
        }
        yamd_math_free(node);
    }

    /* A broken label reports instead of quietly dropping the name: a dropped
     * label makes every `\ref` to it dangle, and the author sees the reference
     * fail far from the typo. */
    {
        const char *bad[] = { "x\\label", "x\\label{eq:1", "x\\label{}" };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            yamd_math_node *node;
            memset(&error, 0, sizeof error);
            node = yamd_math_parse(bad[i], strlen(bad[i]), &error);
            YAMD_CHECK(node == NULL);
            YAMD_CHECK(error.set);
            if (error.set) YAMD_CHECK(error.message != NULL);
            yamd_math_free(node);
        }
    }
}

/* Renders `markdown` with `numbering` and returns the HTML (caller frees). */
static char *render_with_numbering(const char *markdown, int numbering) {
    yamd_md_options options;
    yamd_md_document *doc;
    yamd_md_buf html;
    char *text = NULL;
    yamd_md_options_typora(&options);
    options.math = 1;
    options.math_numbering = numbering;
    doc = yamd_md_parse(markdown, strlen(markdown), &options);
    if (!doc) return NULL;
    yamd_md_buf_init(&html);
    yamd_md_render_html(doc, &html);
    if (html.data) {
        text = (char *)malloc(html.len + 1);
        if (text) {
            memcpy(text, html.data, html.len + 1);
        }
    }
    yamd_md_buf_free(&html);
    yamd_md_free(doc);
    return text;
}

/* Renders the same document in the three modes and checks what the numbering
 * layer did to it: which formulas got a number, what the references resolved to,
 * and that the default mode still emits the old HTML byte for byte. */
static void case_math_numbering(void) {
    const char *md = "$$\n"
                     "a=b\\label{eq:first}\n"
                     "$$\n"
                     "\n"
                     "$$\n"
                     "c=d\n"
                     "$$\n"
                     "\n"
                     "$$\n"
                     "e=f\\label{eq:second}\n"
                     "$$\n"
                     "\n"
                     "see \\ref{eq:second} and \\ref{eq:first}, broken \\ref{eq:none}\n";

    /* Default: the feature is off, so nothing is numbered, no reference is
     * rewritten and the labels stay in the TeX. */
    {
        char *html = render_with_numbering(md, YAMD_MD_MATH_NUMBER_NONE);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "id=\"eq:") == NULL);
            YAMD_CHECK(strstr(html, "eqno") == NULL);
            YAMD_CHECK(strstr(html, "\\ref{eq:first}") != NULL);
            YAMD_CHECK(strstr(html, "\\label{eq:first}") != NULL);
            free(html);
        }
    }

    /* LABELLED: only the two labelled formulas are numbered, and they are
     * numbered 1 and 2 - the unlabelled one between them does not consume a
     * number, which is the AMS rule. */
    {
        char *html = render_with_numbering(md, YAMD_MD_MATH_NUMBER_LABELLED);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "id=\"eq:1\"") != NULL);
            YAMD_CHECK(strstr(html, "id=\"eq:2\"") != NULL);
            YAMD_CHECK(strstr(html, "id=\"eq:3\"") == NULL);
            YAMD_CHECK(strstr(html, "eqno\">(1)</span>") != NULL);
            YAMD_CHECK(strstr(html, "eqno\">(2)</span>") != NULL);
            YAMD_CHECK(strstr(html, "eqno\">(3)</span>") == NULL);
            /* The unlabelled block keeps the plain opening tag. The block's
             * literal keeps the newline before the closing fence, so the closing
             * tag sits on the next line. */
            YAMD_CHECK(strstr(html, "<div class=\"math\">c=d\n</div>") != NULL);
            /* References resolve to the numbers the labels were given. */
            YAMD_CHECK(strstr(html, "see (2) and (1), broken") != NULL);
            /* The unresolved name is left as written, not replaced by a
             * placeholder that would hide the typo. */
            YAMD_CHECK(strstr(html, "\\ref{eq:none}") != NULL);
            /* A label is metadata: it does not reach the output. */
            YAMD_CHECK(strstr(html, "\\label") == NULL);
            free(html);
        }
    }

    /* ALL: every display formula is numbered, labelled or not. */
    {
        char *html = render_with_numbering(md, YAMD_MD_MATH_NUMBER_ALL);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "id=\"eq:1\"") != NULL);
            YAMD_CHECK(strstr(html, "id=\"eq:2\"") != NULL);
            YAMD_CHECK(strstr(html, "id=\"eq:3\"") != NULL);
            YAMD_CHECK(strstr(html, "<div class=\"math\" id=\"eq:2\">c=d\n"
                                     "<span class=\"eqno\">(2)</span></div>") != NULL);
            /* The unlabelled block's number is not a reference target, but the
             * labelled ones still resolve to their own numbers. */
            YAMD_CHECK(strstr(html, "see (3) and (1), broken") != NULL);
            free(html);
        }
    }

    /* An inline reference inside a formula resolves too, and `\label` never
     * reaches the output from either place. */
    {
        const char *doc = "$$\nq\\label{eq:q}\n$$\n\ninline $\\ref{eq:q}$ here\n";
        char *html = render_with_numbering(doc, YAMD_MD_MATH_NUMBER_LABELLED);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "<span class=\"math\">(1)</span>") != NULL);
            free(html);
        }
    }

    /* Two formulas carrying the same label: the first definition is the one the
     * references resolve to. The table is sorted by name before the render pass,
     * so the tie is broken by definition order rather than by whichever entry the
     * search happens to land on. */
    {
        const char *doc = "$$\na\\label{eq:dup}\n$$\n\n"
                          "$$\nb\\label{eq:dup}\n$$\n\n"
                          "see \\ref{eq:dup}\n";
        char *html = render_with_numbering(doc, YAMD_MD_MATH_NUMBER_LABELLED);
        YAMD_CHECK(html != NULL);
        if (html) {
            YAMD_CHECK(strstr(html, "see (1)") != NULL);
            /* Both blocks are still numbered: a duplicate name is a mistake in
             * the document, not a reason to drop a formula from the count. */
            YAMD_CHECK(strstr(html, "id=\"eq:2\"") != NULL);
            free(html);
        }
    }

    /* Numbering is a rendering option, so it survives a document with no
     * formulas at all and one where the tree is unchanged between modes. */
    {
        char *plain = render_with_numbering("no formulas here\n", YAMD_MD_MATH_NUMBER_ALL);
        YAMD_CHECK(plain != NULL);
        if (plain) {
            YAMD_CHECK(strcmp(plain, "<p>no formulas here</p>\n") == 0);
            free(plain);
        }
    }
}

/* TC-MATH-008 is one acceptance criterion - "a label and its reference agree on
 * the number" - so the case covers both halves of it: the kernel keeps the name
 * and gives the label no width, the renderer hands out the numbers and resolves
 * the references. Splitting them would leave the interesting half untested. */
static void case_math_label_refs(void) {
    /* FR-MATH-004 */
    case_math_label();
    case_math_numbering();
}

/* TC-MATH-014 (font-chain measurement, originally numbered TC-MATH-010 before
 * the spec's loop-10 reference corpus reclaimed the TC-MATH-010 id): a formula
 * laid out for a real font takes its symbol widths
 * from that face, the same advances the renderer steps the pen by. The
 * fixture's A is half an em at 16pt (8 points) like the reference metric, but
 * its D is a quarter em (4 points): laid out with reference widths only, a
 * "ADD" row is 24 points wide and its D sits 8 points from the A, while the
 * renderer draws three glyphs that end at 16. The editor passes its view's
 * fonts to yamd_math_layout_fonts, so the boxes must follow the face. */
static void case_math_layout_fonts(void) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    yamd_font_chain *chain = NULL;
    yamd_font_chain *empty = NULL;
    yamd_math_error error;
    yamd_math_node *node;
    yamd_box *box;
    const yamd_box *child;

    if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs, font_fixture_latin_count, 0,
                           &bytes, &len) != 0) {
        yamd_test_note("could not build the fixture face");
        return;
    }
    if (yamd_face_load_memory(bytes, len, &face, &status) != 0 || !face) {
        free(bytes);
        return;
    }
    chain = yamd_font_chain_new();
    empty = yamd_font_chain_new();
    YAMD_CHECK(chain != NULL && empty != NULL);
    if (!chain || !empty) {
        yamd_font_chain_free(chain);
        yamd_font_chain_free(empty);
        yamd_face_free(face);
        free(bytes);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    node = yamd_math_parse("ADD", strlen("ADD"), &error);
    YAMD_CHECK(node != NULL);
    if (node) {
        /* Without fonts the reference metric still rules: 8 + 8 + 8. */
        box = yamd_math_layout(node);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_NEAR(box->w, 24.0, 0.01);
            child = box->first_child;
            YAMD_CHECK(child != NULL && child->next != NULL && child->next->next != NULL);
            if (child && child->next && child->next->next) {
                YAMD_CHECK_NEAR(child->w, 8.0, 0.01);
                YAMD_CHECK_NEAR(child->next->w, 8.0, 0.01);
                YAMD_CHECK_NEAR(child->next->x, 8.0, 0.01);
                YAMD_CHECK_NEAR(child->next->next->x, 16.0, 0.01);
            }
            yamd_box_free(box);
        }

        /* With the face: A is still 8, each D is the face's 4 points, and the
         * row is as wide as the glyphs the renderer will draw. */
        box = yamd_math_layout_fonts(node, chain);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_NEAR(box->w, 16.0, 0.01);
            child = box->first_child;
            YAMD_CHECK(child != NULL && child->next != NULL && child->next->next != NULL);
            if (child && child->next && child->next->next) {
                YAMD_CHECK_NEAR(child->w, 8.0, 0.01);
                YAMD_CHECK_NEAR(child->next->w, 4.0, 0.01);
                YAMD_CHECK_NEAR(child->next->x, 8.0, 0.01);
                YAMD_CHECK_NEAR(child->next->next->x, 12.0, 0.01);
            }
            yamd_box_free(box);
        }

        /* NULL and a chain with no faces both fall back to the reference. */
        box = yamd_math_layout_fonts(node, NULL);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_NEAR(box->w, 24.0, 0.01);
            yamd_box_free(box);
        }
        box = yamd_math_layout_fonts(node, empty);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_NEAR(box->w, 24.0, 0.01);
            yamd_box_free(box);
        }
        yamd_math_free(node);
    }

    /* Scripts scale the measured symbol too: A^D has a 0.7-scaled D. */
    node = yamd_math_parse("A^D", strlen("A^D"), &error);
    YAMD_CHECK(node != NULL);
    if (node) {
        box = yamd_math_layout_fonts(node, chain);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK_NEAR(box->w, 8.0 + 2.8, 0.01);
            yamd_box_free(box);
        }
        yamd_math_free(node);
    }

    /* The advance cache is keyed on the chain's stamp alone, so the stamp has
     * to be unique per chain: a second chain with the same number of faces
     * must never be served the first chain's measurements (a fixture face and
     * a system face both holding one glyph used to collide on stamp 1). */
    {
        yamd_font_chain *a = yamd_font_chain_new();
        yamd_font_chain *b = yamd_font_chain_new();
        YAMD_CHECK(a != NULL && b != NULL);
        if (a && b) {
            YAMD_CHECK(yamd_font_chain_stamp(a) != yamd_font_chain_stamp(b));
            YAMD_CHECK_INT(yamd_font_chain_add(a, face), 0);
            YAMD_CHECK_INT(yamd_font_chain_add(b, face), 0);
            YAMD_CHECK(yamd_font_chain_stamp(a) != yamd_font_chain_stamp(b));
            YAMD_CHECK(yamd_font_chain_stamp(a) != yamd_font_chain_stamp(chain));
            YAMD_CHECK(yamd_font_chain_stamp(b) != yamd_font_chain_stamp(chain));
        }
        yamd_font_chain_free(a);
        yamd_font_chain_free(b);
    }

    yamd_font_chain_free(chain);
    yamd_font_chain_free(empty);
    yamd_face_free(face);
    free(bytes);
}

static int math_text_clean_of(const yamd_box *b, char ch) {
    const yamd_box *c;
    if (!b) return 1;
    if (b->type == YAMD_BOX_TEXT && b->text && strchr(b->text, ch) != NULL) return 0;
    for (c = b->first_child; c; c = c->next) {
        if (!math_text_clean_of(c, ch)) return 0;
    }
    return 1;
}

/* Fraction bar sits cleanly between numerator and denominator in text ink;
 * \int limits sit at the right of the glyph while \sum limits stack centered;
 * spacing commands produce space boxes (not literal '\') and = gets breathing room. */
static void case_math_frac_bar_and_spacing(void) {
    yamd_math_error error;
    const char *tex;

    tex = "\\frac{1}{3}";
    {
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *frac = NULL, *num = NULL, *rule = NULL, *den = NULL;
        int idx = 0;
        YAMD_CHECK(box != NULL);
        frac = find_box(box, YAMD_BOX_FRAC, &idx);
        YAMD_CHECK(frac != NULL);
        if (frac) {
            num = frac->first_child;
            rule = num ? num->next : NULL;
            den = rule ? rule->next : NULL;
            YAMD_CHECK(rule != NULL && rule->type == YAMD_BOX_RULE);
            YAMD_CHECK(den != NULL);
            if (num && rule && den) {
                YAMD_CHECK(rule->role == YAMD_BOX_ROLE_NONE);
                YAMD_CHECK(rule->w >= num->w - 0.01 && rule->w >= den->w - 0.01);
                YAMD_CHECK(rule->y >= num->y + num->h - 0.01);
                YAMD_CHECK(den->y >= rule->y + rule->h - 0.01);
            }
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }

    tex = "\\int_0^1 x^2\\,dx";
    {
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *op = NULL, *glyph = NULL, *sup = NULL, *sub = NULL;
        int idx = 0;
        YAMD_CHECK(box != NULL);
        op = find_box(box, YAMD_BOX_BIGOP, &idx);
        YAMD_CHECK(op != NULL && op->first_child != NULL);
        if (op) {
            glyph = op->first_child;
            sup = glyph->next;
            sub = sup ? sup->next : NULL;
            YAMD_CHECK(sup != NULL && sub != NULL);
            if (glyph && sup && sub) {
                YAMD_CHECK(glyph->type == YAMD_BOX_TEXT && strcmp(glyph->text, "∫") == 0);
                /* Limits sit to the right of the integral sign, above one another. */
                YAMD_CHECK(sup->x >= glyph->x + glyph->w - 0.01);
                YAMD_CHECK(sub->x >= glyph->x + glyph->w - 0.01);
                YAMD_CHECK(sup->y < sub->y);
            }
        }
        /* `\,` is a thin space: neither a literal backslash nor a comma glyph. */
        YAMD_CHECK_INT(math_text_clean_of(box, '\\'), 1);
        YAMD_CHECK_INT(math_text_clean_of(box, ','), 1);
        yamd_box_free(box);
        yamd_math_free(node);
    }

    tex = "E=mc^2";
    {
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *c = box ? box->first_child : NULL;
        const yamd_box *eq = NULL, *m = NULL;
        for (; c; c = c->next) {
            if (c->type == YAMD_BOX_TEXT && c->text && strcmp(c->text, "=") == 0) eq = c;
            if (c->type == YAMD_BOX_TEXT && c->text && strcmp(c->text, "m") == 0) m = c;
        }
        YAMD_CHECK(eq != NULL && m != NULL);
        if (eq && m) {
            YAMD_CHECK(eq->x > 8.0 + 3.0);       /* E (8pt) plus a space before = */
            YAMD_CHECK(m->x > eq->x + eq->w + 3.0); /* and space after = */
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }

    tex = "a\\quad b\\{c\\}";
    {
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        YAMD_CHECK(box != NULL);
        YAMD_CHECK_INT(math_text_clean_of(box, '\\'), 1);
        yamd_box_free(box);
        yamd_math_free(node);
    }
}


static unsigned long long m7_snapshot_hash(const char *s) {
    unsigned long long h = 14695981039346656037ull;
    while (s && *s) {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ull;
    }
    return h;
}

static int m7_box_tree_valid(const yamd_box *b) {
    const yamd_box *c;
    if (!b) return 0;
    if (!isfinite(b->x) || !isfinite(b->y) || !isfinite(b->w) || !isfinite(b->h) ||
        !isfinite(b->baseline) || b->w < 0.0 || b->h < 0.0) return 0;
    for (c = b->first_child; c; c = c->next)
        if (!m7_box_tree_valid(c)) return 0;
    return 1;
}

/* TC-MATH-010: the 300-formula reference corpus (docs/06 §6.5.8 loop 10). Every
 * formula must parse with the kernel's command set, lay out to finite positive
 * geometry with no stray backslash glyph, satisfy the structural invariants of
 * the constructs it contains, and reproduce its reviewed box snapshot
 * byte for byte across two layouts. */
static void case_math_reference_300(void) {
    int i;
    YAMD_CHECK_INT(YAMD_MATH_REF_COUNT, 300);
    for (i = 0; i < YAMD_MATH_REF_COUNT; i++) {
        const yamd_math_ref_item *it = &k_math_reference[i];
        yamd_math_error error;
        yamd_math_node *node;
        yamd_box *box, *box2;
        char *snap, *snap2;
        unsigned long long hash;
        memset(&error, 0, sizeof error);
        node = yamd_math_parse(it->tex, strlen(it->tex), &error);
        if (!node) {
            yamd_test_note("math ref %d parse failed: %s (%s at %u)", i, it->tex,
                           error.message ? error.message : "?", (unsigned)error.position);
            YAMD_CHECK(node != NULL);
            continue;
        }
        box = yamd_math_layout(node);
        box2 = yamd_math_layout(node);
        snap = box ? yamd_box_snapshot(box) : NULL;
        snap2 = box2 ? yamd_box_snapshot(box2) : NULL;
        if (!box || !m7_box_tree_valid(box)) {
            yamd_test_note("math ref %d invalid box tree: %s", i, it->tex);
        }
        YAMD_CHECK(box != NULL && m7_box_tree_valid(box) && box->w > 0.0 && box->h > 0.0);
        if (box && !math_text_clean_of(box, '\\')) {
            yamd_test_note("math ref %d literal backslash glyph: %s", i, it->tex);
        }
        YAMD_CHECK(math_text_clean_of(box, '\\') == 1);
        if (strstr(it->tex, "\\frac")) {
            YAMD_CHECK(count_boxes(box, YAMD_BOX_FRAC) >= 1);
            YAMD_CHECK(count_boxes(box, YAMD_BOX_RULE) >= 1);
        }
        if (strstr(it->tex, "\\sqrt")) YAMD_CHECK(count_boxes(box, YAMD_BOX_SQRT) >= 1);
        if (strstr(it->tex, "\\sum") || strstr(it->tex, "\\int") || strstr(it->tex, "\\prod"))
            YAMD_CHECK(count_boxes(box, YAMD_BOX_BIGOP) >= 1);
        if (strstr(it->tex, "\\begin{matrix}")) YAMD_CHECK(count_boxes(box, YAMD_BOX_MATRIX) >= 1);
        if (strstr(it->tex, "\\left(") || strstr(it->tex, "\\left[") ||
            strstr(it->tex, "\\left\\{") || strstr(it->tex, "\\left|"))
            YAMD_CHECK(count_boxes(box, YAMD_BOX_DELIM) >= 1);
        YAMD_CHECK(snap != NULL && snap2 != NULL && strcmp(snap, snap2) == 0);
        hash = m7_snapshot_hash(snap);
        if (hash != it->snapshot_hash)
            yamd_test_note("math ref %d snapshot drift: %s", i, it->tex);
        YAMD_CHECK(hash == it->snapshot_hash);
        YAMD_CHECK_NEAR(box->w, it->width, 0.051);
        YAMD_CHECK_NEAR(box->h, it->height, 0.051);
        free(snap);
        free(snap2);
        yamd_box_free(box);
        yamd_box_free(box2);
        yamd_math_free(node);
    }
}

/* TC-DIA-004: 60 reference diagram samples (spec asks for >= 50), pinning
 * flow node/edge and sequence actor/message counts plus reviewed layout
 * snapshots, and checking that Mermaid decorative directives do not change
 * layout. */
static void case_diag_reference_60(void) {
    /* FR-DIA-003 */
    int i;
    YAMD_CHECK_INT(YAMD_DIAG_REF_COUNT, 60);
    for (i = 0; i < YAMD_DIAG_REF_COUNT; i++) {
        const yamd_diag_ref_item *it = &k_diag_reference[i];
        yamd_diag *diag = yamd_diag_parse(it->source, strlen(it->source), 0);
        yamd_box *box, *box2;
        char *snap, *snap2;
        int c1, c2;
        unsigned long long hash;
        if (!diag) {
            YAMD_CHECK(diag != NULL);
            continue;
        }
        YAMD_CHECK_INT((int)yamd_diag_get_kind(diag), it->kind);
        box = yamd_diag_layout(diag);
        box2 = yamd_diag_layout(diag);
        snap = box ? yamd_box_snapshot(box) : NULL;
        snap2 = box2 ? yamd_box_snapshot(box2) : NULL;
        YAMD_CHECK(box != NULL && m7_box_tree_valid(box) && box->w > 0.0 && box->h > 0.0);
        if (it->kind == YAMD_DIAG_SEQUENCE) {
            c1 = count_boxes(box, YAMD_BOX_DIAGRAM_ACTOR);
            c2 = count_boxes(box, YAMD_BOX_DIAGRAM_MESSAGE);
        } else {
            c1 = count_boxes(box, YAMD_BOX_DIAGRAM_NODE);
            c2 = count_boxes(box, YAMD_BOX_DIAGRAM_EDGE);
        }
        if (c1 != it->count1 || c2 != it->count2) {
            yamd_test_note("diag ref %d counts got (%d,%d) expected (%d,%d): %s", i, c1, c2,
                           it->count1, it->count2, it->source);
        }
        YAMD_CHECK_INT(c1, it->count1);
        YAMD_CHECK_INT(c2, it->count2);
        YAMD_CHECK(snap != NULL && snap2 != NULL && strcmp(snap, snap2) == 0);
        hash = m7_snapshot_hash(snap);
        if (hash != it->snapshot_hash)
            yamd_test_note("diag ref %d snapshot drift: %s", i, it->source);
        YAMD_CHECK(hash == it->snapshot_hash);
        free(snap);
        free(snap2);
        yamd_box_free(box);
        yamd_box_free(box2);
        yamd_diag_free(diag);
    }

    {
        const char *clean = "graph TD\nA[Start] --> B[Work]\nB --> C[Done]\n";
        const char *decorated =
            "graph TD\n%% comment ignored\nsubgraph Group\nA[Start] --> B[Work]\nend\n"
            "style A fill:#fff\nclassDef hot fill:#f00\nclass A hot\n"
            "linkStyle 0 stroke:#000\nclick B \"https://example.com\"\nB --> C[Done]\n";
        yamd_diag *a = yamd_diag_parse(clean, strlen(clean), 0);
        yamd_diag *b = yamd_diag_parse(decorated, strlen(decorated), 0);
        yamd_box *ba = a ? yamd_diag_layout(a) : NULL;
        yamd_box *bb = b ? yamd_diag_layout(b) : NULL;
        char *da = a ? yamd_diag_dump(a) : NULL;
        char *db = b ? yamd_diag_dump(b) : NULL;
        char *sa = ba ? yamd_box_snapshot(ba) : NULL;
        char *sb = bb ? yamd_box_snapshot(bb) : NULL;
        YAMD_CHECK(da && db && strcmp(da, db) == 0);
        YAMD_CHECK(sa && sb && strcmp(sa, sb) == 0);
        free(da);
        free(db);
        free(sa);
        free(sb);
        yamd_box_free(ba);
        yamd_box_free(bb);
        yamd_diag_free(a);
        yamd_diag_free(b);
    }
}

static const yamd_box *nth_child_box(const yamd_box *parent, int n) {
    const yamd_box *child = parent ? parent->first_child : NULL;
    while (child && n > 0) {
        child = child->next;
        n--;
    }
    return child;
}

static const yamd_box *find_text_str(const yamd_box *b, const char *text) {
    const yamd_box *c;
    if (!b) return NULL;
    if (b->type == YAMD_BOX_TEXT && b->text && strcmp(b->text, text) == 0) return b;
    for (c = b->first_child; c; c = c->next) {
        const yamd_box *hit = find_text_str(c, text);
        if (hit) return hit;
    }
    return NULL;
}

/* TC-MATH-015: pmatrix/bmatrix/Bmatrix/vmatrix/Vmatrix/cases/aligned plus the
 * legacy bare matrix, delimiter pairing and environment error reporting. */
static void case_math_matrix_environments(void) {
    static const struct {
        const char *env;
        const char *l;
        const char *r;
    } bracket_envs[] = {
        { "pmatrix", "(", ")" },   { "bmatrix", "[", "]" },  { "Bmatrix", "{", "}" },
        { "vmatrix", "|", "|" },   { "Vmatrix", "||", "||" }
    };
    size_t i;
    for (i = 0; i < sizeof bracket_envs / sizeof bracket_envs[0]; i++) {
        char tex[96];
        int written = snprintf(tex, sizeof tex,
                               "\\begin{%s}aa&b\\\\c&dd\\end{%s}",
                               bracket_envs[i].env, bracket_envs[i].env);
        yamd_math_node *node;
        yamd_math_node *mn;
        yamd_box *box;
        const yamd_box *delim, *left, *right, *grid, *c0, *c2;
        YAMD_CHECK(written > 0 && (size_t)written < sizeof tex);
        node = yamd_math_parse(tex, (size_t)written < sizeof tex ? (size_t)written : 0, NULL);
        YAMD_CHECK(node != NULL);
        if (!node) continue;
        mn = node->type == YAMD_MATH_MATRIX ? node : node->first_child;
        YAMD_CHECK(mn != NULL && mn->type == YAMD_MATH_MATRIX);
        if (mn) {
            YAMD_CHECK_INT(mn->rows, 2);
            YAMD_CHECK_INT(mn->cols, 2);
            YAMD_CHECK_STR(mn->text, bracket_envs[i].env);
        }
        box = yamd_math_layout(node);
        YAMD_CHECK(box != NULL);
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_MATRIX), 1);
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DELIM), 1);
        {
            int index = 0;
            delim = find_box(box, YAMD_BOX_DELIM, &index);
            left = delim ? delim->first_child : NULL;
            grid = left ? left->next : NULL;
            right = grid ? grid->next : NULL;
            YAMD_CHECK(left != NULL && left->type == YAMD_BOX_TEXT);
            YAMD_CHECK(right != NULL && right->type == YAMD_BOX_TEXT);
            YAMD_CHECK(right != NULL && right->next == NULL);
            if (left) {
                YAMD_CHECK_STR(left->text, bracket_envs[i].l);
                YAMD_CHECK(left->size > YAMD_BOX_FONT_SIZE);
            }
            if (right) YAMD_CHECK_STR(right->text, bracket_envs[i].r);
            if (left && grid) {
                YAMD_CHECK(left->h >= grid->h - 0.01);
                YAMD_CHECK_NEAR(grid->x, left->w, 0.01);
            }
            /* LaTeX centres matrix columns: row 0 col 0 ("aa") and row 1 col 0
             * ("c") have different widths but share a centre line. */
            c0 = nth_child_box(grid, 0);
            c2 = nth_child_box(grid, 2);
            YAMD_CHECK(c0 != NULL && c2 != NULL);
            if (c0 && c2) {
                YAMD_CHECK_NEAR(c0->x + c0->w * 0.5, c2->x + c2->w * 0.5, 0.01);
                YAMD_CHECK(c0->w > c2->w);
            }
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }

    /* cases: left brace only, two left-aligned columns. */
    {
        const char *tex = "\\begin{cases}x&x>0\\\\xxxx&\\text{if negative}\\end{cases}";
        yamd_math_error error;
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
        yamd_math_node *mn = node && node->type == YAMD_MATH_MATRIX ? node
                                           : node ? node->first_child : NULL;
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *delim, *left, *grid, *c00, *c10, *c01, *c11;
        int index = 0;
        YAMD_CHECK(node != NULL);
        YAMD_CHECK(mn != NULL && mn->rows == 2 && mn->cols == 2);
        YAMD_CHECK(box != NULL);
        delim = find_box(box, YAMD_BOX_DELIM, &index);
        left = delim ? delim->first_child : NULL;
        YAMD_CHECK(left != NULL && left->type == YAMD_BOX_TEXT && strcmp(left->text, "{") == 0);
        grid = left ? left->next : NULL;
        YAMD_CHECK(grid != NULL && grid->type == YAMD_BOX_MATRIX);
        YAMD_CHECK(grid != NULL && grid->next == NULL); /* no right brace */
        YAMD_CHECK(find_text_str(box, "if negative") != NULL);
        c00 = nth_child_box(grid, 0);
        c01 = nth_child_box(grid, 1);
        c10 = nth_child_box(grid, 2);
        c11 = nth_child_box(grid, 3);
        YAMD_CHECK(c00 && c01 && c10 && c11);
        if (c00 && c01 && c10 && c11) {
            YAMD_CHECK_NEAR(c00->x, c10->x, 0.01); /* col 0 left aligned */
            YAMD_CHECK_NEAR(c01->x, c11->x, 0.01); /* col 1 left aligned */
            YAMD_CHECK(c10->w > c00->w);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }

    /* aligned: column 0 (1st) right aligned, column 1 (2nd) left aligned. */
    {
        const char *tex = "\\begin{aligned}x&=1\\\\xxxx&=22\\end{aligned}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        const yamd_box *grid, *c00, *c01, *c10, *c11;
        int index = 0;
        YAMD_CHECK(node != NULL);
        grid = find_box(box, YAMD_BOX_MATRIX, &index);
        YAMD_CHECK(grid != NULL);
        if (grid) {
            YAMD_CHECK_INT(grid->rows, 2);
            YAMD_CHECK_INT(grid->cols, 2);
        }
        c00 = nth_child_box(grid, 0);
        c01 = nth_child_box(grid, 1);
        c10 = nth_child_box(grid, 2);
        c11 = nth_child_box(grid, 3);
        YAMD_CHECK(c00 && c01 && c10 && c11);
        if (c00 && c01 && c10 && c11) {
            YAMD_CHECK(c10->w > c00->w);
            YAMD_CHECK_NEAR(c00->x + c00->w, c10->x + c10->w, 0.01);
            YAMD_CHECK(c00->x > c10->x + 1.0);
            YAMD_CHECK_NEAR(c01->x, c11->x, 0.01);
            YAMD_CHECK(c10->y > c00->y);
        }
        yamd_box_free(box);
        yamd_math_free(node);
    }

    /* Legacy bare matrix keeps its wrapper-free shape and NULL env name. */
    {
        const char *tex = "\\begin{matrix}a&b\\\\c&d\\end{matrix}";
        yamd_math_node *node = yamd_math_parse(tex, strlen(tex), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        yamd_math_node *mn = node ? node->first_child : NULL;
        YAMD_CHECK(mn != NULL && mn->type == YAMD_MATH_MATRIX && mn->text == NULL);
        YAMD_CHECK_INT(count_boxes(box, YAMD_BOX_DELIM), 0);
        yamd_box_free(box);
        yamd_math_free(node);
    }

    /* Unsupported, mismatched or unclosed environments fail with a position. */
    {
        static const char *const bad[] = {
            "\\begin{pmatrix}a\\end{bmatrix}",
            "\\begin{matrix}a\\end{pmatrix}",
            "\\begin{aligned}a&b",
            "\\begin{foo}a\\end{foo}",
            "\\begin{pmatrix}a"
        };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            yamd_math_error error;
            yamd_math_node *node = yamd_math_parse(bad[i], strlen(bad[i]), &error);
            YAMD_CHECK(node == NULL);
            YAMD_CHECK_INT(error.set, 1);
            yamd_math_free(node);
        }
    }
}

/* TC-MATH-016: \text{...} is one literal text atom: spaces and punctuation
 * survive, the contents are not parsed as math symbols, and cell splitting
 * ignores `&` inside \text braces. */
static void case_math_text_command(void) {
    const char *tex = "\\text{if } x > 0";
    yamd_math_error error;
    yamd_math_node *node = yamd_math_parse(tex, strlen(tex), &error);
    yamd_box *box = node ? yamd_math_layout(node) : NULL;
    const yamd_box *t = find_text_str(box, "if ");
    YAMD_CHECK(node != NULL);
    YAMD_CHECK(t != NULL && t->type == YAMD_BOX_TEXT);
    if (t) YAMD_CHECK_NEAR(t->w, 20.0, 0.01); /* 8 + 8 + 4 space, one string */
    YAMD_CHECK(find_text_str(box, "i") == NULL); /* not split into math letters */
    YAMD_CHECK(box != NULL && box->w >= 20.0 + 8.0);
    yamd_box_free(box);
    yamd_math_free(node);

    node = yamd_math_parse("\\text{中文 测试}", strlen("\\text{中文 测试}"), &error);
    box = node ? yamd_math_layout(node) : NULL;
    t = find_text_str(box, "中文 测试");
    YAMD_CHECK(t != NULL);
    if (t) YAMD_CHECK_NEAR(t->w, 68.0, 0.01); /* 16*4 + 4 */
    yamd_box_free(box);
    yamd_math_free(node);

    {
        const char *mtex = "\\begin{matrix}\\text{a & b}&c\\end{matrix}";
        yamd_math_node *mn = yamd_math_parse(mtex, strlen(mtex), &error);
        yamd_box *mbox = mn ? yamd_math_layout(mn) : NULL;
        yamd_math_node *mat = mn ? (mn->type == YAMD_MATH_MATRIX ? mn : mn->first_child) : NULL;
        YAMD_CHECK(mat != NULL && mat->cols == 2 && mat->rows == 1);
        YAMD_CHECK(find_text_str(mbox, "a & b") != NULL);
        YAMD_CHECK(find_text_str(mbox, "c") != NULL);
        yamd_box_free(mbox);
        yamd_math_free(mn);
    }

    {
        const char *bad[] = { "\\text{abc", "\\text x", "\\begin{pmatrix}\\text{a}\\end{bmatrix}" };
        size_t k;
        for (k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            memset(&error, 0, sizeof error);
            node = yamd_math_parse(bad[k], strlen(bad[k]), &error);
            YAMD_CHECK(node == NULL);
            YAMD_CHECK_INT(error.set, 1);
            yamd_math_free(node);
        }
    }

    /* Real font chain advance applies to the whole \text run (fixture A=8, D=4). */
    {
        unsigned char *bytes = NULL;
        size_t len = 0;
        yamd_face *face = NULL;
        yamd_face_status status = YAMD_FACE_OK;
        yamd_font_chain *chain = NULL;
        if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs,
                               font_fixture_latin_count, 0, &bytes, &len) == 0 &&
            yamd_face_load_memory(bytes, len, &face, &status) == 0 && face) {
            chain = yamd_font_chain_new();
            if (chain && yamd_font_chain_add(chain, face) == 0) {
                node = yamd_math_parse("\\text{AD}", strlen("\\text{AD}"), &error);
                box = node ? yamd_math_layout_fonts(node, chain) : NULL;
                t = find_text_str(box, "AD");
                YAMD_CHECK(t != NULL);
                if (t) YAMD_CHECK_NEAR(t->w, 12.0, 0.01);
                yamd_box_free(box);
                yamd_math_free(node);
            }
            yamd_font_chain_free(chain);
            yamd_face_free(face);
            free(bytes);
        }
    }
}

/* TC-MATH-017: inline $...$ uses text style (limits at the right, compact
 * operator glyph), block $$...$$ uses display style (stacked limits). */
static void case_math_inline_vs_display_style(void) {
    static const char *const ops[] = { "\\sum_{i=1}^{n}", "\\prod_{k=0}^{m}" };
    size_t k;
    for (k = 0; k < sizeof ops / sizeof ops[0]; k++) {
        yamd_math_node *node = yamd_math_parse(ops[k], strlen(ops[k]), NULL);
        yamd_box *disp = node ? yamd_math_layout(node) : NULL;
        yamd_box *disp2 = node ? yamd_math_layout_style(node, YAMD_MATH_STYLE_DISPLAY) : NULL;
        yamd_box *inl = node ? yamd_math_layout_style(node, YAMD_MATH_STYLE_TEXT) : NULL;
        yamd_box *inl2 = node ? yamd_math_layout_fonts_style(node, NULL, YAMD_MATH_STYLE_TEXT) : NULL;
        char *sd1 = disp ? yamd_box_snapshot(disp) : NULL;
        char *sd2 = disp2 ? yamd_box_snapshot(disp2) : NULL;
        char *si1 = inl ? yamd_box_snapshot(inl) : NULL;
        char *si2 = inl2 ? yamd_box_snapshot(inl2) : NULL;
        const yamd_box *dop, *dglyph, *dsup, *dsub, *iop, *iglyph, *isup, *isub;
        int index = 0;
        YAMD_CHECK(node && disp && disp2 && inl && inl2);
        YAMD_CHECK(sd1 && sd2 && strcmp(sd1, sd2) == 0);
        YAMD_CHECK(si1 && si2 && strcmp(si1, si2) == 0);
        index = 0;
        dop = find_box(disp, YAMD_BOX_BIGOP, &index);
        dglyph = dop ? dop->first_child : NULL;
        dsup = dglyph ? dglyph->next : NULL;
        dsub = dsup ? dsup->next : NULL;
        YAMD_CHECK(dglyph && dsup && dsub);
        if (dglyph && dsup && dsub) {
            YAMD_CHECK(dsup->y + dsup->h <= dglyph->y + 0.01);
            YAMD_CHECK(dsub->y >= dglyph->y + dglyph->h - 0.01);
        }
        index = 0;
        iop = find_box(inl, YAMD_BOX_BIGOP, &index);
        iglyph = iop ? iop->first_child : NULL;
        isup = iglyph ? iglyph->next : NULL;
        isub = isup ? isup->next : NULL;
        YAMD_CHECK(iglyph && isup && isub);
        if (iglyph && isup && isub) {
            YAMD_CHECK(isup->x >= iglyph->x + iglyph->w - 0.01);
            YAMD_CHECK(isub->x >= iglyph->x + iglyph->w - 0.01);
            YAMD_CHECK(isup->y < isub->y);
            YAMD_CHECK(iglyph->size < dglyph->size);
        }
        if (inl && disp) YAMD_CHECK(inl->h < disp->h);
        index = 0;
        YAMD_CHECK(find_box(inl, YAMD_BOX_SCRIPT, &index) == NULL);
        free(sd1);
        free(sd2);
        free(si1);
        free(si2);
        yamd_box_free(disp);
        yamd_box_free(disp2);
        yamd_box_free(inl);
        yamd_box_free(inl2);
        yamd_math_free(node);
    }

    /* Ordinary scripts and \int text-style limits. */
    {
        yamd_math_node *node = yamd_math_parse("\\int_0^1 x^2", strlen("\\int_0^1 x^2"), NULL);
        yamd_box *inl = node ? yamd_math_layout_style(node, YAMD_MATH_STYLE_TEXT) : NULL;
        const yamd_box *iop, *iglyph, *isup;
        int index = 0;
        iop = find_box(inl, YAMD_BOX_BIGOP, &index);
        iglyph = iop ? iop->first_child : NULL;
        isup = iglyph ? iglyph->next : NULL;
        YAMD_CHECK(iglyph && isup);
        if (iglyph && isup) {
            YAMD_CHECK(strcmp(iglyph->text, "∫") == 0);
            YAMD_CHECK(isup->x >= iglyph->x + iglyph->w - 0.01);
        }
        index = 0;
        YAMD_CHECK(find_box(inl, YAMD_BOX_SCRIPT, &index) != NULL); /* x^2 keeps script */
        yamd_box_free(inl);
        yamd_math_free(node);
    }

    /* Markdown layer: $...$ reaches inline style, $$...$$ display style. */
    {
        yamd_md_options mdopts;
        yamd_layout_options opts;
        const char *imd = "before $\\sum_{i=1}^{n} x$ after";
        const char *bmd = "$$\n\\sum_{i=1}^{n} x\n$$\n";
        yamd_md_document *doc;
        yamd_box *col, *col2;
        const yamd_box *op1, *op2, *g1, *s1, *g2, *s2;
        int index = 0;
        yamd_md_options_typora(&mdopts);
        yamd_layout_options_init(&opts);
        opts.width = 500.0;

        doc = yamd_md_parse(imd, strlen(imd), &mdopts);
        YAMD_CHECK(doc != NULL);
        col = doc ? yamd_layout_document(doc, &opts) : NULL;
        index = 0;
        op1 = find_box(col, YAMD_BOX_BIGOP, &index);
        g1 = op1 ? op1->first_child : NULL;
        s1 = g1 ? g1->next : NULL;
        YAMD_CHECK(g1 && s1);
        if (g1 && s1) YAMD_CHECK(s1->x >= g1->x + g1->w - 0.05);
        yamd_box_free(col);
        yamd_md_free(doc);

        doc = yamd_md_parse(bmd, strlen(bmd), &mdopts);
        YAMD_CHECK(doc != NULL);
        col2 = doc ? yamd_layout_document(doc, &opts) : NULL;
        index = 0;
        op2 = find_box(col2, YAMD_BOX_BIGOP, &index);
        g2 = op2 ? op2->first_child : NULL;
        s2 = g2 ? g2->next : NULL;
        YAMD_CHECK(g2 && s2);
        if (g2 && s2) YAMD_CHECK(s2->y + s2->h <= g2->y + 0.05);
        yamd_box_free(col2);
        yamd_md_free(doc);
    }
}

/* TC-MATH-018: radical size variants fit the radicand height with an overline
 * rule, big operators use style-specific glyph size variants, and \left..\right
 * delimiters draw a stretched glyph at a matching size/advance. */
static void case_math_radical_and_delim_variants(void) {
    static const char *const rads[] = {
        "\\sqrt{x}",
        "\\sqrt{\\frac{a}{b}}",
        "\\sqrt{\\frac{\\frac{a}{b}}{\\frac{c}{d}}}"
    };
    double rad_size[3] = { 0.0, 0.0, 0.0 };
    double rad_w[3] = { 0.0, 0.0, 0.0 };
    double sq_h[3] = { 0.0, 0.0, 0.0 };
    size_t k;
    for (k = 0; k < 3; k++) {
        yamd_math_node *node = yamd_math_parse(rads[k], strlen(rads[k]), NULL);
        yamd_box *box = node ? yamd_math_layout(node) : NULL;
        int index = 0;
        const yamd_box *sq = find_box(box, YAMD_BOX_SQRT, &index);
        const yamd_box *radical = sq ? sq->first_child : NULL;
        const yamd_box *content = radical ? radical->next : NULL;
        const yamd_box *child, *rule = NULL;
        YAMD_CHECK(sq && radical && content);
        if (!sq || !radical || !content) {
            yamd_box_free(box);
            yamd_math_free(node);
            continue;
        }
        rad_size[k] = radical->size;
        rad_w[k] = radical->w;
        sq_h[k] = sq->h;
        YAMD_CHECK(radical->type == YAMD_BOX_TEXT && strcmp(radical->text, "√") == 0);
        for (child = sq->first_child; child; child = child->next) {
            if (child->type == YAMD_BOX_RULE) rule = child;
        }
        YAMD_CHECK(rule != NULL);
        if (rule) {
            YAMD_CHECK_INT(rule->role, YAMD_BOX_ROLE_NONE);
            YAMD_CHECK(rule->w >= content->w - 0.01);
            YAMD_CHECK(rule->y + rule->h <= content->y + 0.01);
            YAMD_CHECK(rule->x >= radical->x + radical->w - 0.01);
            YAMD_CHECK(rule->x + rule->w >= content->x + content->w - 0.01);
        }
        YAMD_CHECK(sq->h >= content->h + 2.0);
        YAMD_CHECK(radical->baseline >= -0.001 && radical->baseline <= radical->h + 0.001);
        yamd_box_free(box);
        yamd_math_free(node);
    }
    /* Variant escalation: taller radicands get a larger drawn glyph and width. */
    YAMD_CHECK(rad_w[0] > 0.0 && rad_w[1] > 0.0 && rad_w[2] > 0.0);
    YAMD_CHECK(rad_w[0] < 16.0); /* not a flat 1em character cell */
    YAMD_CHECK(rad_size[1] > rad_size[0] * 1.2);
    YAMD_CHECK(rad_size[2] > rad_size[1] * 1.15);
    YAMD_CHECK(rad_w[2] > rad_w[0] * 1.5);
    YAMD_CHECK(sq_h[2] > sq_h[0]);

    /* Delimiters stretch the glyph font size and its advance box together. */
    {
        const char *tx = "\\left(x\\right)";
        const char *tf = "\\left(\\frac{a}{b}\\right)";
        yamd_math_node *nx = yamd_math_parse(tx, strlen(tx), NULL);
        yamd_math_node *nf = yamd_math_parse(tf, strlen(tf), NULL);
        yamd_box *bx = nx ? yamd_math_layout(nx) : NULL;
        yamd_box *bf = nf ? yamd_math_layout(nf) : NULL;
        int i1 = 0, i2 = 0;
        const yamd_box *dx = find_box(bx, YAMD_BOX_DELIM, &i1);
        const yamd_box *df = find_box(bf, YAMD_BOX_DELIM, &i2);
        const yamd_box *lx = dx ? dx->first_child : NULL;
        const yamd_box *lf = df ? df->first_child : NULL;
        const yamd_box *content = lf ? lf->next : NULL;
        const yamd_box *rf = content ? content->next : NULL;
        YAMD_CHECK(lx && lf && rf);
        if (lx && lf && rf) {
            YAMD_CHECK(lf->size > lx->size * 1.3);
            YAMD_CHECK(lf->w > lx->w);
            YAMD_CHECK(lf->h >= df->h - 0.01);
            YAMD_CHECK(rf->text && strcmp(rf->text, ")") == 0);
        }
        yamd_box_free(bx);
        yamd_box_free(bf);
        yamd_math_free(nx);
        yamd_math_free(nf);
    }
}

/* SA OOM regression (math.c parse_matrix): when math_strndup fails for a
 * non-"matrix" environment (e.g. pmatrix), parse_matrix previously set
 * matrix = NULL and then unconditionally wrote matrix->rows/cols. Sweep an
 * allocation-failure point across every allocation of matrix environments so
 * each OOM branch returns NULL cleanly without NULL dereference or bad free. */
static void case_math_matrix_oom_sweep(void) {
    static const char *const k_tex[] = {
        "\\begin{pmatrix}a\\end{pmatrix}",
        "\\begin{bmatrix}a&b\\\\c&d\\end{bmatrix}",
        "\\begin{cases}x&1\\\\y&2\\end{cases}"
    };
    size_t i;
    int n;
    for (i = 0; i < sizeof k_tex / sizeof k_tex[0]; i++) {
        yamd_math_node *ctrl = yamd_math_parse(k_tex[i], strlen(k_tex[i]), NULL);
        YAMD_CHECK(ctrl != NULL);
        yamd_math_free(ctrl);
        for (n = 0; n < 160; n++) {
            yamd_math_node *node;
            yamd_math_test_fail_alloc_after(n);
            node = yamd_math_parse(k_tex[i], strlen(k_tex[i]), NULL);
            yamd_math_test_fail_alloc_after(-1);
            yamd_math_free(node);
        }
        YAMD_CHECK(1);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-MATH-OOM-SWEEP", "公式环境分配失败注入：pmatrix/bmatrix/cases 逐分配点失败返回 NULL 不崩溃", 1,
      case_math_matrix_oom_sweep },
    { "TC-MATH-001", "公式解析：x 的平方与 a/b 分式的结构", 1, case_math_parse },
    { "TC-MATH-002", "公式基础排版：字母、上标与下标的相对位置", 4, case_math_layout },
    { "TC-MATH-003", "分式：横线宽度等于分子分母中较宽者", 4, case_math_frac },
    { "TC-MATH-004", "根式：高度覆盖被开方内容", 4, case_math_sqrt_delim },
    { "TC-MATH-005", "大型运算符：求和符号与上下限的堆叠位置", 4, case_math_bigop },
    { "TC-MATH-006", "可伸长分隔符：括号高度覆盖分式", 4, case_math_sqrt_delim },
    { "TC-MATH-007", "矩阵：三行三列并对齐各列", 4, case_math_matrix },
    { "TC-MATH-008", "公式编号：标签记录与引用得到一致编号", 4, case_math_label_refs },
    { "TC-MATH-009", "公式错误：未闭合花括号报告位置", 1, case_math_parse },
    { "TC-MATH-010", "对照公式集：300 个常用命令公式的布局快照、确定性与结构不变量", 4,
      case_math_reference_300 },
    { "TC-MATH-014", "公式按字体链量宽：符号盒宽等于实际字形步进（不再用 0.5em 参考宽度导致 m/c 重叠）", 4,
      case_math_layout_fonts },
    { "TC-MATH-010b", "分式横线间距与墨色标识、\\int 右侧上下限、\\, 与 \\quad 间距、等号间距", 4,
      case_math_frac_bar_and_spacing },
    { "TC-MATH-015", "矩阵环境扩展：pmatrix 等括号环境、aligned 交替对齐、cases 左花括号、环境错误", 4,
      case_math_matrix_environments },
    { "TC-MATH-016", "\\text{} 文本原子：保留空格与整串文本、字体链量宽、单元格内 & 不误切、未闭合报错", 4,
      case_math_text_command },
    { "TC-MATH-017", "行内与独立公式样式分离：行内 \\sum 右侧上下标与紧凑字形、块级堆叠上下限", 4,
      case_math_inline_vs_display_style },
    { "TC-MATH-018", "数学变体几何：根号高度变体与横线、\\left 括号字形随内容拉伸、根号宽度不再按 1em 估", 4,
      case_math_radical_and_delim_variants },
    { "TC-DIA-001", "流程图：三个节点的分层布局", 4, case_flow_layout },
    { "TC-DIA-002", "时序图：三个参与者与两条消息", 4, case_sequence_layout },
    { "TC-DIA-003", "Mermaid 兼容：graph 与 flowchart 结果一致", 4, case_mermaid_compat },
    { "TC-DIA-004", "图表对照样例：60 个流程图与时序图的布局快照、结构计数与装饰忽略", 4,
      case_diag_reference_60 }
};

const yamd_test_suite yamd_suite_vis = { "vis", k_cases,
                                         (int)(sizeof k_cases / sizeof k_cases[0]) };
