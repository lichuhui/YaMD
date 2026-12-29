/* FR-DIA-001 (flowchart.js syntax in `flow` / auto-detected blocks) and
 * FR-DIA-007 (single-diagram in-memory export to SVG, PNG and JPEG). */
#include "test.h"

#include "core/diag.h"
#include "core/diagram_board.h"
#include "core/cmd.h"
#include "core/display.h"
#include "core/png.h"
#include "core/theme.h"
#include "service/diagram_export.h"
#include "service/i18n.h"
#include "service/image_jpeg.h"
#include "shell/app.h"
#include "shell/ui_cui.h"

#include <cui/cui.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int count_box_type(const yamd_box *root, yamd_box_type type) {
    const yamd_box *child;
    int count = 0;
    if (!root) return 0;
    if (root->type == type) count++;
    for (child = root->first_child; child != NULL; child = child->next) {
        count += count_box_type(child, type);
    }
    return count;
}

static const yamd_box *find_node_box(const yamd_box *root, const char *id) {
    const yamd_box *c;
    if (!root || !id) return NULL;
    for (c = root->first_child; c != NULL; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_NODE && c->alt != NULL &&
            strcmp(c->alt, id) == 0) {
            return c;
        }
    }
    return NULL;
}

static int has_edge_box_label(const yamd_box *root, const char *text) {
    const yamd_box *c;
    if (!root || !text) return 0;
    for (c = root->first_child; c != NULL; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_EDGE && c->text != NULL &&
            strcmp(c->text, text) == 0) {
            return 1;
        }
    }
    return 0;
}

static int box_tree_sane(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return 1;
    if (!isfinite(box->x) || !isfinite(box->y) || !isfinite(box->w) ||
        !isfinite(box->h) || !isfinite(box->baseline)) {
        return 0;
    }
    if (box->w < 0.0 || box->h < 0.0) return 0;
    if (box->baseline < -0.001 || box->baseline > box->h + 0.001) return 0;
    for (child = box->first_child; child != NULL; child = child->next) {
        if (!box_tree_sane(child)) return 0;
    }
    return 1;
}

static int find_node_index(const yamd_diag *d, const char *id) {
    int i, count;
    if (!d || !id) return -1;
    count = yamd_diag_node_count(d);
    for (i = 0; i < count; i++) {
        const char *nid = NULL;
        if (yamd_diag_node_at(d, i, &nid, NULL) == 1 && nid != NULL &&
            strcmp(nid, id) == 0) {
            return i;
        }
    }
    return -1;
}

static int has_edge(const yamd_diag *d, const char *from_id, const char *to_id,
                    const char *label) {
    int fi = find_node_index(d, from_id);
    int ti = find_node_index(d, to_id);
    int e, count;
    if (fi < 0 || ti < 0) return 0;
    count = yamd_diag_edge_count(d);
    for (e = 0; e < count; e++) {
        int src = -1, dst = -1;
        if (yamd_diag_edge_at(d, e, &src, &dst) == 1 && src == fi && dst == ti) {
            if (!label) return 1;
            {
                const char *el = yamd_diag_edge_label_at(d, e);
                if (el != NULL && strcmp(el, label) == 0) return 1;
            }
        }
    }
    return 0;
}

static int node_label_is(const yamd_diag *d, const char *id, const char *expected) {
    int idx = find_node_index(d, id);
    const char *nid = NULL, *label = NULL;
    if (idx < 0 || !expected) return 0;
    if (yamd_diag_node_at(d, idx, &nid, &label) != 1) return 0;
    return nid != NULL && label != NULL && strcmp(nid, id) == 0 &&
           strcmp(label, expected) == 0;
}

static int node_shape_is(const yamd_diag *d, const char *id, int expected_shape) {
    int idx = find_node_index(d, id);
    if (idx < 0) return 0;
    return yamd_diag_node_shape_at(d, idx) == expected_shape;
}

static void case_flowchart_parse_topology(void) {
    /* FR-DIA-001 */
    static const char k_source[] =
        "st=>start: Begin\n"
        "op=>operation: Process Data\n"
        "cond=>condition: x > 0?\n"
        "io=>inputoutput: Output Result\n"
        "sub=>subroutine: Sub Flow\n"
        "en=>end: End\n"
        "\n"
        "st->op->cond\n"
        "cond(yes)->io\n"
        "cond(no)->sub\n"
        "sub->op\n"
        "io->en\n";
    static const char k_zh[] =
        "st=>start: 开始\n"
        "op=>operation: 处理数据\n"
        "io=>inputoutput: 输出结果\n"
        "st->op\n"
        "op->io\n";
    int hint;

    for (hint = 0; hint <= 1; hint += 1) {
        yamd_diag *d = yamd_diag_parse(k_source, strlen(k_source), hint);
        char *dump;
        int src = -77, dst = -88;
        const char *id = NULL, *label = NULL;
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_FLOW);
            YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 1);
            YAMD_CHECK_INT(yamd_diag_node_count(d), 6);
            YAMD_CHECK_INT(yamd_diag_edge_count(d), 6);

            YAMD_CHECK(node_label_is(d, "st", "Begin"));
            YAMD_CHECK(node_label_is(d, "op", "Process Data"));
            YAMD_CHECK(node_label_is(d, "cond", "x > 0?"));
            YAMD_CHECK(node_label_is(d, "io", "Output Result"));
            YAMD_CHECK(node_label_is(d, "sub", "Sub Flow"));
            YAMD_CHECK(node_label_is(d, "en", "End"));

            YAMD_CHECK(node_shape_is(d, "st", YAMD_DIAG_SHAPE_ROUND));
            YAMD_CHECK(node_shape_is(d, "op", YAMD_DIAG_SHAPE_RECT));
            YAMD_CHECK(node_shape_is(d, "cond", YAMD_DIAG_SHAPE_DIAMOND));
            YAMD_CHECK(node_shape_is(d, "io", YAMD_DIAG_SHAPE_PARALLELOGRAM));
            YAMD_CHECK(node_shape_is(d, "sub", YAMD_DIAG_SHAPE_SUBROUTINE));
            YAMD_CHECK(node_shape_is(d, "en", YAMD_DIAG_SHAPE_ROUND));

            /* Chain `st->op->cond` builds BOTH hops; branch labels ride on edges. */
            YAMD_CHECK(has_edge(d, "st", "op", ""));
            YAMD_CHECK(has_edge(d, "op", "cond", ""));
            YAMD_CHECK(has_edge(d, "cond", "io", "yes"));
            YAMD_CHECK(has_edge(d, "cond", "sub", "no"));
            YAMD_CHECK(has_edge(d, "sub", "op", ""));
            YAMD_CHECK(has_edge(d, "io", "en", ""));

            /* Index-level edge accessors match the declared insertion order. */
            YAMD_CHECK_INT(yamd_diag_edge_at(d, 0, &src, &dst), 1);
            YAMD_CHECK_INT(src, 0);
            YAMD_CHECK_INT(dst, 1);
            YAMD_CHECK_INT(yamd_diag_edge_at(d, 2, &src, &dst), 1);
            YAMD_CHECK_INT(src, 2);
            YAMD_CHECK_INT(dst, 3);
            if (yamd_diag_edge_label_at(d, 2) != NULL)
                YAMD_CHECK_STR(yamd_diag_edge_label_at(d, 2), "yes");
            YAMD_CHECK_INT(yamd_diag_edge_at(d, 3, &src, &dst), 1);
            YAMD_CHECK_INT(src, 2);
            YAMD_CHECK_INT(dst, 4);
            if (yamd_diag_edge_label_at(d, 3) != NULL)
                YAMD_CHECK_STR(yamd_diag_edge_label_at(d, 3), "no");

            /* Out-of-range queries fail without writing out pointers. */
            src = -77;
            dst = -88;
            YAMD_CHECK_INT(yamd_diag_edge_at(d, -1, &src, &dst), 0);
            YAMD_CHECK_INT(yamd_diag_edge_at(d, 6, &src, &dst), 0);
            YAMD_CHECK_INT(src, -77);
            YAMD_CHECK_INT(dst, -88);
            YAMD_CHECK_INT(yamd_diag_node_at(d, 6, &id, &label), 0);
            YAMD_CHECK_INT(yamd_diag_node_shape_at(d, 6), -1);
            YAMD_CHECK(yamd_diag_edge_label_at(d, 6) == NULL);

            if (yamd_diag_node_at(d, 0, &id, &label) == 1 && id != NULL &&
                label != NULL) {
                YAMD_CHECK_STR(id, "st");
                YAMD_CHECK_STR(label, "Begin");
                YAMD_CHECK(strstr(label, "=>") == NULL);
            } else {
                YAMD_CHECK(0);
            }
            dump = yamd_diag_dump(d);
            YAMD_CHECK(dump != NULL);
            if (dump) {
                YAMD_CHECK(strstr(dump, "shape=round") != NULL);
                YAMD_CHECK(strstr(dump, "shape=diamond") != NULL);
                YAMD_CHECK(strstr(dump, "shape=parallelogram") != NULL);
                YAMD_CHECK(strstr(dump, "shape=subroutine") != NULL);
                YAMD_CHECK(strstr(dump, "\"yes\"") != NULL);
                YAMD_CHECK(strstr(dump, "\"no\"") != NULL);
                YAMD_CHECK(strstr(dump, "=>start:") == NULL);
                free(dump);
            }
            yamd_diag_free(d);
        }

        {
            yamd_diag *zh = yamd_diag_parse(k_zh, strlen(k_zh), hint);
            YAMD_CHECK(zh != NULL);
            if (zh) {
                YAMD_CHECK_INT(yamd_diag_node_count(zh), 3);
                YAMD_CHECK_INT(yamd_diag_edge_count(zh), 2);
                YAMD_CHECK(node_label_is(zh, "st", "开始"));
                YAMD_CHECK(node_label_is(zh, "op", "处理数据"));
                YAMD_CHECK(node_label_is(zh, "io", "输出结果"));
                YAMD_CHECK(has_edge(zh, "st", "op", NULL));
                YAMD_CHECK(has_edge(zh, "op", "io", NULL));
                yamd_diag_free(zh);
            }
        }
    }
}

static void case_flowchart_layout_geometry(void) {
    /* FR-DIA-001 */
    static const char k_source[] =
        "st=>start: 开始\n"
        "op=>operation: 处理数据\n"
        "cond=>condition: 继续吗?\n"
        "io=>inputoutput: 输出结果\n"
        "sub=>subroutine: 子流程\n"
        "en=>end: 结束\n"
        "st->op->cond\n"
        "cond(yes)->io->en\n"
        "cond(no)->sub->op\n";
    yamd_diag *d = yamd_diag_parse(k_source, strlen(k_source), 1);
    yamd_box *root, *root2;
    char *snap1, *snap2;
    const yamd_box *b_st, *b_op, *b_io, *c;
    int node_seen = 0;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_node_count(d), 6);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 6);

    root = yamd_diag_layout(d);
    root2 = yamd_diag_layout(d);
    YAMD_CHECK(root != NULL && root2 != NULL);
    if (!root || !root2) {
        yamd_box_free(root);
        yamd_box_free(root2);
        yamd_diag_free(d);
        return;
    }
    YAMD_CHECK_INT(root->type, YAMD_BOX_CANVAS);
    YAMD_CHECK(root->w > 0.0 && root->h > 0.0);
    YAMD_CHECK(box_tree_sane(root));
    YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_NODE), 6);
    YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_EDGE), 6);

    b_st = find_node_box(root, "st");
    b_op = find_node_box(root, "op");
    b_io = find_node_box(root, "io");
    YAMD_CHECK(b_st != NULL && b_op != NULL && b_io != NULL);
    if (b_st && b_op && b_io) {
        YAMD_CHECK(b_st->text != NULL && strcmp(b_st->text, "开始") == 0);
        YAMD_CHECK(b_op->text != NULL && strcmp(b_op->text, "处理数据") == 0);
        YAMD_CHECK(b_io->text != NULL && strcmp(b_io->text, "输出结果") == 0);
        YAMD_CHECK(b_st->w > 0.0 && b_st->h > 0.0);
        YAMD_CHECK(b_op->y > b_st->y); /* layered top-down */
    }
    for (c = root->first_child; c != NULL; c = c->next) {
        if (c->type != YAMD_BOX_DIAGRAM_NODE) continue;
        node_seen++;
        YAMD_CHECK(c->text != NULL);
        if (c->text) {
            YAMD_CHECK(strstr(c->text, "=>") == NULL);
            YAMD_CHECK(strstr(c->text, "start:") == NULL);
        }
        YAMD_CHECK(c->w > 0.0 && c->h > 0.0);
    }
    YAMD_CHECK_INT(node_seen, 6);

    YAMD_CHECK(has_edge_box_label(root, "yes"));
    YAMD_CHECK(has_edge_box_label(root, "no"));

    snap1 = yamd_box_snapshot(root);
    snap2 = yamd_box_snapshot(root2);
    YAMD_CHECK(snap1 != NULL && snap2 != NULL);
    if (snap1 && snap2) {
        YAMD_CHECK_STR(snap1, snap2);
        YAMD_CHECK(strstr(snap1, "开始") != NULL);
        YAMD_CHECK(strstr(snap1, "处理数据") != NULL);
        YAMD_CHECK(strstr(snap1, "yes") != NULL);
        YAMD_CHECK(strstr(snap1, "=>start") == NULL);
    }
    free(snap1);
    free(snap2);
    yamd_box_free(root);
    yamd_box_free(root2);
    yamd_diag_free(d);
}

static void case_flowchart_edge_inputs(void) {
    /* FR-DIA-001 */
    static const char k_crlf[] =
        "\r\n"
        "  # 注释\r\n"
        "\t// 注释\r\n"
        "%% mermaid style comment\r\n"
        "  st=>start:  开始  \r\n"
        "\r\n"
        "\top=>operation:\t处理数据 \t\r\n"
        "  st -> op  \r\n";
    static const char k_forward[] =
        "a->b->c\n"
        "b=>operation: Middle\n"
        "c=>end: Done\n";
    static const char k_loops[] =
        "st=>start: S\n"
        "st->missing->st\n"
        "st->st\n";
    static const char k_defs_only[] =
        "st=>start: Only\n"
        "op=>operation: Lonely\n";
    static const char k_malformed[] =
        "st=>start: S\n"
        "st->\n"
        "cond(yes\n"
        "->op\n"
        "random text line\n"
        "a->b(c\n";
    int hint;

    for (hint = 0; hint <= 1; hint += 1) {
        yamd_diag *d = yamd_diag_parse(k_crlf, strlen(k_crlf), hint);
        yamd_box *box;
        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 1);
        YAMD_CHECK_INT(yamd_diag_node_count(d), 2);
        YAMD_CHECK_INT(yamd_diag_edge_count(d), 1);
        YAMD_CHECK(node_label_is(d, "st", "开始"));
        YAMD_CHECK(node_label_is(d, "op", "处理数据"));
        YAMD_CHECK(has_edge(d, "st", "op", NULL));
        box = yamd_diag_layout(d);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK(box->w > 0.0 && box->h > 0.0 && box_tree_sane(box));
            YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_NODE), 2);
            YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_EDGE), 1);
            yamd_box_free(box);
        }
        yamd_diag_free(d);
    }

    {
        yamd_diag *d = yamd_diag_parse(k_forward, strlen(k_forward), 1);
        yamd_box *box;
        const yamd_box *na;
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK_INT(yamd_diag_node_count(d), 3);
            YAMD_CHECK_INT(yamd_diag_edge_count(d), 2);
            YAMD_CHECK(node_label_is(d, "b", "Middle"));
            YAMD_CHECK(node_label_is(d, "c", "Done"));
            YAMD_CHECK(node_label_is(d, "a", "")); /* undefined placeholder */
            box = yamd_diag_layout(d);
            YAMD_CHECK(box != NULL && box->w > 0.0 && box->h > 0.0);
            na = box ? find_node_box(box, "a") : NULL;
            YAMD_CHECK(na != NULL);
            if (na && na->text) YAMD_CHECK_STR(na->text, "a"); /* falls back to id */
            yamd_box_free(box);
            yamd_diag_free(d);
        }
    }

    {
        yamd_diag *d = yamd_diag_parse(k_loops, strlen(k_loops), 1);
        yamd_box *box;
        char *dump;
        int e, node_count;
        YAMD_CHECK(d != NULL);
        if (d) {
            node_count = yamd_diag_node_count(d);
            YAMD_CHECK_INT(node_count, 2);
            YAMD_CHECK_INT(yamd_diag_edge_count(d), 3);
            for (e = 0; e < yamd_diag_edge_count(d); e++) {
                int src = -1, dst = -1;
                YAMD_CHECK_INT(yamd_diag_edge_at(d, e, &src, &dst), 1);
                YAMD_CHECK(src >= 0 && src < node_count);
                YAMD_CHECK(dst >= 0 && dst < node_count);
            }
            box = yamd_diag_layout(d);
            YAMD_CHECK(box != NULL);
            if (box) {
                YAMD_CHECK(box->w > 0.0 && box->h > 0.0 && box_tree_sane(box));
                YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_NODE), 2);
                YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_EDGE), 3);
                yamd_box_free(box);
            }
            dump = yamd_diag_dump(d);
            YAMD_CHECK(dump != NULL);
            free(dump);
            yamd_diag_free(d);
        }
    }

    {
        yamd_diag *d = yamd_diag_parse(k_defs_only, strlen(k_defs_only), 1);
        yamd_box *box;
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK_INT(yamd_diag_node_count(d), 2);
            YAMD_CHECK_INT(yamd_diag_edge_count(d), 0);
            box = yamd_diag_layout(d);
            YAMD_CHECK(box != NULL);
            if (box) {
                YAMD_CHECK(box->w > 0.0 && box->h > 0.0 && box_tree_sane(box));
                YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_NODE), 2);
                YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_EDGE), 0);
                yamd_box_free(box);
            }
            yamd_diag_free(d);
        }
    }

    for (hint = 0; hint <= 1; hint += 1) {
        yamd_diag *d = yamd_diag_parse(k_malformed, strlen(k_malformed), hint);
        yamd_box *box;
        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_node_count(d), 1);
        YAMD_CHECK_INT(yamd_diag_edge_count(d), 0);
        box = yamd_diag_layout(d);
        YAMD_CHECK(box != NULL);
        if (box) {
            YAMD_CHECK(box->w > 0.0 && box->h > 0.0 && box_tree_sane(box));
            yamd_box_free(box);
        }
        yamd_diag_free(d);
    }

    {
        yamd_diag *empty = yamd_diag_parse(NULL, 0, 1);
        yamd_box *box;
        const char *id = NULL;
        int src = 1, dst = 2;
        YAMD_CHECK(yamd_diag_parse(NULL, 5, 1) == NULL);
        YAMD_CHECK_INT(yamd_diag_node_count(NULL), 0);
        YAMD_CHECK_INT(yamd_diag_edge_count(NULL), 0);
        YAMD_CHECK_INT(yamd_diag_is_flowchart_js(NULL), 0);
        YAMD_CHECK_INT(yamd_diag_node_shape_at(NULL, 0), -1);
        YAMD_CHECK(yamd_diag_edge_label_at(NULL, 0) == NULL);
        YAMD_CHECK_INT(yamd_diag_edge_at(NULL, 0, &src, &dst), 0);
        YAMD_CHECK_INT(yamd_diag_node_at(NULL, 0, &id, NULL), 0);
        YAMD_CHECK(empty != NULL);
        if (empty) {
            YAMD_CHECK_INT(yamd_diag_node_count(empty), 0);
            box = yamd_diag_layout(empty);
            YAMD_CHECK(box != NULL && box->w > 0.0 && box->h > 0.0);
            yamd_box_free(box);
            yamd_diag_free(empty);
        }
        /* Regression (fuzz iteration 42508): malformed flowchart with a stray
         * non-UTF-8 byte and subgraph amp syntax may yield no node/group boxes;
         * canvas extents must still be finite and positive. */
        {
            static const char k_fuzz_42508[] = "graph TD\n:\237A--x\nbb&]A->>B: hello\nstyle A fill:#f9f\n";
            yamd_diag *mal = yamd_diag_parse(k_fuzz_42508, sizeof k_fuzz_42508 - 1u, 0);
            if (mal) {
                yamd_box *mb = yamd_diag_layout(mal);
                YAMD_CHECK(mb != NULL && mb->w > 0.0 && mb->h > 0.0);
                yamd_box_free(mb);
                yamd_diag_free(mal);
            }
        }
    }
}

static void case_mermaid_regression(void) {
    /* FR-DIA-001 */
    static const char k_td[] = "graph TD\nA-->B\n";
    static const char k_lr[] = "flowchart LR\nA[文本] --> B[目标]\n";
    int hint;

    for (hint = 0; hint <= 1; hint += 1) {
        yamd_diag *d = yamd_diag_parse(k_td, strlen(k_td), hint);
        yamd_box *box;
        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_FLOW);
        YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 0);
        YAMD_CHECK_INT(yamd_diag_node_count(d), 2);
        YAMD_CHECK_INT(yamd_diag_edge_count(d), 1);
        YAMD_CHECK(node_label_is(d, "A", ""));
        YAMD_CHECK(has_edge(d, "A", "B", NULL));
        box = yamd_diag_layout(d);
        YAMD_CHECK(box != NULL);
        if (box) {
            const yamd_box *ba = find_node_box(box, "A");
            const yamd_box *bb = find_node_box(box, "B");
            YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_NODE), 2);
            YAMD_CHECK_INT(count_box_type(box, YAMD_BOX_DIAGRAM_EDGE), 1);
            YAMD_CHECK_NEAR(box->w, 120.0, 1e-6);
            YAMD_CHECK_NEAR(box->h, 146.0, 1e-6);
            YAMD_CHECK(ba != NULL && bb != NULL);
            if (ba && bb) {
                YAMD_CHECK(ba->text != NULL && strcmp(ba->text, "A") == 0);
                YAMD_CHECK(bb->text != NULL && strcmp(bb->text, "B") == 0);
                YAMD_CHECK_NEAR(ba->x, 0.0, 1e-6);
                YAMD_CHECK_NEAR(ba->y, 0.0, 1e-6);
                YAMD_CHECK_NEAR(bb->x, 0.0, 1e-6);
                YAMD_CHECK_NEAR(bb->y, 90.0, 1e-6);
            }
            yamd_box_free(box);
        }
        yamd_diag_free(d);
    }

    {
        yamd_diag *d0 = yamd_diag_parse(k_td, strlen(k_td), 0);
        yamd_diag *d1 = yamd_diag_parse(k_td, strlen(k_td), 1);
        char *dump0 = d0 ? yamd_diag_dump(d0) : NULL;
        char *dump1 = d1 ? yamd_diag_dump(d1) : NULL;
        YAMD_CHECK(dump0 != NULL && dump1 != NULL);
        if (dump0 && dump1) YAMD_CHECK_STR(dump0, dump1);
        if (dump0) YAMD_CHECK(strstr(dump0, "shape=") == NULL);
        free(dump0);
        free(dump1);
        yamd_diag_free(d0);
        yamd_diag_free(d1);
    }

    for (hint = 0; hint <= 1; hint += 1) {
        yamd_diag *d = yamd_diag_parse(k_lr, strlen(k_lr), hint);
        yamd_box *box;
        int src = -1, dst = -1;
        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_FLOW);
        YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 0);
        YAMD_CHECK_INT(yamd_diag_node_count(d), 2);
        YAMD_CHECK_INT(yamd_diag_edge_count(d), 1);
        YAMD_CHECK_INT(yamd_diag_edge_at(d, 0, &src, &dst), 1);
        YAMD_CHECK_INT(src, 0);
        YAMD_CHECK_INT(dst, 1);
        YAMD_CHECK(node_label_is(d, "A", "文本"));
        YAMD_CHECK(node_label_is(d, "B", "目标"));
        box = yamd_diag_layout(d);
        YAMD_CHECK(box != NULL);
        if (box) {
            const yamd_box *ba = find_node_box(box, "A");
            const yamd_box *bb = find_node_box(box, "B");
            YAMD_CHECK_NEAR(box->w, 300.0, 1e-6);
            YAMD_CHECK_NEAR(box->h, 56.0, 1e-6);
            YAMD_CHECK(ba != NULL && bb != NULL);
            if (ba && bb) {
                YAMD_CHECK(ba->text != NULL && strcmp(ba->text, "文本") == 0);
                YAMD_CHECK(bb->text != NULL && strcmp(bb->text, "目标") == 0);
                YAMD_CHECK_NEAR(ba->x, 0.0, 1e-6);
                YAMD_CHECK_NEAR(bb->x, 180.0, 1e-6);
                YAMD_CHECK_NEAR(ba->y, 0.0, 1e-6);
                YAMD_CHECK_NEAR(bb->y, 0.0, 1e-6);
            }
            yamd_box_free(box);
        }
        yamd_diag_free(d);
    }

    {
        const char *thick = "graph TD\nA==>B\n";
        yamd_diag *d = yamd_diag_parse(thick, strlen(thick), 0);
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 0);
            yamd_diag_free(d);
        }
    }
}

static int svg_is_complete(const char *svg, size_t svg_len) {
    if (!svg || svg_len < 11) return 0;
    if (memcmp(svg, "<svg", 4) != 0) return 0;
    if (memcmp(svg + svg_len - 6, "</svg>", 6) != 0) return 0;
    return svg_len == strlen(svg);
}

static void case_export_svg(void) {
    /* FR-DIA-007 */
    static const char k_source[] =
        "st=>start: 开始\n"
        "op=>operation: 处理数据\n"
        "c=>condition: x > 0?\n"
        "en=>end: 完成\n"
        "st->op->c\n"
        "c(yes)->en\n"
        "c(no)->op\n";
    static const char k_escape[] =
        "a=>start: A&B\n"
        "b=>operation: x < 1 && y > 2\n"
        "a->b\n";
    yamd_theme theme;
    char *svg = NULL;
    size_t svg_len = 0;

    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    YAMD_CHECK_INT(yamd_diagram_export_svg(k_source, strlen(k_source), 1, &theme,
                                           &svg, &svg_len),
                   1);
    YAMD_CHECK(svg != NULL && svg_len > 0);
    if (svg) {
        YAMD_CHECK(svg_is_complete(svg, svg_len));
        YAMD_CHECK(strstr(svg, "class=\"diagram\"") != NULL);
        YAMD_CHECK(strstr(svg, "开始") != NULL);
        YAMD_CHECK(strstr(svg, "处理数据") != NULL);
        YAMD_CHECK(strstr(svg, ">yes</text>") != NULL);
        YAMD_CHECK(strstr(svg, ">no</text>") != NULL);
        YAMD_CHECK(strstr(svg, "=>start") == NULL);
        YAMD_CHECK(strstr(svg, "nan") == NULL);
        YAMD_CHECK(strstr(svg, "NaN") == NULL);
        free(svg);
        svg = NULL;
        svg_len = 0;
    }

    /* hint=0 auto-detects flowchart.js and NULL theme uses built-in light. */
    YAMD_CHECK_INT(yamd_diagram_export_svg(k_source, strlen(k_source), 0, NULL,
                                           &svg, &svg_len),
                   1);
    YAMD_CHECK(svg_is_complete(svg, svg_len));
    if (svg) {
        YAMD_CHECK(strstr(svg, "开始") != NULL);
        free(svg);
        svg = NULL;
        svg_len = 0;
    }

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_escape, strlen(k_escape), 1, &theme,
                                           &svg, &svg_len),
                   1);
    YAMD_CHECK(svg_is_complete(svg, svg_len));
    if (svg) {
        YAMD_CHECK(strstr(svg, "A&amp;B") != NULL);
        YAMD_CHECK(strstr(svg, "x &lt; 1 &amp;&amp; y &gt; 2") != NULL);
        YAMD_CHECK(strstr(svg, "x < 1") == NULL);
        YAMD_CHECK(strstr(svg, "nan") == NULL);
        free(svg);
        svg = NULL;
        svg_len = 0;
    }

    {
        const char *mmd = "graph TD\nA[Start] --> B[Finish]\n";
        YAMD_CHECK_INT(yamd_diagram_export_svg(mmd, strlen(mmd), 0, &theme, &svg,
                                               &svg_len),
                       1);
        YAMD_CHECK(svg_is_complete(svg, svg_len));
        if (svg) {
            YAMD_CHECK(strstr(svg, "Start") != NULL);
            YAMD_CHECK(strstr(svg, "Finish") != NULL);
            YAMD_CHECK(strstr(svg, "nan") == NULL);
            free(svg);
        }
    }
}

static void case_export_png(void) {
    /* FR-DIA-007 */
    static const unsigned char k_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    static const char k_source[] =
        "st=>start: Begin\nop=>operation: Work\nen=>end: Done\nst->op->en\n";
    unsigned char *png = NULL, *png1 = NULL, *png0 = NULL;
    size_t png_len = 0, png1_len = 0, png0_len = 0;
    yamd_png_info info, info1, info0;
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *img;
    yamd_theme theme;
    yamd_rgba bg;

    memset(&info, 0, sizeof info);
    memset(&info1, 0, sizeof info1);
    memset(&info0, 0, sizeof info0);
    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    bg = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);

    YAMD_CHECK_INT(yamd_diagram_export_png(k_source, strlen(k_source), 1, 2, &png,
                                           &png_len),
                   1);
    YAMD_CHECK(png != NULL && png_len > sizeof k_sig);
    if (!png || png_len <= sizeof k_sig) {
        free(png);
        return;
    }
    YAMD_CHECK_MEM(png, k_sig, sizeof k_sig);
    YAMD_CHECK_INT(yamd_png_probe(png, png_len, &info), YAMD_PNG_OK);
    YAMD_CHECK(info.width > 0 && info.height > 0);
    YAMD_CHECK_INT(info.bit_depth, 8);
    YAMD_CHECK_INT(info.color_type, 6);

    YAMD_CHECK_INT(yamd_diagram_export_png(k_source, strlen(k_source), 1, 1, &png1,
                                           &png1_len),
                   1);
    if (png1) {
        YAMD_CHECK_INT(yamd_png_probe(png1, png1_len, &info1), YAMD_PNG_OK);
        YAMD_CHECK(info1.width > 0 && info1.height > 0);
        YAMD_CHECK_INT((long long)info.width, (long long)info1.width * 2);
        YAMD_CHECK_INT((long long)info.height, (long long)info1.height * 2);
    }

    /* scale <= 0 defaults to 2 (documented). */
    YAMD_CHECK_INT(yamd_diagram_export_png(k_source, strlen(k_source), 1, 0, &png0,
                                           &png0_len),
                   1);
    if (png0) {
        YAMD_CHECK_INT(yamd_png_probe(png0, png0_len, &info0), YAMD_PNG_OK);
        YAMD_CHECK_INT((long long)info0.width, (long long)info.width);
        YAMD_CHECK_INT((long long)info0.height, (long long)info.height);
    }

    img = yamd_png_decode(png, png_len, &perr);
    YAMD_CHECK(img != NULL);
    YAMD_CHECK_INT(perr, YAMD_PNG_OK);
    if (img) {
        size_t total, idx, transparent = 0, non_bg = 0;
        YAMD_CHECK(img->pixels != NULL);
        YAMD_CHECK_INT((long long)img->width, (long long)info.width);
        YAMD_CHECK_INT((long long)img->height, (long long)info.height);
        total = (size_t)img->width * (size_t)img->height;
        if (img->pixels != NULL) {
            for (idx = 0; idx < total; idx++) {
                const unsigned char *px = img->pixels + idx * 4u;
                if (px[3] == 0) transparent++;
                if (px[0] != bg.r || px[1] != bg.g || px[2] != bg.b) non_bg++;
            }
            YAMD_CHECK_INT((long long)transparent, 0);
            YAMD_CHECK(non_bg > 0 && non_bg < total);
        }
        yamd_image_free(img);
    }

    free(png);
    free(png1);
    free(png0);
}

static void case_export_jpg(void) {
    /* FR-DIA-007 */
    static const char k_source[] =
        "st=>start: 开始\nop=>operation: 处理数据\nen=>end: 完成\nst->op->en\n";
    static const int k_qualities[] = {0, -5, 1, 100, 101, 1000};
    unsigned char *jpg = NULL;
    size_t jpg_len = 0;
    double jw = 0.0, jh = 0.0;
    yamd_image *img;
    size_t i;

    YAMD_CHECK_INT(yamd_diagram_export_jpg(k_source, strlen(k_source), 1, 2, 85,
                                           &jpg, &jpg_len),
                   1);
    YAMD_CHECK(jpg != NULL && jpg_len > 4);
    if (!jpg || jpg_len <= 4) {
        free(jpg);
        return;
    }
    YAMD_CHECK_INT(jpg[0], 0xFF);
    YAMD_CHECK_INT(jpg[1], 0xD8);
    YAMD_CHECK_INT(jpg[jpg_len - 2], 0xFF);
    YAMD_CHECK_INT(jpg[jpg_len - 1], 0xD9);
    YAMD_CHECK_INT(yamd_jpeg_probe(jpg, jpg_len, &jw, &jh), 1);
    YAMD_CHECK(jw > 0.0 && jh > 0.0);

    img = yamd_jpeg_decode(jpg, jpg_len);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK(img->pixels != NULL && img->width > 0 && img->height > 0);
        if (img->pixels != NULL) {
            size_t total = (size_t)img->width * (size_t)img->height;
            size_t p;
            int all_opaque = 1;
            for (p = 0; p < total; p++) {
                if (img->pixels[p * 4u + 3u] != 255u) all_opaque = 0;
            }
            YAMD_CHECK(all_opaque);
        }
        yamd_image_free(img);
    }
    free(jpg);
    jpg = NULL;
    jpg_len = 0;

    for (i = 0; i < sizeof k_qualities / sizeof k_qualities[0]; i++) {
        unsigned char *qbuf = NULL;
        size_t qlen = 0;
        double qw = 0.0, qh = 0.0;
        YAMD_CHECK_INT(yamd_diagram_export_jpg(k_source, strlen(k_source), 0,
                                               1, k_qualities[i], &qbuf, &qlen),
                       1);
        YAMD_CHECK(qbuf != NULL && qlen > 4);
        YAMD_CHECK_INT(yamd_jpeg_probe(qbuf, qlen, &qw, &qh), 1);
        free(qbuf);
    }

    /* Sequence diagrams and Mermaid flowcharts export through the same path. */
    {
        const char *seq = "sequenceDiagram\nparticipant A\nparticipant B\nA->B: hi\n";
        unsigned char *sbuf = NULL;
        size_t slen = 0;
        double sw = 0.0, sh = 0.0;
        YAMD_CHECK_INT(yamd_diagram_export_jpg(seq, strlen(seq), 2, 1, 80, &sbuf,
                                               &slen),
                       1);
        YAMD_CHECK_INT(yamd_jpeg_probe(sbuf, slen, &sw, &sh), 1);
        YAMD_CHECK(sw > 0.0 && sh > 0.0);
        free(sbuf);

        {
            const char *mmd = "graph TD\nA[Start] --> B[Finish]\n";
            unsigned char *mbuf = NULL;
            size_t mlen = 0;
            YAMD_CHECK_INT(yamd_diagram_export_jpg(mmd, strlen(mmd), 0, 2, 90, &mbuf,
                                                   &mlen),
                           1);
            YAMD_CHECK(yamd_jpeg_probe(mbuf, mlen, &sw, &sh) == 1);
            free(mbuf);
        }
    }
}

static void case_export_failures(void) {
    /* FR-DIA-007 */
    static const char k_valid[] = "st=>start: S\nop=>operation: O\nst->op\n";
    static const char k_blank[] = "   \n\t\n";
    const size_t vlen = strlen(k_valid);
    char sentinel_char = 'x';
    unsigned char sentinel_byte = 0;
    char *sout = &sentinel_char;
    size_t slen = 77;
    unsigned char *uout = &sentinel_byte;
    size_t ulen = 77;

    /* SVG invalid outputs / inputs. */
    YAMD_CHECK_INT(yamd_diagram_export_svg(k_valid, vlen, 1, NULL, NULL, &slen), 0);
    YAMD_CHECK_INT((long long)slen, 0);
    sout = &sentinel_char;
    YAMD_CHECK_INT(yamd_diagram_export_svg(k_valid, vlen, 1, NULL, &sout, NULL), 0);
    YAMD_CHECK(sout == NULL);
    slen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_svg(NULL, 4, 1, NULL, &sout, &slen), 0);
    YAMD_CHECK(sout == NULL);
    YAMD_CHECK_INT((long long)slen, 0);
    slen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_svg("", 0, 1, NULL, &sout, &slen), 0);
    YAMD_CHECK(sout == NULL);
    YAMD_CHECK_INT((long long)slen, 0);
    slen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_svg(k_blank, strlen(k_blank), 1, NULL, &sout,
                                           &slen),
                   0);
    YAMD_CHECK(sout == NULL);
    YAMD_CHECK_INT((long long)slen, 0);

    /* PNG invalid outputs / inputs and scale-driven pixel bounds. */
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_png(k_valid, vlen, 1, 2, NULL, &ulen), 0);
    YAMD_CHECK_INT((long long)ulen, 0);
    uout = &sentinel_byte;
    YAMD_CHECK_INT(yamd_diagram_export_png(k_valid, vlen, 1, 2, &uout, NULL), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT(sentinel_byte, 0); /* never wrote pixels into caller's byte */
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_png(NULL, 3, 1, 2, &uout, &ulen), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_png("", 0, 1, 2, &uout, &ulen), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_png(k_valid, vlen, 1, 100000, &uout, &ulen), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_png(k_blank, strlen(k_blank), 1, 2, &uout,
                                           &ulen),
                   0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);

    /* JPG invalid outputs / inputs and scale-driven pixel bounds. */
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_jpg(k_valid, vlen, 1, 2, 90, NULL, &ulen), 0);
    YAMD_CHECK_INT((long long)ulen, 0);
    uout = &sentinel_byte;
    YAMD_CHECK_INT(yamd_diagram_export_jpg(k_valid, vlen, 1, 2, 90, &uout, NULL), 0);
    YAMD_CHECK(uout == NULL);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_jpg(NULL, 3, 1, 2, 90, &uout, &ulen), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_jpg("", 0, 1, 2, 90, &uout, &ulen), 0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);
    ulen = 77;
    YAMD_CHECK_INT(yamd_diagram_export_jpg(k_valid, vlen, 1, 100000, 90, &uout, &ulen),
                   0);
    YAMD_CHECK(uout == NULL);
    YAMD_CHECK_INT((long long)ulen, 0);

    /* scale <= 0 is not an error: it selects default 2x. */
    uout = NULL;
    ulen = 0;
    YAMD_CHECK_INT(yamd_diagram_export_png(k_valid, vlen, 1, -1, &uout, &ulen), 1);
    YAMD_CHECK(uout != NULL && ulen > 0);
    free(uout);
}

static int node_boxes_disjoint(const yamd_box *root) {
    const yamd_box *a;
    if (!root) return 0;
    for (a = root->first_child; a != NULL; a = a->next) {
        const yamd_box *b;
        if (a->type != YAMD_BOX_DIAGRAM_NODE) continue;
        for (b = a->next; b != NULL; b = b->next) {
            const double eps = 1e-6;
            if (b->type != YAMD_BOX_DIAGRAM_NODE) continue;
            if (a->x + a->w <= b->x + eps || b->x + b->w <= a->x + eps ||
                a->y + a->h <= b->y + eps || b->y + b->h <= a->y + eps) {
                continue;
            }
            return 0;
        }
    }
    return 1;
}

/* Checks shared FR-DIA-004 canvas geometry and returns an owned box tree. */
static yamd_box *layout_sub_checked(const yamd_diag *d, int exp_nodes, int exp_edges) {
    yamd_box *root;
    const yamd_box *c;
    int seen = 0;
    YAMD_CHECK(d != NULL);
    if (!d) return NULL;
    root = yamd_diag_layout(d);
    YAMD_CHECK(root != NULL);
    if (!root) return NULL;
    YAMD_CHECK_INT(root->type, YAMD_BOX_CANVAS);
    YAMD_CHECK(root->w > 0.0 && root->h > 0.0);
    YAMD_CHECK(box_tree_sane(root));
    YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_NODE), exp_nodes);
    YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_EDGE), exp_edges);
    YAMD_CHECK(node_boxes_disjoint(root));
    for (c = root->first_child; c != NULL; c = c->next) {
        if (c->type != YAMD_BOX_DIAGRAM_NODE) continue;
        seen++;
        YAMD_CHECK(c->text != NULL && c->text[0] != '\0');
        if (c->text) YAMD_CHECK(strstr(c->text, "=>") == NULL);
        YAMD_CHECK(c->alt != NULL);
        YAMD_CHECK(c->w > 0.0 && c->h > 0.0);
    }
    YAMD_CHECK_INT(seen, exp_nodes);
    return root;
}

static void check_sub_edge(const yamd_diag *d, int e, int exp_src, int exp_dst,
                           const char *exp_label) {
    int src = -1, dst = -1;
    const char *lbl;
    YAMD_CHECK_INT(yamd_diag_edge_at(d, e, &src, &dst), 1);
    YAMD_CHECK_INT(src, exp_src);
    YAMD_CHECK_INT(dst, exp_dst);
    lbl = yamd_diag_edge_label_at(d, e);
    YAMD_CHECK(lbl != NULL);
    if (lbl && exp_label) YAMD_CHECK_STR(lbl, exp_label);
}

static int count_label_occurrences(const yamd_diag *d, const char *label) {
    int i, n, hits = 0;
    if (!d || !label) return 0;
    n = yamd_diag_node_count(d);
    for (i = 0; i < n; i++) {
        const char *nl = NULL;
        if (yamd_diag_node_at(d, i, NULL, &nl) == 1 && nl != NULL &&
            strcmp(nl, label) == 0) {
            hits++;
        }
    }
    return hits;
}

static void case_pie_fr004(void) {
    /* FR-DIA-004 */
    static const char k_src[] =
        "%% pie sample\n"
        "pie title Pets\n"
        "\"Dogs\" : 386\n"
        "Cats : 85\n"
        "\"Birds\" : 24.5\n"
        "Negative : -3\n"
        "NotANumber : abc\n"
        "Infinite : inf\n";
    int hints[2] = {0, 2};
    size_t hi;

    for (hi = 0; hi < 2; hi++) {
        yamd_diag *d = yamd_diag_parse(k_src, strlen(k_src), hints[hi]);
        char *dump;
        char *svg = NULL;
        size_t svg_len = 0;
        yamd_box *root;
        const yamd_box *b0, *b1;
        const char *title;

        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_PIE);
        YAMD_CHECK_INT(yamd_diag_hint(d), YAMD_DIAG_PIE);
        YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_PIE);
        YAMD_CHECK_INT(yamd_diag_is_flowchart_js(d), 0);
        YAMD_CHECK_INT(yamd_diag_node_count(d), 3);
        YAMD_CHECK_INT(yamd_diag_edge_count(d), 0);
        title = yamd_diag_title(d);
        YAMD_CHECK(title != NULL);
        if (title) YAMD_CHECK_STR(title, "Pets");

        YAMD_CHECK(node_label_is(d, "item0", "Dogs"));
        YAMD_CHECK(node_label_is(d, "item1", "Cats"));
        YAMD_CHECK(node_label_is(d, "item2", "Birds"));
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, 0), 386.0, 1e-9);
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, 1), 85.0, 1e-9);
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, 2), 24.5, 1e-9);
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, 3), 0.0, 1e-9);
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, -1), 0.0, 1e-9);
        YAMD_CHECK_NEAR(yamd_diag_node_value_at(NULL, 0), 0.0, 1e-9);

        root = layout_sub_checked(d, 3, 0);
        b0 = find_node_box(root, "item0");
        b1 = find_node_box(root, "item1");
        YAMD_CHECK(b0 != NULL && b1 != NULL);
        if (b0 && b0->text) YAMD_CHECK_STR(b0->text, "Dogs (386)");
        if (b1 && b1->text) YAMD_CHECK_STR(b1->text, "Cats (85)");
        yamd_box_free(root);

        dump = yamd_diag_dump(d);
        YAMD_CHECK(dump != NULL);
        if (dump) {
            YAMD_CHECK(strstr(dump, "diagram=pie") != NULL);
            YAMD_CHECK(strstr(dump, "title \"Pets\"") != NULL);
            YAMD_CHECK(strstr(dump, "\"Dogs\"") != NULL);
            YAMD_CHECK(strstr(dump, "value=386") != NULL);
            YAMD_CHECK(strstr(dump, "Cats") != NULL);
            YAMD_CHECK(strstr(dump, "NotANumber") == NULL);
            free(dump);
        }

        YAMD_CHECK_INT(yamd_diagram_export_svg(k_src, strlen(k_src), hints[hi], NULL,
                                               &svg, &svg_len),
                       1);
        YAMD_CHECK(svg_is_complete(svg, svg_len));
        if (svg) {
            YAMD_CHECK(strstr(svg, "Dogs") != NULL);
            YAMD_CHECK(strstr(svg, "Cats") != NULL);
            YAMD_CHECK(strstr(svg, "386") != NULL);
            free(svg);
        }
        yamd_diag_free(d);
    }

    {
        static const char k_directives[] =
            "%%{init: {\"theme\":\"base\"}}%%\r\n"
            "accTitle: pie-a11y\r\n"
            "accDescr: pie-desc\r\n"
            "# hash comment\r\n"
            "pie\r\n"
            "title 占比\r\n"
            "\"Alpha\" : 10\r\n"
            "Beta : 0\r\n";
        yamd_diag *d = yamd_diag_parse(k_directives, strlen(k_directives), 0);
        const char *title;
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_PIE);
            YAMD_CHECK_INT(yamd_diag_node_count(d), 2);
            title = yamd_diag_title(d);
            YAMD_CHECK(title != NULL);
            if (title) YAMD_CHECK_STR(title, "占比");
            YAMD_CHECK(node_label_is(d, "item0", "Alpha"));
            YAMD_CHECK(node_label_is(d, "item1", "Beta"));
            YAMD_CHECK_NEAR(yamd_diag_node_value_at(d, 1), 0.0, 1e-9);
            yamd_diag_free(d);
        }
    }
}

static void case_class_fr004(void) {
    /* FR-DIA-004 */
    static const char k_src[] =
        "classDiagram\n"
        "direction LR\n"
        "class Animal {\n"
        "  +String name\n"
        "  +void eat()\n"
        "}\n"
        "class Dog\n"
        "class Owner { +int age }\n"
        "class Toy\n"
        "Animal <|-- Dog : inherits\n"
        "Owner *-- Dog : owns\n"
        "Owner o-- Toy : has\n"
        "Dog --> Toy\n"
        "Dog ..> Toy : uses\n"
        "Dog ..|> Animal : implements\n";
    yamd_diag *d = yamd_diag_parse(k_src, strlen(k_src), 0);
    yamd_box *root;
    const yamd_box *bd;
    char *dump;
    int src = -77, dst = -88;
    const char *id = NULL;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_CLASS);
    YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_CLASS);
    YAMD_CHECK_INT(yamd_diag_node_count(d), 4);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 6);

    YAMD_CHECK(node_label_is(d, "Animal", "Animal"));
    YAMD_CHECK(node_label_is(d, "Dog", "Dog"));
    YAMD_CHECK(node_label_is(d, "Owner", "Owner"));
    YAMD_CHECK(node_label_is(d, "Toy", "Toy"));
    YAMD_CHECK_INT(find_node_index(d, "string"), -1);
    YAMD_CHECK_INT(find_node_index(d, "void"), -1);
    YAMD_CHECK_INT(find_node_index(d, "name"), -1);
    YAMD_CHECK_INT(find_node_index(d, "eat()"), -1);
    YAMD_CHECK_INT(yamd_diag_node_at(d, 0, &id, NULL), 1);
    if (id) YAMD_CHECK_STR(id, "Animal");
    YAMD_CHECK_INT(yamd_diag_node_at(d, 1, &id, NULL), 1);
    if (id) YAMD_CHECK_STR(id, "Dog");
    YAMD_CHECK_INT(yamd_diag_node_at(d, 2, &id, NULL), 1);
    if (id) YAMD_CHECK_STR(id, "Owner");
    YAMD_CHECK_INT(yamd_diag_node_at(d, 3, &id, NULL), 1);
    if (id) YAMD_CHECK_STR(id, "Toy");

    check_sub_edge(d, 0, 0, 1, "inherits");
    check_sub_edge(d, 1, 2, 1, "owns");
    check_sub_edge(d, 2, 2, 3, "has");
    check_sub_edge(d, 3, 1, 3, "");
    check_sub_edge(d, 4, 1, 3, "uses");
    check_sub_edge(d, 5, 1, 0, "implements");

    YAMD_CHECK_INT(yamd_diag_edge_at(d, 6, &src, &dst), 0);
    YAMD_CHECK_INT(src, -77);
    YAMD_CHECK_INT(dst, -88);
    YAMD_CHECK_INT(yamd_diag_edge_at(d, -1, &src, &dst), 0);
    YAMD_CHECK_INT(src, -77);

    root = layout_sub_checked(d, 4, 6);
    bd = find_node_box(root, "Dog");
    YAMD_CHECK(bd != NULL);
    if (bd && bd->text) YAMD_CHECK_STR(bd->text, "Dog");
    YAMD_CHECK(has_edge_box_label(root, "owns"));
    YAMD_CHECK(has_edge_box_label(root, "implements"));
    yamd_box_free(root);

    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "diagram=class") != NULL);
        YAMD_CHECK(strstr(dump, "\"inherits\"") != NULL);
        YAMD_CHECK(strstr(dump, "Animal") != NULL);
        YAMD_CHECK(strstr(dump, "+String") == NULL);
        free(dump);
    }
    yamd_diag_free(d);
}

static void case_state_fr004(void) {
    /* FR-DIA-004 */
    static const char k_v2[] =
        "stateDiagram-v2\n"
        "[*] --> Idle\n"
        "state \"Running State\" as Running\n"
        "state Paused\n"
        "Idle --> Running : start\n"
        "Running --> Paused : pause\n"
        "Paused --> [*]\n"
        "state Active {\n"
        "  [*] --> Inner\n"
        "  Inner --> [*]\n"
        "}\n";
    static const char k_v1[] =
        "stateDiagram\n"
        "state \"S0 Label\" as s0\n"
        "s0 --> s1 : go\n"
        "state s1\n"
        "s1 --> [*]\n";
    yamd_diag *d = yamd_diag_parse(k_v2, strlen(k_v2), 0);
    yamd_box *root;
    const yamd_box *br;
    char *dump;
    char *svg = NULL;
    size_t svg_len = 0;
    int e, nc;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_STATE);
    YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_STATE);
    nc = yamd_diag_node_count(d);
    YAMD_CHECK_INT(nc, 7);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 6);

    YAMD_CHECK(node_label_is(d, "[*]_start", "[*]"));
    YAMD_CHECK(node_label_is(d, "Idle", "Idle"));
    YAMD_CHECK(node_label_is(d, "Running", "Running State"));
    YAMD_CHECK(node_label_is(d, "Paused", "Paused"));
    YAMD_CHECK(node_label_is(d, "[*]_end", "[*]"));
    YAMD_CHECK(node_label_is(d, "Active", "Active"));
    YAMD_CHECK(node_label_is(d, "Inner", "Inner"));

    check_sub_edge(d, 0, 0, 1, "");
    check_sub_edge(d, 1, 1, 2, "start");
    check_sub_edge(d, 2, 2, 3, "pause");
    check_sub_edge(d, 3, 3, 4, "");
    check_sub_edge(d, 4, 0, 6, "");
    check_sub_edge(d, 5, 6, 4, "");
    for (e = 0; e < yamd_diag_edge_count(d); e++) {
        int src = -1, dst = -1;
        YAMD_CHECK_INT(yamd_diag_edge_at(d, e, &src, &dst), 1);
        YAMD_CHECK(src >= 0 && src < nc && dst >= 0 && dst < nc);
    }
    YAMD_CHECK(has_edge(d, "[*]_start", "Idle", NULL));
    YAMD_CHECK(has_edge(d, "Idle", "Running", "start"));
    YAMD_CHECK(has_edge(d, "Paused", "[*]_end", NULL));

    root = layout_sub_checked(d, 7, 6);
    br = find_node_box(root, "Running");
    YAMD_CHECK(br != NULL);
    if (br && br->text) {
        YAMD_CHECK_STR(br->text, "Running State");
        YAMD_CHECK(strstr(br->text, "-->") == NULL);
    }
    yamd_box_free(root);

    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "diagram=state") != NULL);
        YAMD_CHECK(strstr(dump, "Running State") != NULL);
        YAMD_CHECK(strstr(dump, "\"start\"") != NULL);
        free(dump);
    }

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_v2, strlen(k_v2), 0, NULL, &svg, &svg_len), 1);
    YAMD_CHECK(svg_is_complete(svg, svg_len));
    if (svg) {
        YAMD_CHECK(strstr(svg, "Running State") != NULL);
        YAMD_CHECK(strstr(svg, "start") != NULL);
        free(svg);
    }
    yamd_diag_free(d);

    {
        yamd_diag *dv1 = yamd_diag_parse(k_v1, strlen(k_v1), 0);
        yamd_box *box1;
        YAMD_CHECK(dv1 != NULL);
        if (!dv1) return;
        YAMD_CHECK_INT(yamd_diag_get_kind(dv1), YAMD_DIAG_STATE);
        YAMD_CHECK_INT(yamd_diag_sub_kind(dv1), YAMD_DIAG_SUB_STATE);
        YAMD_CHECK_INT(yamd_diag_node_count(dv1), 3);
        YAMD_CHECK_INT(yamd_diag_edge_count(dv1), 2);
        YAMD_CHECK(node_label_is(dv1, "s0", "S0 Label"));
        YAMD_CHECK(node_label_is(dv1, "s1", "s1"));
        YAMD_CHECK(has_edge(dv1, "s0", "s1", "go"));
        YAMD_CHECK(has_edge(dv1, "s1", "[*]_end", ""));
        box1 = layout_sub_checked(dv1, 3, 2);
        yamd_box_free(box1);
        yamd_diag_free(dv1);
    }
}

static void case_gantt_fr004(void) {
    /* FR-DIA-004 */
    static const char k_src[] =
        "gantt\n"
        "title Project Plan\n"
        "dateFormat YYYY-MM-DD\n"
        "section Phase A\n"
        "Design : d1, 2026-01-01, 3d\n"
        "Build : t1, after d1, 5d\n"
        "Test : t2, after t1, 2d\n"
        "section Phase B\n"
        "Ship : 2026-02-01, 1d\n"
        "BadAfter : x, after missing_id, 2d\n"
        "NoDep : after also_missing, 1d\n";
    yamd_diag *d = yamd_diag_parse(k_src, strlen(k_src), 0);
    yamd_box *root;
    const yamd_box *b_design;
    const char *title;
    char *dump;
    char *svg = NULL;
    size_t svg_len = 0;
    int d1, t1, t2, e, nc;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_GANTT);
    YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_GANTT);
    nc = yamd_diag_node_count(d);
    YAMD_CHECK_INT(nc, 6);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 2);
    title = yamd_diag_title(d);
    YAMD_CHECK(title != NULL);
    if (title) YAMD_CHECK_STR(title, "Project Plan");

    d1 = find_node_index(d, "d1");
    t1 = find_node_index(d, "t1");
    t2 = find_node_index(d, "t2");
    YAMD_CHECK(d1 >= 0 && t1 >= 0 && t2 >= 0);
    YAMD_CHECK(node_label_is(d, "d1", "Design"));
    YAMD_CHECK(node_label_is(d, "t1", "Build"));
    YAMD_CHECK(node_label_is(d, "t2", "Test"));
    YAMD_CHECK(node_label_is(d, "x", "BadAfter"));
    YAMD_CHECK_INT(count_label_occurrences(d, "Ship"), 1);
    YAMD_CHECK_INT(count_label_occurrences(d, "NoDep"), 1);
    YAMD_CHECK_INT(count_label_occurrences(d, "Phase A"), 0);
    YAMD_CHECK_INT(count_label_occurrences(d, "Phase B"), 0);

    YAMD_CHECK(d1 >= 0 && d1 < nc && t1 >= 0 && t1 < nc && t2 >= 0 && t2 < nc);
    check_sub_edge(d, 0, d1, t1, "");
    check_sub_edge(d, 1, t1, t2, "");
    for (e = 0; e < yamd_diag_edge_count(d); e++) {
        int src = -1, dst = -1;
        YAMD_CHECK_INT(yamd_diag_edge_at(d, e, &src, &dst), 1);
        YAMD_CHECK(src >= 0 && src < nc && dst >= 0 && dst < nc);
    }

    root = layout_sub_checked(d, 6, 2);
    b_design = find_node_box(root, "d1");
    YAMD_CHECK(b_design != NULL);
    if (b_design && b_design->text) YAMD_CHECK_STR(b_design->text, "Design");
    yamd_box_free(root);

    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "diagram=gantt") != NULL);
        YAMD_CHECK(strstr(dump, "\"Design\"") != NULL);
        YAMD_CHECK(strstr(dump, "missing_id") == NULL);
        free(dump);
    }

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_src, strlen(k_src), 0, NULL, &svg, &svg_len), 1);
    YAMD_CHECK(svg_is_complete(svg, svg_len));
    if (svg) {
        YAMD_CHECK(strstr(svg, "Build") != NULL);
        YAMD_CHECK(strstr(svg, "Design") != NULL);
        free(svg);
    }
    yamd_diag_free(d);
}

static void case_er_fr004(void) {
    /* FR-DIA-004 */
    static const char k_src[] =
        "erDiagram\n"
        "CUSTOMER {\n"
        "  string name\n"
        "  int age\n"
        "}\n"
        "ORDER {\n"
        "  int id\n"
        "}\n"
        "CUSTOMER ||--o{ ORDER : places\n"
        "ORDER ||--|{ PRODUCT : \"contains items\"\n"
        "PRODUCT }o--o{ CUSTOMER : \"n:m\"\n"
        "CUSTOMER {\n"
        "  string email\n"
        "}\n"
        "WAREHOUSE\n";
    yamd_diag *d = yamd_diag_parse(k_src, strlen(k_src), 0);
    yamd_box *root;
    char *dump;
    char *svg = NULL;
    size_t svg_len = 0;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_ER);
    YAMD_CHECK_INT(yamd_diag_sub_kind(d), YAMD_DIAG_SUB_ER);
    YAMD_CHECK_INT(yamd_diag_node_count(d), 4);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 3);

    YAMD_CHECK(node_label_is(d, "CUSTOMER", "CUSTOMER"));
    YAMD_CHECK(node_label_is(d, "ORDER", "ORDER"));
    YAMD_CHECK(node_label_is(d, "PRODUCT", "PRODUCT"));
    YAMD_CHECK(node_label_is(d, "WAREHOUSE", "WAREHOUSE"));
    YAMD_CHECK_INT(count_label_occurrences(d, "CUSTOMER"), 1);
    YAMD_CHECK_INT(find_node_index(d, "string"), -1);
    YAMD_CHECK_INT(find_node_index(d, "int"), -1);
    YAMD_CHECK_INT(find_node_index(d, "name"), -1);

    check_sub_edge(d, 0, 0, 1, "places");
    check_sub_edge(d, 1, 1, 2, "contains items");
    check_sub_edge(d, 2, 2, 0, "n:m");
    YAMD_CHECK(has_edge(d, "CUSTOMER", "ORDER", "places"));
    YAMD_CHECK(has_edge(d, "PRODUCT", "CUSTOMER", "n:m"));

    root = layout_sub_checked(d, 4, 3);
    YAMD_CHECK(find_node_box(root, "ORDER") != NULL);
    YAMD_CHECK(has_edge_box_label(root, "places"));
    YAMD_CHECK(has_edge_box_label(root, "contains items"));
    yamd_box_free(root);

    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    if (dump) {
        YAMD_CHECK(strstr(dump, "diagram=er") != NULL);
        YAMD_CHECK(strstr(dump, "\"places\"") != NULL);
        YAMD_CHECK(strstr(dump, "\"contains items\"") != NULL);
        YAMD_CHECK(strstr(dump, "string name") == NULL);
        free(dump);
    }

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_src, strlen(k_src), 0, NULL, &svg, &svg_len), 1);
    YAMD_CHECK(svg_is_complete(svg, svg_len));
    if (svg) {
        YAMD_CHECK(strstr(svg, "CUSTOMER") != NULL);
        YAMD_CHECK(strstr(svg, "places") != NULL);
        free(svg);
    }
    yamd_diag_free(d);
}

static void case_diag004_hints_regression(void) {
    /* FR-DIA-004 */
    static const struct {
        const char *src;
        yamd_diag_kind kind;
        yamd_diag_subtype sub;
        const char *tag;
    } k_cases_new[] = {
        { "%% pre\naccDescr: d\npie\n\"A\" : 1\n\"B\" : 2\n",
          YAMD_DIAG_PIE, YAMD_DIAG_SUB_PIE, "diagram=pie" },
        { "classDiagram\nFoo --> Bar\n",
          YAMD_DIAG_CLASS, YAMD_DIAG_SUB_CLASS, "diagram=class" },
        { "stateDiagram-v2\ns0 --> s1\n",
          YAMD_DIAG_STATE, YAMD_DIAG_SUB_STATE, "diagram=state" },
        { "stateDiagram\ns0 --> s1\n",
          YAMD_DIAG_STATE, YAMD_DIAG_SUB_STATE, "diagram=state" },
        { "gantt\nt1 : Task One, 2026-01-01, 1d\n",
          YAMD_DIAG_GANTT, YAMD_DIAG_SUB_GANTT, "diagram=gantt" },
        { "erDiagram\nE1 ||--o{ E2 : rel\n",
          YAMD_DIAG_ER, YAMD_DIAG_SUB_ER, "diagram=er" }
    };
    static const struct {
        const char *src;
        yamd_diag_subtype sub;
    } k_upper[] = {
        { "PIE\n\"X\" : 1\n", YAMD_DIAG_SUB_PIE },
        { "CLASSDIAGRAM\nU --> V\n", YAMD_DIAG_SUB_CLASS },
        { "STATEDIAGRAM-V2\nu --> v\n", YAMD_DIAG_SUB_STATE },
        { "STATEDIAGRAM\nu --> v\n", YAMD_DIAG_SUB_STATE },
        { "GANTT\nu : Task, 2026-01-01, 1d\n", YAMD_DIAG_SUB_GANTT },
        { "ERDIAGRAM\nU ||--|| V : r\n", YAMD_DIAG_SUB_ER }
    };
    /* layout.c lay_diagram_hint: ```mermaid passes 0 (md_html.c also passes 0),
     * ```sequence passes 2, ```flow passes 1. */
    const int hints[] = {0, 2}; /* 0 = auto / mermaid block; 2 = keyword priority */
    size_t ti, hi;

    for (ti = 0; ti < sizeof k_cases_new / sizeof k_cases_new[0]; ti++) {
        for (hi = 0; hi < sizeof hints / sizeof hints[0]; hi++) {
            const char *src = k_cases_new[ti].src;
            yamd_diag *d = yamd_diag_parse(src, strlen(src), hints[hi]);
            yamd_box *root;
            char *dump;
            int nc, ec;
            YAMD_CHECK(d != NULL);
            if (!d) continue;
            YAMD_CHECK_INT(yamd_diag_get_kind(d), k_cases_new[ti].kind);
            YAMD_CHECK_INT(yamd_diag_hint(d), k_cases_new[ti].kind);
            YAMD_CHECK_INT(yamd_diag_sub_kind(d), k_cases_new[ti].sub);
            nc = yamd_diag_node_count(d);
            ec = yamd_diag_edge_count(d);
            YAMD_CHECK(nc > 0);
            root = yamd_diag_layout(d);
            YAMD_CHECK(root != NULL);
            if (root) {
                YAMD_CHECK_INT(root->type, YAMD_BOX_CANVAS);
                YAMD_CHECK(root->w > 0.0 && root->h > 0.0 && box_tree_sane(root));
                YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_NODE), nc);
                YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_EDGE), ec);
                YAMD_CHECK(node_boxes_disjoint(root));
            }
            yamd_box_free(root);
            dump = yamd_diag_dump(d);
            YAMD_CHECK(dump != NULL);
            if (dump) {
                YAMD_CHECK(strstr(dump, k_cases_new[ti].tag) != NULL);
                free(dump);
            }
            yamd_diag_free(d);
        }
    }

    for (ti = 0; ti < sizeof k_upper / sizeof k_upper[0]; ti++) {
        const char *src = k_upper[ti].src;
        yamd_diag *d = yamd_diag_parse(src, strlen(src), 0);
        YAMD_CHECK(d != NULL);
        if (!d) continue;
        YAMD_CHECK_INT(yamd_diag_sub_kind(d), k_upper[ti].sub);
        yamd_diag_free(d);
    }

    /* Mermaid `graph TD` under hint 0 and hint 1 is unchanged. */
    {
        static const char k_td[] = "graph TD\nA-->B\n";
        int fhint;
        for (fhint = 0; fhint <= 1; fhint++) {
            yamd_diag *fd = yamd_diag_parse(k_td, strlen(k_td), fhint);
            yamd_box *fb;
            char *fdump;
            YAMD_CHECK(fd != NULL);
            if (!fd) continue;
            YAMD_CHECK_INT(yamd_diag_get_kind(fd), YAMD_DIAG_FLOW);
            YAMD_CHECK_INT(yamd_diag_hint(fd), YAMD_DIAG_FLOW);
            YAMD_CHECK_INT(yamd_diag_sub_kind(fd), YAMD_DIAG_SUB_NONE);
            YAMD_CHECK_INT(yamd_diag_is_flowchart_js(fd), 0);
            YAMD_CHECK_INT(yamd_diag_node_count(fd), 2);
            YAMD_CHECK_INT(yamd_diag_edge_count(fd), 1);
            YAMD_CHECK(node_label_is(fd, "A", ""));
            fb = yamd_diag_layout(fd);
            YAMD_CHECK(fb != NULL);
            if (fb) {
                YAMD_CHECK_NEAR(fb->w, 120.0, 1e-6);
                YAMD_CHECK_NEAR(fb->h, 146.0, 1e-6);
                YAMD_CHECK_INT(count_box_type(fb, YAMD_BOX_DIAGRAM_NODE), 2);
                YAMD_CHECK_INT(count_box_type(fb, YAMD_BOX_DIAGRAM_EDGE), 1);
            }
            yamd_box_free(fb);
            fdump = yamd_diag_dump(fd);
            YAMD_CHECK(fdump != NULL);
            if (fdump) {
                YAMD_CHECK(strstr(fdump, "flow TD") != NULL);
                YAMD_CHECK(strstr(fdump, "diagram=") == NULL);
                free(fdump);
            }
            yamd_diag_free(fd);
        }
    }

    /* hint=1 flowchart.js and hint=2 `sequence` block bodies are unchanged. */
    {
        static const char k_fjs[] = "st=>start: Go\nop=>operation: Do\nst->op\n";
        static const char k_seq_body[] = "Alice->>Bob: hi\nBob->>Alice: yo\n";
        static const char k_mmd_seq[] =
            "sequenceDiagram\nparticipant A\nparticipant B\nA->>B: hi\n";
        yamd_diag *fj = yamd_diag_parse(k_fjs, strlen(k_fjs), 1);
        yamd_diag *sq = yamd_diag_parse(k_seq_body, strlen(k_seq_body), 2);
        yamd_diag *ms = yamd_diag_parse(k_mmd_seq, strlen(k_mmd_seq), 0);
        yamd_box *sqb = sq ? yamd_diag_layout(sq) : NULL;
        yamd_box *msb = ms ? yamd_diag_layout(ms) : NULL;

        YAMD_CHECK(fj != NULL);
        if (fj) {
            YAMD_CHECK_INT(yamd_diag_get_kind(fj), YAMD_DIAG_FLOW);
            YAMD_CHECK_INT(yamd_diag_hint(fj), YAMD_DIAG_FLOW);
            YAMD_CHECK_INT(yamd_diag_is_flowchart_js(fj), 1);
            YAMD_CHECK_INT(yamd_diag_node_count(fj), 2);
            YAMD_CHECK_INT(yamd_diag_edge_count(fj), 1);
            yamd_diag_free(fj);
        }
        YAMD_CHECK(sq != NULL);
        if (sq) {
            YAMD_CHECK_INT(yamd_diag_get_kind(sq), YAMD_DIAG_SEQUENCE);
            YAMD_CHECK_INT(yamd_diag_hint(sq), YAMD_DIAG_SEQUENCE);
            YAMD_CHECK_INT(yamd_diag_sub_kind(sq), YAMD_DIAG_SUB_NONE);
            YAMD_CHECK_INT(yamd_diag_node_count(sq), 0);
            YAMD_CHECK_INT(yamd_diag_edge_count(sq), 0);
        }
        YAMD_CHECK(sqb != NULL);
        if (sqb) {
            YAMD_CHECK_INT(count_box_type(sqb, YAMD_BOX_DIAGRAM_ACTOR), 2);
            YAMD_CHECK_INT(count_box_type(sqb, YAMD_BOX_DIAGRAM_MESSAGE), 2);
        }
        YAMD_CHECK(ms != NULL);
        if (ms) {
            YAMD_CHECK_INT(yamd_diag_get_kind(ms), YAMD_DIAG_SEQUENCE);
            YAMD_CHECK_INT(yamd_diag_sub_kind(ms), YAMD_DIAG_SUB_NONE);
        }
        YAMD_CHECK(msb != NULL);
        if (msb) {
            YAMD_CHECK_INT(count_box_type(msb, YAMD_BOX_DIAGRAM_ACTOR), 2);
            YAMD_CHECK_INT(count_box_type(msb, YAMD_BOX_DIAGRAM_MESSAGE), 1);
        }
        yamd_box_free(sqb);
        yamd_box_free(msb);
        yamd_diag_free(sq);
        yamd_diag_free(ms);
    }

    YAMD_CHECK(yamd_diag_parse(NULL, 5, 0) == NULL);
    YAMD_CHECK_INT(yamd_diag_sub_kind(NULL), YAMD_DIAG_SUB_NONE);
    YAMD_CHECK(yamd_diag_title(NULL) == NULL);
    YAMD_CHECK_INT(yamd_diag_hint(NULL), YAMD_DIAG_FLOW);
    yamd_diag_free(NULL);
}

static int flow_node_boxes_disjoint(const yamd_box *root) {
    const yamd_box *a, *b;
    if (!root) return 0;
    for (a = root->first_child; a != NULL; a = a->next) {
        if (a->type != YAMD_BOX_DIAGRAM_NODE) continue;
        for (b = a->next; b != NULL; b = b->next) {
            if (b->type != YAMD_BOX_DIAGRAM_NODE) continue;
            if (a->x < b->x + b->w && a->x + a->w > b->x &&
                a->y < b->y + b->h && a->y + a->h > b->y) {
                return 0;
            }
        }
    }
    return 1;
}

static const yamd_box *find_group_box(const yamd_box *root, const char *sub_id) {
    const yamd_box *c;
    if (!root || !sub_id) return NULL;
    for (c = root->first_child; c != NULL; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_GROUP && c->alt != NULL &&
            strcmp(c->alt, sub_id) == 0) {
            return c;
        }
    }
    return NULL;
}

static const char k_mermaid_complex_source[] =
    "flowchart TB\n"
    "    subgraph SRC[\"事件来源（外部世界）\"]\n"
    "        U[\"用户（IM / App / Web）\"]\n"
    "        WH[\"Webhook（GitHub / 邮件 / 日历）\"]\n"
    "        BG[\"后台任务完成回调\"]\n"
    "    end\n"
    "    subgraph START[\"What starts a run（触发层）\"]\n"
    "        H[\"Inbox Handler<br/>（轻量 HTTP/渠道接入端点，快速 ACK）\"]\n"
    "        SCH[\"Scheduler<br/>（轮询 Timers 表）\"]\n"
    "        TIM[(\"Timers 表<br/>follow-up / schedule\")]\n"
    "        INB[(\"Event Inbox 表<br/>pending / processing / done\")]\n"
    "    end\n"
    "    subgraph CORE[\"What a run works with（执行层）\"]\n"
    "        W[\"Worker（单活 + 租约）<br/>AgentRuntimeBridge：批处理预占 / 对账 / 审批代执行\"]\n"
    "        RUN[\"Run（Pi Durable Generation Loop）<br/>会话转录持久化于 pi_entries\"]\n"
    "        MEM[(\"Memory Store<br/>instructions.md / index.md<br/>reported.md / notes/ / progress/\")]\n"
    "        PERM{\"Permission Gate<br/>策略规则 → Auto Classifier<br/>→ Deferred Tool Call\"}\n"
    "        VAULT[\"Credential Proxy（Egress Proxy）<br/>沙箱外注入真实 Token/密码\"]\n"
    "        SBOX[\"Tool Sandbox<br/>Shell / Browser / MCP Tools\"]\n"
    "    end\n"
    "    subgraph LEAVE[\"What leaves a run（输出层）\"]\n"
    "        OUT[(\"Outbox 表<br/>pending / sent / suppressed\")]\n"
    "        DISP[\"Dispatcher（后台投递服务）<br/>节流 / 合并 / 渠道路由 / 免打扰\"]\n"
    "        UI[\"用户界面 / IM 交互卡片<br/>（含审批按钮）\"]\n"
    "    end\n"
    "    subgraph DREAM[\"离线记忆整理（可选低峰任务）\"]\n"
    "        DRM[\"Dreaming Job<br/>回顾历史 Session → 去旧/归纳/合并 notes\"]\n"
    "    end\n"
    "    U & WH & BG --> H\n"
    "    H -->|\"1. 追加事件（去重键）\"| INB\n"
    "    H -.->|\"2. 唤醒信号（仅提示，非事实来源）\"| W\n"
    "    RUN -->|\"设置定时器\"| TIM\n"
    "    TIM --> SCH\n"
    "    SCH -->|\"3. 到期扫描→推进 next_due/标记 done<br/>4. 写入 Inbox\"| INB\n"
    "    INB -->|\"5. 拉取 pending 事件\"| W\n"
    "    W -->|\"6. 开启新 Session 或恢复已有 Session\"| RUN\n"
    "    RUN <-->|\"启动加载 / Run 中写入 / 按需读取\"| MEM\n"
    "    RUN --> PERM\n"
    "    PERM -->|\"允许\"| SBOX\n"
    "    PERM -->|\"挂起审批：写审批单+占位结果并结束 Run\"| OUT\n"
    "    SBOX -.->|\"不带凭据的出站请求\"| VAULT\n"
    "    VAULT -->|\"注入凭据后转发\"| SRC\n"
    "    RUN -->|\"三种结局之一：发消息 / 无话可说 / 请求审批\"| OUT\n"
    "    OUT --> DISP --> UI\n"
    "    UI -->|\"用户的回复/审批决定，作为新事件回到 Inbox\"| H\n"
    "    MEM & RUN -.->|\"定期回顾\"| DRM --> MEM\n";

static void case_mermaid_subgraph_amp_cycles(void) {
    /* Complex subgraph + `&` multi-endpoint + `<-->` / `-.->` + cycle graph that
     * previously exploded layer relaxation to >130 layers (canvas height
     * ~13196px), dropped `&` branches, mangled `[("...")]` / quoted labels and
     * invented a bogus node for the `SRC` subgraph target. */
    yamd_diag *d;
    yamd_box *root;
    char *svg = NULL, *dump = NULL;
    size_t svg_len = 0;
    unsigned char *png = NULL;
    size_t png_len = 0;
    yamd_png_info info;
    int i, dashed_edges = 0, bidir_edges = 0, review_edges = 0;

    d = yamd_diag_parse(k_mermaid_complex_source, strlen(k_mermaid_complex_source), 0);
    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK_INT(yamd_diag_get_kind(d), YAMD_DIAG_FLOW);
    YAMD_CHECK_INT(yamd_diag_node_count(d), 17);
    YAMD_CHECK_INT(yamd_diag_edge_count(d), 23);
    YAMD_CHECK_INT(find_node_index(d, "SRC"), -1);
    YAMD_CHECK_INT(find_node_index(d, "DREAM"), -1);

    for (i = 0; i < yamd_diag_node_count(d); i++) {
        const char *label = NULL;
        YAMD_CHECK_INT(yamd_diag_node_at(d, i, NULL, &label), 1);
        YAMD_CHECK(label != NULL);
        if (!label) continue;
        YAMD_CHECK(label[0] != '"');
        YAMD_CHECK(strstr(label, "<br") == NULL);
        YAMD_CHECK(strstr(label, "<b>") == NULL);
    }
    for (i = 0; i < yamd_diag_edge_count(d); i++) {
        const char *el = yamd_diag_edge_label_at(d, i);
        if (el && strcmp(el, "定期回顾") == 0) review_edges++;
    }
    YAMD_CHECK_INT(review_edges, 2);

    {
        int h_idx = find_node_index(d, "H");
        const char *hl = NULL;
        YAMD_CHECK(h_idx >= 0);
        yamd_diag_node_at(d, h_idx, NULL, &hl);
        YAMD_CHECK(hl != NULL && strcmp(hl, "Inbox Handler\n（轻量 HTTP/渠道接入端点，快速 ACK）") == 0);
    }
    YAMD_CHECK_INT(yamd_diag_node_shape_at(d, find_node_index(d, "TIM")),
                   YAMD_DIAG_SHAPE_CYLINDER);
    YAMD_CHECK_INT(yamd_diag_node_shape_at(d, find_node_index(d, "MEM")),
                   YAMD_DIAG_SHAPE_CYLINDER);
    YAMD_CHECK_INT(yamd_diag_node_shape_at(d, find_node_index(d, "PERM")),
                   YAMD_DIAG_SHAPE_DIAMOND);

    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    /* dump escapes embedded newlines as literal backslash-n on one line */
    YAMD_CHECK(dump != NULL && strstr(dump, "node H \"Inbox Handler\\n") != NULL);
    free(dump);

    root = yamd_diag_layout(d);
    YAMD_CHECK(root != NULL);
    if (root) {
        const yamd_box *c, *src_grp;
        YAMD_CHECK_INT(box_tree_sane(root), 1);
        YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_NODE), 17);
        YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_GROUP), 5);
        YAMD_CHECK_INT(count_box_type(root, YAMD_BOX_DIAGRAM_EDGE), 23);
        YAMD_CHECK(find_node_box(root, "SRC") == NULL);
        src_grp = find_group_box(root, "SRC");
        YAMD_CHECK(src_grp != NULL);
        if (src_grp) {
            YAMD_CHECK(src_grp->text != NULL && strstr(src_grp->text, "事件来源") != NULL);
            YAMD_CHECK(src_grp->w > 100.0 && src_grp->h > 60.0);
        }
        YAMD_CHECK(find_group_box(root, "CORE") != NULL);
        YAMD_CHECK(find_group_box(root, "DREAM") != NULL);
        if (find_node_box(root, "PERM")) {
            YAMD_CHECK_INT(find_node_box(root, "PERM")->shape, YAMD_DIAG_SHAPE_DIAMOND);
        }
        if (find_node_box(root, "TIM")) {
            YAMD_CHECK_INT(find_node_box(root, "TIM")->shape, YAMD_DIAG_SHAPE_CYLINDER);
        }
        for (c = root->first_child; c != NULL; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            if (c->style & YAMD_DIAG_EDGE_DASHED) dashed_edges++;
            if (c->style & YAMD_DIAG_EDGE_BIDIR) bidir_edges++;
            YAMD_CHECK(c->text == NULL || strstr(c->text, "<br") == NULL);
        }
        /* H->W, SBOX->VAULT, MEM->DRM, RUN->DRM = 4 dashed edges */
        YAMD_CHECK_INT(dashed_edges, 4);
        YAMD_CHECK_INT(bidir_edges, 1); /* RUN <-> MEM */
        YAMD_CHECK(flow_node_boxes_disjoint(root));
        /* Cyclic graph must stay compact instead of unbounded layer relaxation. */
        YAMD_CHECK(root->h > 500.0 && root->h < 3000.0);
        YAMD_CHECK(root->w > 300.0 && root->w < 1500.0);
    }
    yamd_box_free(root);

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_mermaid_complex_source, strlen(k_mermaid_complex_source), 0, NULL, &svg, &svg_len), 1);
    if (svg) {
        YAMD_CHECK(strstr(svg, "事件来源") != NULL);
        YAMD_CHECK(strstr(svg, "Inbox Handler") != NULL);
        YAMD_CHECK(strstr(svg, "&lt;br") == NULL);
        YAMD_CHECK(strstr(svg, "<br/>") == NULL);
    }
    free(svg);

    /* Previously failed because canvas height exceeded YAMD_DIAGRAM_EXPORT_MAX_SIDE. */
    YAMD_CHECK_INT(yamd_diagram_export_png(k_mermaid_complex_source, strlen(k_mermaid_complex_source), 0, 1, &png, &png_len), 1);
    if (png) {
        YAMD_CHECK_INT(yamd_png_probe(png, png_len, &info), YAMD_PNG_OK);
        YAMD_CHECK(info.height < YAMD_DIAGRAM_EXPORT_MAX_SIDE);
        YAMD_CHECK(info.width < YAMD_DIAGRAM_EXPORT_MAX_SIDE);
    }
    free(png);
    yamd_diag_free(d);
}

static int board_rects_overlap(const yamd_diag_board_item *a, const yamd_diag_board_item *b) {
    return (double)a->x < (double)b->x + (double)b->w - 0.5 &&
           (double)a->x + (double)a->w > (double)b->x + 0.5 &&
           (double)a->y < (double)b->y + (double)b->h - 0.5 &&
           (double)a->y + (double)a->h > (double)b->y + 0.5;
}

static int board_has_item_id(const yamd_diag_board_model *m, const char *id) {
    int i;
    for (i = 0; i < m->item_count; i++)
        if (m->items[i].id_text && strcmp(m->items[i].id_text, id) == 0) return 1;
    return 0;
}

static void case_board_model_from_mermaid(void) {
    static const char k_doc[] =
        "# Board 测试\n\n"
        "```mermaid\n"
        "flowchart TB\n"
        "    subgraph SRC[\"事件来源（外部世界）\"]\n"
        "        U[\"用户（IM / App / Web）\"]\n"
        "        WH[\"Webhook（GitHub / 邮件 / 日历）\"]\n"
        "        BG[\"后台任务完成回调\"]\n"
        "    end\n"
        "    subgraph START[\"What starts a run（触发层）\"]\n"
        "        H[\"Inbox Handler<br/>（轻量 HTTP/渠道接入端点，快速 ACK）\"]\n"
        "        SCH[\"Scheduler<br/>（轮询 Timers 表）\"]\n"
        "        TIM[(\"Timers 表<br/>follow-up / schedule\")]\n"
        "        INB[(\"Event Inbox 表<br/>pending / processing / done\")]\n"
        "    end\n"
        "    subgraph CORE[\"What a run works with（执行层）\"]\n"
        "        W[\"Worker（单活 + 租约）<br/>AgentRuntimeBridge：批处理预占 / 对账 / 审批代执行\"]\n"
        "        RUN[\"Run（Pi Durable Generation Loop）<br/>会话转录持久化于 pi_entries\"]\n"
        "        MEM[(\"Memory Store<br/>instructions.md / index.md<br/>reported.md / notes/ / progress/\")]\n"
        "        PERM{\"Permission Gate<br/>策略规则 → Auto Classifier<br/>→ Deferred Tool Call\"}\n"
        "        VAULT[\"Credential Proxy（Egress Proxy）<br/>沙箱外注入真实 Token/密码\"]\n"
        "        SBOX[\"Tool Sandbox<br/>Shell / Browser / MCP Tools\"]\n"
        "    end\n"
        "    subgraph LEAVE[\"What leaves a run（输出层）\"]\n"
        "        OUT[(\"Outbox 表<br/>pending / sent / suppressed\")]\n"
        "        DISP[\"Dispatcher（后台投递服务）<br/>节流 / 合并 / 渠道路由 / 免打扰\"]\n"
        "        UI[\"用户界面 / IM 交互卡片<br/>（含审批按钮）\"]\n"
        "    end\n"
        "    subgraph DREAM[\"离线记忆整理（可选低峰任务）\"]\n"
        "        DRM[\"Dreaming Job<br/>回顾历史 Session → 去旧/归纳/合并 notes\"]\n"
        "    end\n"
        "    U & WH & BG --> H\n"
        "    H -->|\"1. 追加事件（去重键）\"| INB\n"
        "    H -.->|\"2. 唤醒信号（仅提示，非事实来源）\"| W\n"
        "    RUN -->|\"设置定时器\"| TIM\n"
        "    TIM --> SCH\n"
        "    SCH -->|\"3. 到期扫描→推进 next_due/标记 done<br/>4. 写入 Inbox\"| INB\n"
        "    INB -->|\"5. 拉取 pending 事件\"| W\n"
        "    W -->|\"6. 开启新 Session 或恢复已有 Session\"| RUN\n"
        "    RUN <-->|\"启动加载 / Run 中写入 / 按需读取\"| MEM\n"
        "    RUN --> PERM\n"
        "    PERM -->|\"允许\"| SBOX\n"
        "    PERM -->|\"挂起审批：写审批单+占位结果并结束 Run\"| OUT\n"
        "    SBOX -.->|\"不带凭据的出站请求\"| VAULT\n"
        "    VAULT -->|\"注入凭据后转发\"| SRC\n"
        "    RUN -->|\"三种结局之一：发消息 / 无话可说 / 请求审批\"| OUT\n"
        "    OUT --> DISP --> UI\n"
        "    UI -->|\"用户的回复/审批决定，作为新事件回到 Inbox\"| H\n"
        "    MEM & RUN -.->|\"定期回顾\"| DRM --> MEM\n"
        "```\n\n"
        "中间普通段落 plain paragraph。\n\n"
        "```mermaid\n"
        "sequenceDiagram\n"
        "    A->>B: seq only\n"
        "```\n\n"
        "```mermaid\n"
        "flowchart LR\n"
        "    SecondSrc --> SecondDst\n"
        "```\n";
    size_t first_pos = strstr(k_doc, "```mermaid") - k_doc + 12;
    size_t second_pos = strstr(k_doc, "SecondSrc") - k_doc;
    size_t seq_pos = strstr(k_doc, "seq only") - k_doc;
    size_t plain_pos = strstr(k_doc, "plain paragraph") - k_doc;
    yamd_diag_board_model m;
    int i, j, normals = 0, pins = 0, dashed = 0, bidir = 0, bad_labels = 0;
    const yamd_diag_board_link *wake = NULL, *bi_link = NULL, *vault_link = NULL;

    /* Context-menu semantics: only the block at preferred_offset. */
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), first_pos, 1, &m), 1);
    for (i = 0; i < m.item_count; i++) {
        if (m.items[i].is_group_pin) pins++; else normals++;
        if (m.items[i].id < 1) bad_labels++;
        for (j = i + 1; j < m.item_count; j++)
            YAMD_CHECK(!board_rects_overlap(&m.items[i], &m.items[j]));
    }
    for (i = 0; i < m.link_count; i++) {
        const yamd_diag_board_link *lk = &m.links[i];
        if (lk->dashed) dashed++;
        if (lk->start_arrow) bidir++;
        YAMD_CHECK(lk->from >= 0 && lk->from < m.item_count);
        YAMD_CHECK(lk->to >= 0 && lk->to < m.item_count);
        YAMD_CHECK(lk->from != lk->to);
        if (lk->label && (strchr(lk->label, '\n') || strchr(lk->label, '\r') || strstr(lk->label, "<br")))
            bad_labels++;
        if (lk->label && strcmp(lk->label, "2. 唤醒信号（仅提示，非事实来源）") == 0) wake = lk;
        if (lk->label && strcmp(lk->label, "启动加载 / Run 中写入 / 按需读取") == 0) bi_link = lk;
        if (lk->label && strcmp(lk->label, "注入凭据后转发") == 0) vault_link = lk;
    }
    YAMD_CHECK_INT(normals, 17);
    YAMD_CHECK_INT(pins, 1);           /* SRC is the only subgraph id edge target */
    YAMD_CHECK_INT(m.link_count, 23);  /* all 23 expanded edges survive */
    YAMD_CHECK_INT(dashed, 4);
    YAMD_CHECK_INT(bidir, 1);
    YAMD_CHECK_INT(bad_labels, 0);
    YAMD_CHECK(wake != NULL && wake->dashed == 1 && wake->end_arrow == 1);
    YAMD_CHECK(bi_link != NULL && bi_link->start_arrow == 1 && bi_link->end_arrow == 1);
    YAMD_CHECK(vault_link != NULL && m.items[vault_link->to].is_group_pin == 1);
    if (vault_link)
        YAMD_CHECK_STR(m.items[vault_link->to].text, "事件来源（外部世界）");
    YAMD_CHECK(board_has_item_id(&m, "U"));
    {
        int normal_src = 0;
        for (i = 0; i < m.item_count; i++)
            if (!m.items[i].is_group_pin && strcmp(m.items[i].id_text, "SRC") == 0)
                normal_src = 1;
        YAMD_CHECK(!normal_src); /* no bogus node card for subgraph id SRC */
    }
    YAMD_CHECK(m.max_x > m.min_x && m.max_y > m.min_y);
    /* Multi-line node text is preserved for board card bodies. */
    {
        int found_multiline = 0;
        for (i = 0; i < m.item_count; i++)
            if (m.items[i].text && strchr(m.items[i].text, '\n')) found_multiline = 1;
        YAMD_CHECK(found_multiline);
    }
    /* Reset restores original positions after interactive drags. */
    {
        float ox = m.items[0].x, oy = m.items[0].y;
        m.items[0].x += 123.0f;
        m.items[0].y -= 77.0f;
        yamd_diag_board_recompute_bounds(&m);
        yamd_diag_board_reset_positions(&m);
        YAMD_CHECK(fabs((double)m.items[0].x - (double)ox) < 1e-4);
        YAMD_CHECK(fabs((double)m.items[0].y - (double)oy) < 1e-4);
    }
    yamd_diag_board_free(&m);
    YAMD_CHECK(m.items == NULL && m.item_count == 0 && m.links == NULL);
    yamd_diag_board_free(&m); /* idempotent */

    /* Right-click on the second diagram targets the second diagram only. */
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), second_pos, 1, &m), 1);
    YAMD_CHECK(board_has_item_id(&m, "SecondSrc") && !board_has_item_id(&m, "U"));
    yamd_diag_board_free(&m);

    /* Sequence diagrams do NOT convert to node-board cards (all lifelines sit
     * on one y row there); offset-only returns 0 and the menu fallback finds
     * the first flowchart instead. */
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), seq_pos, 1, &m), 0);
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), seq_pos, 0, &m), 1);
    YAMD_CHECK(board_has_item_id(&m, "U"));
    yamd_diag_board_free(&m);
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), plain_pos, 1, &m), 0);

    /* View menu semantics: offset outside any diagram falls back to first flow. */
    YAMD_CHECK_INT(yamd_diag_board_build_from_md(k_doc, strlen(k_doc), plain_pos, 0, &m), 1);
    YAMD_CHECK(board_has_item_id(&m, "U") && !board_has_item_id(&m, "SecondSrc"));
    yamd_diag_board_free(&m);

    /* A document with only sequence diagrams or plain text yields 0 cleanly. */
    YAMD_CHECK_INT(yamd_diag_board_build_from_md("plain only\n", 11, 0, 0, &m), 0);
    yamd_diag_board_free(&m);
    {
        const char *seq_only = "```mermaid\nsequenceDiagram\n A->>B: hi\n```\n";
        YAMD_CHECK_INT(yamd_diag_board_build_from_md(seq_only, strlen(seq_only), 12, 0, &m), 0);
    }
}

static void case_board_fit_and_draw(void) {
    yamd_ui *ui;
    float out[3], content[4] = { 0.0f, 0.0f, 2000.0f, 1200.0f };
    yamd_ui_board_item items[2];
    yamd_ui_board_link links[1];
    yamd_ui_board_opts bo;
    unsigned char *rgba;
    int i, non_bg = 0;

    /* Large graph fits within viewport with margin and at most 100% zoom. */
    yamd_ui_board_compute_fit(1000.0f, 600.0f, content, 0.06f, 4.0f, out);
    YAMD_CHECK(out[2] >= 0.06f && out[2] <= 1.0f);
    YAMD_CHECK(out[0] + content[2] * out[2] <= 1000.0f);
    YAMD_CHECK(out[1] + content[3] * out[2] <= 600.0f);
    YAMD_CHECK(fabs((double)(out[0] + 1000.0f * out[2]) - 500.0) < 1.0);
    YAMD_CHECK(fabs((double)(out[1] + 600.0f * out[2]) - 300.0) < 1.0);

    /* Tiny graph never exceeds 100% zoom under fit. */
    content[2] = 80.0f; content[3] = 50.0f;
    yamd_ui_board_compute_fit(1000.0f, 600.0f, content, 0.06f, 4.0f, out);
    YAMD_CHECK(fabs((double)out[2] - 1.0) < 1e-5);

    /* Huge content clamps to min_zoom. */
    content[2] = 1000000.0f; content[3] = 1000000.0f;
    yamd_ui_board_compute_fit(1000.0f, 600.0f, content, 0.06f, 4.0f, out);
    YAMD_CHECK(fabs((double)out[2] - 0.06) < 1e-6);

    ui = yamd_ui_create(1280, 800, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    rgba = (unsigned char *)calloc((size_t)1280 * 800u * 4u, 1);
    YAMD_CHECK(rgba != NULL);
    if (!rgba) {
        yamd_ui_destroy(ui);
        return;
    }

    memset(items, 0, sizeof items);
    memset(links, 0, sizeof links);
    items[0].id = 1; items[0].x = 40; items[0].y = 40; items[0].w = 180; items[0].h = 64;
    items[0].text = "第一行标题\n第二行说明"; items[0].font_size = 13.0f; items[0].movable = 1;
    items[1].id = 2; items[1].x = 380; items[1].y = 220; items[1].w = 170; items[1].h = 56;
    items[1].text = "目标节点"; items[1].font_size = 13.0f; items[1].shape = 6; items[1].movable = 1;
    links[0].id = 100001; links[0].from = 0; links[0].to = 1;
    links[0].label = "路径标签"; links[0].dashed = 1; links[0].end_arrow = 1;

    memset(&bo, 0, sizeof bo);
    bo.content[0] = 40.0f; bo.content[1] = 40.0f; bo.content[2] = 510.0f; bo.content[3] = 236.0f;
    bo.min_zoom = 0.06f; bo.max_zoom = 4.0f;
    bo.minimap = 1;
    bo.fit_requested = 1;

    for (i = 0; i < 4; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        yamd_ui_board_draw(ui, "board-test-headless", items, 2, links, 1, &bo);
        yamd_ui_end(ui);
    }
    YAMD_CHECK_INT(bo.fit_requested, 0);
    YAMD_CHECK(bo.view[2] > 0.0f && bo.view[2] <= 1.0f);
    yamd_ui_render(ui, rgba, 1280, 800);
    {
        unsigned char r0 = rgba[0], g0 = rgba[1], b0 = rgba[2];
        int p;
        for (p = 0; p < 1280 * 800; p += 7) {
            unsigned char *px = rgba + (size_t)p * 4u;
            if (abs((int)px[0] - (int)r0) > 12 || abs((int)px[1] - (int)g0) > 12 ||
                abs((int)px[2] - (int)b0) > 12)
                non_bg++;
        }
    }
    YAMD_CHECK(non_bg > 500);

    /* Free function path with NULL/zero model stays safe. */
    yamd_diag_board_free(NULL);
    free(rgba);
    yamd_ui_destroy(ui);
}

static void board_app_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void case_board_app_dialog_lifecycle(void) {
    static const char k_doc[] =
        "# Doc\n\nplain intro\n\n"
        "```mermaid\nflowchart LR\n  FirstA --> FirstB\n```\n\n"
        "middle text\n\n"
        "```mermaid\nflowchart LR\n  SecondA --> SecondB\n```\n";
    const char *second_off = strstr(k_doc, "SecondA");
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1280, 900, 1.0f);
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_doc, strlen(k_doc)));
    for (i = 0; i < 4; i++) board_app_frame(&app, ui);

    /* Caret at document start (not on a diagram): View-menu command falls
     * back to the first flow diagram. */
    app.doc.caret = 0;
    app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DIAGRAM_BOARD), 1);
    YAMD_CHECK(app.shell.diagram_board_open);
    YAMD_CHECK(yamd_shell_modal_open(&app.shell));
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "FirstA") &&
               !board_has_item_id(&app.shell.diagram_board, "SecondA"));
    for (i = 0; i < 6; i++) board_app_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.diagram_board_fit_request, 0);
    YAMD_CHECK(app.shell.diagram_board_view[2] > 0.0f);

    /* Clicking Reset Positions must restore model coordinates (regression:
     * resetting after snapshotting uitems overwrote m right back with the
     * stale dragged coordinates). */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_rect rr;
        yamd_diag_board_model *bm = &app.shell.diagram_board;
        bm->items[0].x = bm->items[0].init_x + 260.0f;
        bm->items[0].y = bm->items[0].init_y + 140.0f;
        bm->items[1].x = bm->items[1].init_x - 180.0f;
        for (i = 0; i < 2; i++) board_app_frame(&app, ui);
        YAMD_CHECK(bm->items[0].x > bm->items[0].init_x + 200.0f);

        rr = cui_get_rect(ctx, (cui_id)app.shell.diagram_board_reset_btn_id);
        YAMD_CHECK(rr.w > 0.0f && rr.h > 0.0f);
        if (rr.w > 0.0f && rr.h > 0.0f) {
            cui_input_mouse_move(ctx, rr.x + rr.w * 0.5f, rr.y + rr.h * 0.5f);
            for (i = 0; i < 2; i++) board_app_frame(&app, ui);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
            board_app_frame(&app, ui);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
            for (i = 0; i < 2; i++) board_app_frame(&app, ui);
            YAMD_CHECK(bm->items[0].x == bm->items[0].init_x &&
                       bm->items[0].y == bm->items[0].init_y);
            YAMD_CHECK(bm->items[1].x == bm->items[1].init_x);
            for (i = 0; i < 3; i++) board_app_frame(&app, ui);
            YAMD_CHECK(bm->items[0].x == bm->items[0].init_x);
        }
    }

    /* Esc closes the modal dialog and frees the board model. */
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, true, 0);
    board_app_frame(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, false, 0);
    for (i = 0; i < 2; i++) board_app_frame(&app, ui);
    YAMD_CHECK(!app.shell.diagram_board_open);
    YAMD_CHECK(app.shell.diagram_board.items == NULL && app.shell.diagram_board.item_count == 0);

    /* Context-menu pick uses context_offset instead of caret: targets second. */
    app.doc.caret = 0;
    app.doc.anchor = 0;
    app.shell.context_offset = (size_t)(second_off - k_doc);
    app.shell.context_pick_active = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DIAGRAM_BOARD), 1);
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "SecondA") &&
               !board_has_item_id(&app.shell.diagram_board, "FirstA"));
    for (i = 0; i < 3; i++) board_app_frame(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, true, 0);
    board_app_frame(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, false, 0);
    for (i = 0; i < 2; i++) board_app_frame(&app, ui);
    YAMD_CHECK(!app.shell.diagram_board_open);
    YAMD_CHECK(app.shell.diagram_board.items == NULL);

    /* Explicit per-diagram button target offset beats a stale caret at doc
     * start and never falls back to the first flowchart. */
    app.doc.caret = 0;
    app.doc.anchor = 0;
    app.shell.context_pick_active = 0;
    app.shell.diagram_board_target_offset = (size_t)(second_off - k_doc);
    app.shell.diagram_board_target_valid = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DIAGRAM_BOARD), 1);
    YAMD_CHECK_INT(app.shell.diagram_board_target_valid, 0);
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "SecondA") &&
               !board_has_item_id(&app.shell.diagram_board, "FirstA"));
    for (i = 0; i < 3; i++) board_app_frame(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, true, 0);
    board_app_frame(&app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, false, 0);
    for (i = 0; i < 2; i++) board_app_frame(&app, ui);
    YAMD_CHECK(!app.shell.diagram_board_open);

    /* Document with no flowchart: command fails cleanly with status message. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, "only plain text\n", 17));
    app.shell.context_pick_active = 0;
    for (i = 0; i < 2; i++) board_app_frame(&app, ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_DIAGRAM_BOARD), 0);
    YAMD_CHECK(!app.shell.diagram_board_open);
    YAMD_CHECK(app.message[0] != '\0');

    /* Entry lives on per-diagram preview buttons, never in View menu or
     * right-click context menu; command id/name remain stable. */
    {
        const yamd_cmd_entry *e = yamd_cmd_find(YAMD_CMD_DIAGRAM_BOARD);
        YAMD_CHECK(e != NULL);
        if (e) {
            YAMD_CHECK(!(e->place & YAMD_CMD_IN_MENU));
            YAMD_CHECK(!(e->place & YAMD_CMD_IN_CONTEXT));
            YAMD_CHECK_INT(e->menu, YAMD_CMD_MENU_NONE);
            YAMD_CHECK(!yamd_cmd_in_context(e, YAMD_CMD_CTX_DIAGRAM));
            YAMD_CHECK(!yamd_cmd_in_context(e, YAMD_CMD_CTX_CLIP));
            YAMD_CHECK(!yamd_cmd_in_context(e, YAMD_CMD_CTX_TEXT));
            YAMD_CHECK(!yamd_cmd_in_context(e, YAMD_CMD_CTX_TABLE));
        }
        YAMD_CHECK(yamd_cmd_name(YAMD_CMD_DIAGRAM_BOARD) != NULL &&
                   yamd_cmd_from_name("diagram-board") == YAMD_CMD_DIAGRAM_BOARD);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void board_click_btn_index(yamd_app *app, yamd_ui *ui, int btn_index) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    float rx, ry;
    int i;
    for (i = 0; i < 3; i++) board_app_frame(app, ui);
    YAMD_CHECK(btn_index >= 0 && btn_index < app->shell.diagram_board_btn_count);
    if (btn_index < 0 || btn_index >= app->shell.diagram_board_btn_count) return;
    rx = app->shell.diagram_board_btn_rects[btn_index][0] +
         app->shell.diagram_board_btn_rects[btn_index][2] * 0.5f;
    ry = app->shell.diagram_board_btn_rects[btn_index][1] +
         app->shell.diagram_board_btn_rects[btn_index][3] * 0.5f;
    cui_input_mouse_move(ctx, rx, ry);
    for (i = 0; i < 2; i++) board_app_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    board_app_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    for (i = 0; i < 4; i++) board_app_frame(app, ui);
}

static void board_esc_close_dialog(yamd_app *app, yamd_ui *ui) {
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, true, 0);
    board_app_frame(app, ui);
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_ESCAPE, false, 0);
    {
        int i;
        for (i = 0; i < 3; i++) board_app_frame(app, ui);
    }
}

static void case_diagram_board_preview_buttons(void) {
    static const char k_doc[] =
        "# Buttons\n\n"
        "```mermaid\nflowchart LR\n  AlphaA --> AlphaB\n```\n\n"
        "分隔段落一 middle one。\n\n"
        "```mermaid\nflowchart LR\n  BravoA --> BravoB\n```\n\n"
        "```mermaid\nsequenceDiagram\n  Charlie->>Delta: ping\n```\n\n"
        "```mermaid\nflowchart LR\n  EchoA --> EchoB\n```\n\n"
        "```python\nprint(1)\n```\n";
    size_t expect_s[4];
    yamd_doc_view_diagram_preview previews[16];
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(1280, 1200, 1.0f);
    const char *scan = k_doc;
    size_t caret_before, rev_before;
    int i, n = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    while ((scan = strstr(scan, "```mermaid")) != NULL && n < 4) {
        expect_s[n++] = (size_t)(scan - k_doc);
        scan += 10;
    }
    YAMD_CHECK_INT(n, 4);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_doc, strlen(k_doc)));
    app.doc.caret = 2;
    app.doc.anchor = 2;
    for (i = 0; i < 8; i++) board_app_frame(&app, ui);

    /* Four diagram previews (and NOT the fenced python code block). */
    {
        int pn = yamd_doc_view_diagram_previews(&app.shell.view, previews, 16);
        YAMD_CHECK_INT(pn, 4);
        if (pn == 4) {
            for (i = 0; i < 4; i++) {
                YAMD_CHECK(previews[i].src_start == expect_s[i]);
                YAMD_CHECK(previews[i].width > 40.0 && previews[i].height > 10.0);
                if (i > 0) YAMD_CHECK(previews[i].top > previews[i - 1].top);
            }
        }
    }
    /* Flowcharts get node-board buttons (3); all four previews get "放大查看". */
    YAMD_CHECK_INT(app.shell.diagram_board_btn_count, 3);
    YAMD_CHECK_INT(app.shell.enlarge_diag_btn_count, 4);
    if (previews[0].index >= 0) {
        YAMD_CHECK(!yamd_doc_view_diagram_is_sequence(&app.shell.view, previews[0].index));
        YAMD_CHECK(yamd_doc_view_diagram_is_sequence(&app.shell.view, previews[2].index));
    }
    caret_before = app.doc.caret;
    rev_before = app.doc.revision;

    /* Click #2 (last flowchart's board button; sequence has no board button):
     * opens EchoA, not AlphaA/BravoA. */
    board_click_btn_index(&app, ui, 2);
    YAMD_CHECK(app.shell.diagram_board_open);
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "EchoA") &&
               !board_has_item_id(&app.shell.diagram_board, "AlphaA") &&
               !board_has_item_id(&app.shell.diagram_board, "BravoA"));
    YAMD_CHECK(app.doc.caret == caret_before && app.doc.revision == rev_before);
    board_esc_close_dialog(&app, ui);
    YAMD_CHECK(!app.shell.diagram_board_open && app.shell.diagram_board.items == NULL);

    /* Sequence diagram's "放大查看" button opens the zoom preview modal (not
     * the squeezed node board), with its original vertical layout intact. */
    {
        int k;
        for (k = 0; k < 3; k++) board_app_frame(&app, ui);
        {
            float rx = app.shell.enlarge_diag_btn_rects[2][0] +
                       app.shell.enlarge_diag_btn_rects[2][2] * 0.5f;
            float ry = app.shell.enlarge_diag_btn_rects[2][1] +
                       app.shell.enlarge_diag_btn_rects[2][3] * 0.5f;
            cui_input_mouse_move(yamd_ui_ctx(ui), rx, ry);
            for (k = 0; k < 2; k++) board_app_frame(&app, ui);
            cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, true);
            board_app_frame(&app, ui);
            cui_input_mouse_button(yamd_ui_ctx(ui), CUI_MOUSE_LEFT, false);
            for (k = 0; k < 4; k++) board_app_frame(&app, ui);
        }
        YAMD_CHECK(app.shell.enlarge_open);
        YAMD_CHECK(!app.shell.diagram_board_open);
        YAMD_CHECK_INT(app.shell.enlarge_kind, YAMD_ENLARGE_DIAGRAM);
        YAMD_CHECK(app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE);
        YAMD_CHECK(app.shell.enlarge_img_w > 100 && app.shell.enlarge_img_h > 80);
        YAMD_CHECK(app.doc.caret == caret_before && app.doc.revision == rev_before);

        /* Wheel over the viewer changes zoom state; Esc closes and frees it. */
        cui_input_mouse_move(yamd_ui_ctx(ui), 640.0f, 460.0f);
        board_app_frame(&app, ui);
        cui_input_scroll(yamd_ui_ctx(ui), 0.0f, -240.0f);
        for (k = 0; k < 5; k++) board_app_frame(&app, ui);
        YAMD_CHECK(app.shell.enlarge_zoom > 0.0f);
        board_esc_close_dialog(&app, ui);
        YAMD_CHECK(!app.shell.enlarge_open);
        YAMD_CHECK(app.shell.enlarge_tex == YAMD_UI_IMAGE_NONE);
    }

    /* Command routing on a sequence diagram falls back to the enlarge modal
     * instead of building a broken node board or erroring out. */
    {
        int ok;
        app.doc.caret = expect_s[2] + 30;
        app.doc.anchor = app.doc.caret;
        ok = yamd_app_command(&app, YAMD_CMD_DIAGRAM_BOARD);
        YAMD_CHECK_INT(ok, 1);
        YAMD_CHECK(app.shell.enlarge_open && !app.shell.diagram_board_open);
        for (i = 0; i < 3; i++) board_app_frame(&app, ui);
        YAMD_CHECK(app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE);
        board_esc_close_dialog(&app, ui);
        app.doc.caret = caret_before;
        app.doc.anchor = caret_before;
        YAMD_CHECK(app.doc.revision == rev_before);
    }

    /* Click board button #1 (second flowchart): opens BravoA. */
    board_click_btn_index(&app, ui, 1);
    YAMD_CHECK(app.shell.diagram_board_open);
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "BravoA") &&
               !board_has_item_id(&app.shell.diagram_board, "AlphaA") &&
               !board_has_item_id(&app.shell.diagram_board, "EchoA"));
    board_esc_close_dialog(&app, ui);

    /* Click board button #0 (first flowchart): opens AlphaA. */
    board_click_btn_index(&app, ui, 0);
    YAMD_CHECK(app.shell.diagram_board_open);
    YAMD_CHECK(board_has_item_id(&app.shell.diagram_board, "AlphaA") &&
               !board_has_item_id(&app.shell.diagram_board, "BravoA"));
    board_esc_close_dialog(&app, ui);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void enlarge_click_float_rect(yamd_app *app, yamd_ui *ui, const float r[4]) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    float rx = r[0] + r[2] * 0.5f, ry = r[1] + r[3] * 0.5f;
    int i;
    cui_input_mouse_move(ctx, rx, ry);
    for (i = 0; i < 2; i++) board_app_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    board_app_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    for (i = 0; i < 4; i++) board_app_frame(app, ui);
}

static int enlarge_write_file(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");
    size_t w;
    if (!f) return 0;
    w = fwrite(data, 1, len, f);
    fclose(f);
    return w == len ? 1 : 0;
}

/* Enlarge preview modal for table (toolbar button), code (header icon button)
 * and image (native-pixel corner button). */
static void case_enlarge_preview_elements(void) {
    char long_c[240];
    char md[2048], dir[512], png_path[600], cfg_path[600], md_path[600];
    unsigned char redpx[16 * 16 * 4], *pic = NULL;
    size_t pic_len = 0;
    int k;

    yamd_test_temp_dir(dir, sizeof dir);
    snprintf(png_path, sizeof png_path, "%s\\enlarge_pic.png", dir);
    snprintf(cfg_path, sizeof cfg_path, "%s\\config.jsonc", dir);
    snprintf(md_path, sizeof md_path, "%s\\enlarge.md", dir);

    for (k = 0; k < 16 * 16; k++) {
        redpx[k * 4] = 220;
        redpx[k * 4 + 1] = 30;
        redpx[k * 4 + 2] = 40;
        redpx[k * 4 + 3] = 255;
    }
    YAMD_CHECK_INT(yamd_png_encode(redpx, 16, 16, 90, &pic, &pic_len), 0);
    YAMD_CHECK(enlarge_write_file(png_path, pic, pic_len));
    YAMD_CHECK(enlarge_write_file(cfg_path, "{}", 2));
    free(pic);

    memset(long_c, 'a', sizeof long_c - 1);
    long_c[sizeof long_c - 1] = '\0';
    memcpy(long_c, "int total = a", 13);
    snprintf(md, sizeof md,
             "# Enlarge elements\n\n"
             "![redpic](enlarge_pic.png)\n\n"
             "| Name | Value |\n"
             "| --- | --- |\n"
             "| Alpha | 123 |\n"
             "| Beta | 456 |\n\n"
             "```c\n%s\nint x = 1;\n```\n",
             long_c);
    YAMD_CHECK(enlarge_write_file(md_path, md, strlen(md)));

    {
        yamd_app app;
        yamd_ui *ui = yamd_ui_create(1280, 1200, 1.0f);
        yamd_doc_view *v;
        int i, bi, tbi = -1, cbi = -1, img_found = 0;
        double il = 0.0, it = 0.0, iw = 0.0, ih = 0.0;
        size_t ss = 0, se = 0;
        const unsigned char *nrgba = NULL;
        int nw = 0, nh = 0;

        YAMD_CHECK(ui != NULL);
        if (!ui) {
            yamd_test_temp_cleanup(dir);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg_path);
        YAMD_CHECK_INT(yamd_app_start(&app, md_path), 1);
        for (i = 0; i < 16; i++) board_app_frame(&app, ui);
        v = &app.shell.view;

        for (bi = 0; bi < 32; bi++) {
            const yamd_box *b = yamd_doc_view_block_box(v, bi);
            if (!b) break;
            if (b->role == YAMD_BOX_ROLE_TABLE) tbi = bi;
            if (b->role == YAMD_BOX_ROLE_CODE) cbi = bi;
        }
        YAMD_CHECK(tbi > 0 && cbi > tbi);
        for (bi = 0; bi < 3000 && !img_found; bi++) {
            double doc_y = 2.0 + (double)bi * 1.5;
            if (yamd_doc_view_image_at(v, v->col_left + 6.0, doc_y, &il, &it, &iw, &ih,
                                       &ss, &se))
                img_found = 1;
        }
        YAMD_CHECK(img_found);
        YAMD_CHECK_INT(yamd_doc_view_image_native_pixels(v, ss, se, &nrgba, &nw, &nh), 1);
        YAMD_CHECK(nw == 16 && nh == 16 && nrgba != NULL);

        /* 1. Table: hover inside a body cell -> table zoom button -> modal. */
        if (tbi > 0) {
            double tl = 0.0, tt = 0.0, tw = 0.0, th = 0.0;
            float rect_copy[4];
            YAMD_CHECK_INT(yamd_doc_view_table_cell_rect(v, tbi, 1, 0, &tl, &tt, &tw, &th), 1);
            cui_input_mouse_move(yamd_ui_ctx(ui),
                                 (float)((double)app.shell.canvas_x + tl + tw * 0.5),
                                 (float)((double)app.shell.canvas_y + tt + th * 0.5));
            for (i = 0; i < 10; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_tbl_btn_shown == 1);
            memcpy(rect_copy, app.shell.enlarge_tbl_btn_rect, sizeof rect_copy);
            if (app.shell.enlarge_tbl_btn_shown)
                enlarge_click_float_rect(&app, ui, rect_copy);
            YAMD_CHECK(app.shell.enlarge_open &&
                       app.shell.enlarge_kind == YAMD_ENLARGE_TABLE);
            for (i = 0; i < 3; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE);
            YAMD_CHECK(app.shell.enlarge_img_w > 100 &&
                       app.shell.enlarge_tex_w > app.shell.enlarge_img_w);
            board_esc_close_dialog(&app, ui);
            YAMD_CHECK(!app.shell.enlarge_open &&
                       app.shell.enlarge_tex == YAMD_UI_IMAGE_NONE);
        }

        /* 2. Code block: hover body -> header Enlarge icon button -> modal.
         * Long natural line widens the modal card beyond the 760pt column. */
        if (cbi > 0) {
            double cl = 0.0, ct = 0.0, cw = 0.0, ch = 0.0;
            float rect_copy[4];
            YAMD_CHECK_INT(yamd_doc_view_code_block_box(v, cbi, &cl, &ct, &cw, &ch), 1);
            cui_input_mouse_move(yamd_ui_ctx(ui),
                                 (float)((double)app.shell.canvas_x + cl + 60.0),
                                 (float)((double)app.shell.canvas_y + ct -
                                         yamd_doc_view_scroll_y(v) + 64.0));
            for (i = 0; i < 8; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_code_btn_shown == 1);
            memcpy(rect_copy, app.shell.enlarge_code_btn_rect, sizeof rect_copy);
            if (app.shell.enlarge_code_btn_shown)
                enlarge_click_float_rect(&app, ui, rect_copy);
            YAMD_CHECK(app.shell.enlarge_open && app.shell.enlarge_kind == YAMD_ENLARGE_CODE);
            for (i = 0; i < 3; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE);
            YAMD_CHECK(app.shell.enlarge_img_w > v->content_width);
            board_esc_close_dialog(&app, ui);
            YAMD_CHECK(!app.shell.enlarge_open &&
                       app.shell.enlarge_tex == YAMD_UI_IMAGE_NONE);
        }

        /* 3. Image: hover image -> corner button -> native-pixel modal. */
        if (img_found) {
            float rect_copy[4];
            cui_input_mouse_move(yamd_ui_ctx(ui),
                                 (float)((double)app.shell.canvas_x + il + iw * 0.5),
                                 (float)((double)app.shell.canvas_y + it + ih * 0.5));
            for (i = 0; i < 8; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_img_btn_shown == 1);
            memcpy(rect_copy, app.shell.enlarge_img_btn_rect, sizeof rect_copy);
            if (app.shell.enlarge_img_btn_shown)
                enlarge_click_float_rect(&app, ui, rect_copy);
            YAMD_CHECK(app.shell.enlarge_open &&
                       app.shell.enlarge_kind == YAMD_ENLARGE_IMAGE);
            for (i = 0; i < 3; i++) board_app_frame(&app, ui);
            YAMD_CHECK(app.shell.enlarge_tex != YAMD_UI_IMAGE_NONE);
            YAMD_CHECK(app.shell.enlarge_img_w == 16 && app.shell.enlarge_img_h == 16);
            board_esc_close_dialog(&app, ui);
            YAMD_CHECK(!app.shell.enlarge_open &&
                       app.shell.enlarge_tex == YAMD_UI_IMAGE_NONE);
        }

        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(dir);
    }
}

static void case_sequence_arrow_syntax(void) {
    static const char k_src[] =
        "sequenceDiagram\n"
        "participant U as 用户\n"
        "participant S as 服务\n"
        "participant D as 数据库\n"
        "U->>S: m1\n"
        "S-->>U: m2\n"
        "S->D: m3\n"
        "D-->S: m4\n"
        "U-xS: m5\n"
        "S--xU: m6\n"
        "U-)S: m7\n"
        "S--)U: m8\n";
    yamd_diag *d = yamd_diag_parse(k_src, strlen(k_src), 0);
    char *dump;
    int actors = 0, messages = 0, pos = 0;
    const char *p;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    YAMD_CHECK(yamd_diag_get_kind(d) == YAMD_DIAG_SEQUENCE);
    dump = yamd_diag_dump(d);
    YAMD_CHECK(dump != NULL);
    if (!dump) {
        yamd_diag_free(d);
        return;
    }
    p = dump;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t linelen = nl ? (size_t)(nl - p) : strlen(p);
        if (linelen >= 6 && memcmp(p, "actor ", 6) == 0) actors++;
        if (linelen >= 8 && memcmp(p, "message ", 8) == 0) messages++;
        if (!nl) break;
        p = nl + 1;
    }
    YAMD_CHECK_INT(actors, 3);
    YAMD_CHECK_INT(messages, 8);
    YAMD_CHECK(strstr(dump, "actor U ") != NULL &&
               strstr(dump, "actor S ") != NULL &&
               strstr(dump, "actor D ") != NULL);
    YAMD_CHECK(strstr(dump, "message U->S \"m1\"") != NULL &&
               strstr(dump, "message S->U \"m2\"") != NULL &&
               strstr(dump, "message S->D \"m3\"") != NULL &&
               strstr(dump, "message D->S \"m4\"") != NULL &&
               strstr(dump, "message U->S \"m5\"") != NULL &&
               strstr(dump, "message S->U \"m6\"") != NULL &&
               strstr(dump, "message U->S \"m7\"") != NULL &&
               strstr(dump, "message S->U \"m8\"") != NULL);
    (void)pos;
    free(dump);
    yamd_diag_free(d);
}

static int g_iv_tr_zoom_in = 0, g_iv_tr_zoom_out = 0, g_iv_tr_fit = 0;

static const char *iv_toolbar_spy_translate(const char *english) {
    if (!english) return "";
    if (strcmp(english, "Zoom in") == 0) {
        g_iv_tr_zoom_in++;
        return "SPY_ZOOM_IN";
    }
    if (strcmp(english, "Zoom out") == 0) {
        g_iv_tr_zoom_out++;
        return "SPY_ZOOM_OUT";
    }
    if (strcmp(english, "Fit") == 0) {
        g_iv_tr_fit++;
        return "SPY_FIT";
    }
    return english;
}

static void case_viewer_toolbar_i18n(void) {
    char prev_lang[32];
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_image_view iv = {0};
    cui_image_viewer_opts vo;
    int f;

    snprintf(prev_lang, sizeof prev_lang, "%s", yamd_i18n_language());
    yamd_i18n_init();
    YAMD_CHECK_INT(yamd_i18n_set_language("zh-CN"), 1);
    YAMD_CHECK(strcmp(yamd_i18n_tr("Zoom out"), "缩小") == 0);
    YAMD_CHECK(strcmp(yamd_i18n_tr("Zoom in"), "放大") == 0);
    YAMD_CHECK(strcmp(yamd_i18n_tr("Fit"), "适应窗口") == 0);
    YAMD_CHECK_INT(yamd_i18n_set_language("en"), 1);
    YAMD_CHECK(strcmp(yamd_i18n_tr("Zoom out"), "Zoom out") == 0);
    YAMD_CHECK(strcmp(yamd_i18n_tr("Fit"), "Fit") == 0);
    YAMD_CHECK_INT(yamd_i18n_set_language(prev_lang), 1);

    ui = yamd_ui_create(900, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    ctx = yamd_ui_ctx(ui);
    g_iv_tr_zoom_in = g_iv_tr_zoom_out = g_iv_tr_fit = 0;
    cui_set_translator(ctx, iv_toolbar_spy_translate);
    memset(&vo, 0, sizeof vo);
    vo.width = CUI_FILL;
    vo.height = CUI_PX(360.0);
    for (f = 0; f < 3; f++) {
        cui_box box;
        memset(&box, 0, sizeof box);
        box.dir = CUI_COLUMN;
        box.width = CUI_FILL;
        box.height = CUI_FILL;
        cui_begin_frame(ctx, 1.0f / 60.0f);
        cui_box_begin(ctx, &box);
        (void)cui_image_viewer_ex(ctx, "iv-i18n-viewer", 0, 100, 80, &iv, &vo);
        cui_box_end(ctx);
        cui_end_frame(ctx);
    }
    YAMD_CHECK(g_iv_tr_zoom_out > 0 && g_iv_tr_zoom_in > 0 && g_iv_tr_fit > 0);
    cui_set_translator(ctx, NULL);
    yamd_ui_destroy(ui);
}

static void case_mermaid_routed_flow_geometry(void) {
    yamd_diag *d = yamd_diag_parse(k_mermaid_complex_source,
                                   strlen(k_mermaid_complex_source), 0);
    yamd_box *root;
    char *svg = NULL;
    size_t svg_len = 0;
    int labelled_edges = 0, routed_edges = 0, route_penetrations = 0;

    YAMD_CHECK(d != NULL);
    if (!d) return;
    root = yamd_diag_layout(d);
    YAMD_CHECK(root != NULL);
    if (root) {
        const yamd_box *c;
        YAMD_CHECK(root->w > 700.0 && root->w < 1500.0);
        YAMD_CHECK(root->h > 600.0 && root->h < 3000.0);
        for (c = root->first_child; c != NULL; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            routed_edges++;
            YAMD_CHECK(c->route != NULL && c->route_count >= 2);
            if (c->route && c->route_count >= 2) {
                int i;
                for (i = 1; i < c->route_count; i++) {
                    double x0 = c->route[(i - 1) * 2], y0 = c->route[(i - 1) * 2 + 1];
                    double x1 = c->route[i * 2], y1 = c->route[i * 2 + 1];
                    double seg = sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
                    int steps = (int)(seg / 6.0) + 1, s;
                    for (s = 0; s <= steps; s++) {
                        double f = steps > 0 ? (double)s / (double)steps : 0.0;
                        double px = x0 + (x1 - x0) * f, py = y0 + (y1 - y0) * f;
                        const yamd_box *b;
                        for (b = root->first_child; b != NULL; b = b->next) {
                            if (b->type != YAMD_BOX_DIAGRAM_NODE) continue;
                            if (px > b->x + 3.0 && px < b->x + b->w - 3.0 &&
                                py > b->y + 3.0 && py < b->y + b->h - 3.0) {
                                route_penetrations++;
                                break;
                            }
                        }
                    }
                }
            }
            if (c->text && c->text[0]) {
                labelled_edges++;
                YAMD_CHECK_INT(c->has_label_pos, 1);
                YAMD_CHECK(c->label_x > 12.0 && c->label_x < root->w - 12.0);
                YAMD_CHECK(c->label_y > 12.0 && c->label_y < root->h - 12.0);
            }
        }
        YAMD_CHECK_INT(routed_edges, 23);
        YAMD_CHECK_INT(route_penetrations, 0);
        YAMD_CHECK(labelled_edges >= 12);
    }
    yamd_box_free(root);

    YAMD_CHECK_INT(yamd_diagram_export_svg(k_mermaid_complex_source,
                                           strlen(k_mermaid_complex_source),
                                           0, NULL, &svg, &svg_len), 1);
    if (svg) {
        YAMD_CHECK(strstr(svg, "#ececff") != NULL);
        YAMD_CHECK(strstr(svg, "<polygon") != NULL);
        YAMD_CHECK(strstr(svg, "stroke-dasharray") != NULL);
    }
    free(svg);
    yamd_diag_free(d);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11D-001", "flowchart.js 六种节点类型定义、链式连接与条件分支标签拓扑（hint=0/1）", 3,
      case_flowchart_parse_topology },
    { "TC-M11D-002", "flowchart.js 分层布局几何、节点 label 干净且分支标签上边盒", 3,
      case_flowchart_layout_geometry },
    { "TC-M11D-003", "flowchart.js 空白/CRLF/注释/自环/未定义 id/畸形输入安全处理", 3,
      case_flowchart_edge_inputs },
    { "TC-M11D-004", "Mermaid graph 与 flowchart 在 hint=0/1 下解析、dump 与布局几何不回归", 3,
      case_mermaid_regression },
    { "TC-M11D-005", "单图表导出 SVG：完整标签、分支文字、XML 转义与主题支持", 4, case_export_svg },
    { "TC-M11D-006", "单图表导出 PNG：签名、probe/decode、像素非空不透明与缩放倍率", 4,
      case_export_png },
    { "TC-M11D-007", "单图表导出 JPG：魔数、probe/decode、quality 夹紧与时序图导出", 4,
      case_export_jpg },
    { "TC-M11D-008", "图表导出非法指针、空源码与超限尺寸安全返回失败且清空输出", 4,
      case_export_failures },
    { "TC-M11D-101", "FR-DIA-004 饼图数值/title/非负校验、节点标签、网格布局、dump 与 SVG 导出", 4,
      case_pie_fr004 },
    { "TC-M11D-102", "FR-DIA-004 类图成员块忽略、六种关系箭头 src/dst 与标签、布局", 4,
      case_class_fr004 },
    { "TC-M11D-103", "FR-DIA-004 stateDiagram-v2/stateDiagram 别名、伪状态、转换与复合块", 4,
      case_state_fr004 },
    { "TC-M11D-104", "FR-DIA-004 甘特图 section/title/dateFormat 指令、after 依赖与未知引用安全", 4,
      case_gantt_fr004 },
    { "TC-M11D-105", "FR-DIA-004 ER 图实体块字段忽略、实体去重、基数连接与关系标签", 4,
      case_er_fr004 },
    { "TC-M11D-106", "FR-DIA-004 五种图 hint=0/mermaid/hint=2 识别及 flow/flowchart.js/sequence 不回归", 4,
      case_diag004_hints_regression },
    { "TC-M11D-107", "Mermaid 非空子图/子图id连线/&多源汇/双向虚线/圆柱换行与循环紧凑布局及导出", 4,
      case_mermaid_subgraph_amp_cycles },
    { "TC-M11D-108", "交互画布模型：复杂图17节点23边/分组pin/虚线双向箭头映射与防重叠及偏移定位", 4,
      case_board_model_from_mermaid },
    { "TC-M11D-109", "交互画布 fit 视图纯几何计算与 headless board 适配层绘制", 4,
      case_board_fit_and_draw },
    { "TC-M11D-110", "交互画布命令打开/Esc关闭释放/显式target_offset路由/菜单移除与无图提示", 4,
      case_board_app_dialog_lifecycle },
    { "TC-M11D-111", "增强流程图全部23边预计算避障路由/不穿非端点节点/标签锚点边界与SVG配色箭头", 4,
      case_mermaid_routed_flow_geometry },
    { "TC-M11D-112", "每张图表右上按钮：流程图进画布或放大弹窗/时序图仅放大弹窗/时序图命令路由到放大弹窗", 4,
      case_diagram_board_preview_buttons },
    { "TC-M11D-113", "表格/代码/图片悬停放大按钮打开弹窗预览：超宽代码框内完整渲染、图片原生像素、Esc释放纹理", 4,
      case_enlarge_preview_elements },
    { "TC-M11D-114", "时序图标准箭头（-->>、-->、-x、--x、-)、--) 等）最长匹配解析，不产生伪参与者", 3,
      case_sequence_arrow_syntax },
    { "TC-M11D-115", "查看器弹窗工具栏 Zoom in/Zoom out/Fit 走 i18n 翻译钩子并具备中文词条", 3,
      case_viewer_toolbar_i18n }
};

const yamd_test_suite yamd_suite_m11_diag = {
    "m11_diag", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
