#include "core/display.h"

#include "core/utf8.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

yamd_box *yamd_box_new(yamd_box_type type) {
    yamd_box *box = (yamd_box *)calloc(1, sizeof *box);
    if (!box) return NULL;
    box->type = type;
    box->baseline = YAMD_BOX_FONT_SIZE * 0.75;
    return box;
}

yamd_box *yamd_box_text(const char *text) {
    yamd_box *box = yamd_box_new(YAMD_BOX_TEXT);
    size_t len;
    if (!box) return NULL;
    len = text ? strlen(text) : 0;
    box->text = (char *)malloc(len + 1);
    if (!box->text) {
        free(box);
        return NULL;
    }
    if (len) memcpy(box->text, text, len);
    box->text[len] = '\0';
    box->w = yamd_box_text_width(box->text);
    box->h = YAMD_BOX_FONT_SIZE;
    box->baseline = YAMD_BOX_FONT_SIZE * 0.75;
    return box;
}

yamd_box *yamd_box_rule(double width, double thickness) {
    yamd_box *box = yamd_box_new(YAMD_BOX_RULE);
    if (!box) return NULL;
    box->w = width;
    box->h = thickness;
    box->baseline = 0.0;
    return box;
}

void yamd_box_append(yamd_box *parent, yamd_box *child) {
    if (!parent || !child) return;
    child->next = NULL;
    if (!parent->first_child) {
        parent->first_child = child;
        parent->last_child = child;
        return;
    }
    parent->last_child->next = child;
    parent->last_child = child;
}

void yamd_box_free(yamd_box *box) {
    while (box) {
        yamd_box *next = box->next;
        yamd_box_free(box->first_child);
        free(box->text);
        free(box->alt);
        free(box->route);
        free(box);
        box = next;
    }
}

double yamd_box_text_width(const char *text) {
    size_t len, i = 0;
    double width = 0.0;
    if (!text) return 0.0;
    len = strlen(text);
    while (i < len) {
        uint32_t cp = 0;
        int n = yamd_utf8_decode(text, len, i, &cp);
        if (n <= 0) n = 1;
        if (cp == ' ') width += 4.0;
        else if (cp < 0x80) width += 8.0;
        else width += 16.0;
        i += (size_t)n;
    }
    return width;
}

const char *yamd_box_type_name(yamd_box_type type) {
    switch (type) {
    case YAMD_BOX_ROW: return "row";
    case YAMD_BOX_TEXT: return "text";
    case YAMD_BOX_RULE: return "rule";
    case YAMD_BOX_FRAC: return "frac";
    case YAMD_BOX_SQRT: return "sqrt";
    case YAMD_BOX_SCRIPT: return "script";
    case YAMD_BOX_BIGOP: return "bigop";
    case YAMD_BOX_DELIM: return "delim";
    case YAMD_BOX_MATRIX: return "matrix";
    case YAMD_BOX_CANVAS: return "canvas";
    case YAMD_BOX_IMAGE: return "image";
    case YAMD_BOX_CHECKBOX: return "checkbox";
    case YAMD_BOX_DIAGRAM_NODE: return "diagram_node";
    case YAMD_BOX_DIAGRAM_EDGE: return "diagram_edge";
    case YAMD_BOX_DIAGRAM_ACTOR: return "diagram_actor";
    case YAMD_BOX_DIAGRAM_MESSAGE: return "diagram_message";
    case YAMD_BOX_DIAGRAM_ACTIVATION: return "diagram_activation";
    case YAMD_BOX_DIAGRAM_GROUP: return "diagram_group";
    case YAMD_BOX_COLUMN: return "column";
    case YAMD_BOX_BLOCK: return "block";
    case YAMD_BOX_LINE: return "line";
    case YAMD_BOX_RUN: return "run";
    case YAMD_BOX_FRAME: return "bbox";
    case YAMD_BOX_LINE_SEG: return "line_seg";
    default: return "?";
    }
}

const char *yamd_box_role_name(yamd_box_role role) {
    switch (role) {
    case YAMD_BOX_ROLE_NONE: return "none";
    case YAMD_BOX_ROLE_PARAGRAPH: return "paragraph";
    case YAMD_BOX_ROLE_HEADING: return "heading";
    case YAMD_BOX_ROLE_QUOTE: return "quote";
    case YAMD_BOX_ROLE_LIST: return "list";
    case YAMD_BOX_ROLE_ITEM: return "item";
    case YAMD_BOX_ROLE_CODE: return "code";
    case YAMD_BOX_ROLE_TABLE: return "table";
    case YAMD_BOX_ROLE_TABLE_HEAD: return "table-head";
    case YAMD_BOX_ROLE_TABLE_ROW: return "table-row";
    case YAMD_BOX_ROLE_TABLE_CELL: return "table-cell";
    case YAMD_BOX_ROLE_RULE: return "rule";
    case YAMD_BOX_ROLE_ERROR: return "error";
    default: return "?";
    }
}

typedef struct snapshot_buf {
    char *data;
    size_t len;
    size_t cap;
} snapshot_buf;

static int snapshot_append(snapshot_buf *buf, const char *text) {
    size_t n = strlen(text);
    if (buf->len + n + 1 > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 512;
        char *grown;
        while (cap < buf->len + n + 1) cap *= 2;
        grown = (char *)realloc(buf->data, cap);
        if (!grown) return 0;
        buf->data = grown;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, text, n);
    buf->len += n;
    buf->data[buf->len] = '\0';
    return 1;
}

static int snapshot_printf(snapshot_buf *buf, const char *fmt, ...) {
    char line[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    return snapshot_append(buf, line);
}

static void snapshot_walk(const yamd_box *box, snapshot_buf *buf, int depth, double origin_x,
                          double origin_y) {
    int i;
    double x = origin_x + box->x;
    double y = origin_y + box->y;
    for (i = 0; i < depth; i++) snapshot_append(buf, "  ");
    snapshot_printf(buf, "%s %.1f %.1f %.1f %.1f", yamd_box_type_name(box->type), x, y, box->w,
                    box->h);
    /* The role is part of the tree, so it is part of the snapshot: two themes
     * that produced the same geometry but different roles would be a layout
     * change hiding from a geometry-only comparison. */
    if (box->role != YAMD_BOX_ROLE_NONE) {
        snapshot_printf(buf, " [%s]", yamd_box_role_name(box->role));
    }
    if (box->type == YAMD_BOX_LINE_SEG) {
        snapshot_printf(buf, " dir=%d", box->checked);
    }
    if (box->text) {
        const char *p;
        snapshot_append(buf, " \"");
        for (p = box->text; *p; p++) {
            if (*p == '\n') snapshot_append(buf, "\\n");
            else if (*p == '\r') snapshot_append(buf, "\\r");
            else if (*p == '"') snapshot_append(buf, "\\\"");
            else {
                char c[2];
                c[0] = *p;
                c[1] = '\0';
                snapshot_append(buf, c);
            }
        }
        snapshot_append(buf, "\"");
    }
    snapshot_append(buf, "\n");
    {
        const yamd_box *child;
        for (child = box->first_child; child; child = child->next) {
            snapshot_walk(child, buf, depth + 1, x, y);
        }
    }
}

char *yamd_box_snapshot(const yamd_box *box) {
    snapshot_buf buf;
    if (!box) return NULL;
    memset(&buf, 0, sizeof buf);
    snapshot_walk(box, &buf, 0, 0.0, 0.0);
    return buf.data;
}
