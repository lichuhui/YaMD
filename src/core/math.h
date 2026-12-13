/* The math kernel: a small TeX-subset parser and box layout for M7.
 *
 * The parser covers the commands the M7 examples use: atoms, groups, scripts,
 * \frac, \sqrt, \left...\right, \sum/\int/\prod and matrix environments.
 * Layout is device independent: metrics come from display.c's reference
 * metric until the font module arrives in M3/M7.
 */
#ifndef YAMD_CORE_MATH_H
#define YAMD_CORE_MATH_H

#include <stddef.h>

#include "core/display.h"

typedef enum yamd_math_type {
    YAMD_MATH_ROW = 0,
    YAMD_MATH_SYMBOL,
    YAMD_MATH_FRAC,
    YAMD_MATH_SQRT,
    YAMD_MATH_SCRIPT,
    YAMD_MATH_BIGOP,
    YAMD_MATH_DELIM,
    YAMD_MATH_MATRIX,
    YAMD_MATH_LABEL
} yamd_math_type;

typedef struct yamd_math_node yamd_math_node;

struct yamd_math_node {
    yamd_math_type type;
    char *text;
    yamd_math_node *first_child;
    yamd_math_node *next;
    yamd_math_node *base;
    yamd_math_node *sup;
    yamd_math_node *sub;
    yamd_math_node **cells;
    int rows;
    int cols;
};

typedef struct yamd_math_error {
    int set;
    size_t position;
    const char *message;
} yamd_math_error;

/* Parses a formula. Returns NULL and fills `error` on a syntax error. */
yamd_math_node *yamd_math_parse(const char *tex, size_t len, yamd_math_error *error);
void yamd_math_free(yamd_math_node *node);

/* The `\label{name}` of a formula, or NULL. `\label` produces a node so that
 * the tree records it, but that node has no width: it disappears in layout and
 * the formula keeps its shape. */
const char *yamd_math_label(const yamd_math_node *node);

const char *yamd_math_type_name(yamd_math_type type);

/* A textual tree dump for structural tests. malloc'ed, caller frees. */
char *yamd_math_dump(const yamd_math_node *node);

/* Lays the formula out at the reference font size. The returned tree is
 * malloc'ed and is released with yamd_box_free. */
yamd_box *yamd_math_layout(const yamd_math_node *node);

#endif /* YAMD_CORE_MATH_H */
