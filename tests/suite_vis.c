/* M7 pure-logic cases: the math parser/layout and the diagram parser/layout
 * (docs/06 §6.5.8, TC-MATH-001/002/003/004/006/007/009 and TC-DIA-001/002/003).
 * These are layout-shape checks, not pixel snapshots; the font and render
 * modules arrive with M3/M7 integration.
 */
#include "test.h"

#include "core/diag.h"
#include "core/display.h"
#include "core/math.h"

#include <stdlib.h>
#include <string.h>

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

static const yamd_test_case k_cases[] = {
    { "TC-MATH-001", "公式解析：x 的平方与 a/b 分式的结构", 1, case_math_parse },
    { "TC-MATH-002", "公式基础排版：字母、上标与下标的相对位置", 4, case_math_layout },
    { "TC-MATH-003", "分式：横线宽度等于分子分母中较宽者", 4, case_math_frac },
    { "TC-MATH-004", "根式：高度覆盖被开方内容", 4, case_math_sqrt_delim },
    { "TC-MATH-005", "大型运算符：求和符号与上下限的堆叠位置", 4, case_math_bigop },
    { "TC-MATH-006", "可伸长分隔符：括号高度覆盖分式", 4, case_math_sqrt_delim },
    { "TC-MATH-007", "矩阵：三行三列并对齐各列", 4, case_math_matrix },
    { "TC-MATH-009", "公式错误：未闭合花括号报告位置", 1, case_math_parse },
    { "TC-DIA-001", "流程图：三个节点的分层布局", 4, case_flow_layout },
    { "TC-DIA-002", "时序图：三个参与者与两条消息", 4, case_sequence_layout },
    { "TC-DIA-003", "Mermaid 兼容：graph 与 flowchart 结果一致", 4, case_mermaid_compat }
};

const yamd_test_suite yamd_suite_vis = { "vis", k_cases,
                                         (int)(sizeof k_cases / sizeof k_cases[0]) };
