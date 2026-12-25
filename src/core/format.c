#include "core/format.h"

#include "core/md.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Parses the document the way the rendered view does: Typora's dialect, and
 * only the blocks now - a command costs one block parse on a source of any
 * size, not a whole-document inline parse. Returns the tree, or NULL. */
static yamd_md_document *fmt_parse(const yamd_doc *doc, const char **src_out, size_t *len_out) {
    yamd_md_options options;
    yamd_md_document *md;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(yamd_doc_text(doc), doc->len, &options);
    if (!md) return NULL;
    if (src_out || len_out) {
        size_t len = 0;
        const char *src = yamd_md_source(md, &len);
        if (src_out) *src_out = src;
        if (len_out) *len_out = len;
    }
    return md;
}

/* The top-level block whose range holds `offset` (the same binary search the
 * views use: blocks are ordered and do not overlap). */
static yamd_md_node *fmt_block_at(yamd_md_document *md, size_t offset, size_t *start,
                                  size_t *end) {
    int lo = 0, hi, count = yamd_md_block_count(md);

    if (count <= 0) return NULL;
    hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        size_t s = 0, e = 0;
        yamd_md_node *node = yamd_md_block_at(md, mid, &s, &e);
        if (!node) return NULL;
        if (offset < s) hi = mid;
        else if (offset >= e && mid + 1 < count) lo = mid + 1;
        else {
            if (start) *start = s;
            if (end) *end = e;
            return node;
        }
    }
    return NULL;
}

/* The leaf block that owns `offset`: the paragraph or heading a caret inside a
 * list item or a quotation belongs to, or the table cell a caret inside a
 * table belongs to. A cell is a leaf whose inlines are deferred like a
 * paragraph's; ensure_inlines parses it on its own (md_parse_leaf_inlines).
 * Code blocks and HTML blocks are not leaves of this kind and get no inline
 * command. */
static yamd_md_node *fmt_leaf_block(yamd_md_node *node, size_t offset) {
    yamd_md_node *child;

    if (!node) return NULL;
    if (offset < node->start || offset > node->end) return NULL;
    for (child = node->first_child; child; child = child->next) {
        if (child->start <= offset && offset <= child->end) {
            yamd_md_node *hit = fmt_leaf_block(child, offset);
            if (hit) return hit;
        }
    }
    if (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING ||
        node->type == YAMD_MD_TABLE_CELL)
        return node;
    return NULL;
}

/* The innermost node of `type` that contains the selection [a, b), or the caret
 * `a` when collapsed. Post-order: a nested strong inside a strong answers
 * first. In the rendered view a caret anywhere in the node's range - including
 * a boundary - is the expanded state, so the same containment is used here. */
static const yamd_md_node *fmt_find_style(const yamd_md_node *node, yamd_md_type type, size_t a,
                                          size_t b, int collapsed) {
    const yamd_md_node *child;

    if (!node) return NULL;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *hit = fmt_find_style(child, type, a, b, collapsed);
        if (hit) return hit;
    }
    if (node->type != type) return NULL;
    if (collapsed) return (a >= node->start && a <= node->end) ? node : NULL;
    return (node->start <= a && b <= node->end) ? node : NULL;
}

/* The byte offsets of a styled node's content, between its opening and closing
 * delimiters. For an emphasis-like node the children already say where the
 * content is (they start after the marker and end before the closer), which
 * also handles nested markers like `***x***`. A code span is a leaf: its ticks
 * are counted from the source, and CommonMark's one-space padding rule is
 * reversed so the content bounds are what the reader sees. */
static int fmt_style_bounds(const yamd_md_node *node, yamd_md_type type, const char *src,
                            size_t len, size_t *cs_out, size_t *ce_out) {
    size_t cs, ce;

    if (!node || !src || node->end > len) return 0;
    if (type == YAMD_MD_CODE) {
        size_t ticks = 0, inner;
        while (node->start + ticks < node->end && src[node->start + ticks] == '`') ticks++;
        if (ticks == 0 || node->end < node->start + 2 * ticks) return 0;
        cs = node->start + ticks;
        ce = node->end - ticks;
        inner = ce - cs;
        if (inner >= 2 && src[cs] == ' ' && src[ce - 1] == ' ') {
            size_t k;
            int all_space = 1;
            for (k = cs + 1; k < ce - 1; k++) {
                if (src[k] != ' ') {
                    all_space = 0;
                    break;
                }
            }
            if (!all_space) {
                cs++;
                ce--;
            }
        }
        *cs_out = cs;
        *ce_out = ce;
        return 1;
    }
    if (node->first_child && node->last_child) {
        cs = node->first_child->start;
        ce = node->last_child->end;
        if (cs > node->start && ce < node->end && cs <= ce) {
            *cs_out = cs;
            *ce_out = ce;
            return 1;
        }
    }
    {
        size_t want = (type == YAMD_MD_STRONG || type == YAMD_MD_DEL) ? 2 : 1;
        if (node->end < node->start + 2 * want) return 0;
        *cs_out = node->start + want;
        *ce_out = node->end - want;
        return 1;
    }
}

/* Maps a byte offset through the removal of a node's two delimiters. */
static size_t fmt_map_removed(size_t x, size_t start, size_t cs, size_t ce, size_t end) {
    size_t open_len = cs - start;
    size_t close_len = end - ce;
    if (x <= start) return x;
    if (x < cs) return start;
    if (x <= ce) return x - open_len;
    if (x < end) return ce - open_len;
    return x - open_len - close_len;
}

/* Removes the delimiters of a styled node, keeping the reader's caret and
 * selection on the same content. One undo step. */
static int fmt_unwrap(yamd_doc *doc, const yamd_md_node *node, yamd_md_type type, const char *src,
                      size_t len, int own_txn) {
    size_t cs = 0, ce = 0, open_len, close_len;
    size_t old_caret = doc->caret, old_anchor = doc->anchor;
    int ok;

    if (!fmt_style_bounds(node, type, src, len, &cs, &ce)) return 0;
    open_len = cs - node->start;
    close_len = node->end - ce;
    if (open_len == 0 && close_len == 0) return 0;
    if (own_txn) yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, ce, node->end, NULL, 0);
    if (ok && open_len > 0) ok = yamd_doc_replace(doc, node->start, cs, NULL, 0);
    if (ok && own_txn) {
        doc->caret = fmt_map_removed(old_caret, node->start, cs, ce, node->end);
        doc->anchor = fmt_map_removed(old_anchor, node->start, cs, ce, node->end);
    }
    if (own_txn) yamd_doc_end_transaction(doc);
    return ok;
}

/* Longest run of `ch` in [a, b): how many backticks a code fence needs. */
static size_t fmt_longest_run(const char *src, size_t a, size_t b, char ch) {
    size_t i, run = 0, best = 0;
    for (i = a; i < b; i++) {
        if (src[i] == ch) {
            run++;
            if (run > best) best = run;
        } else {
            run = 0;
        }
    }
    return best;
}

/* Inserts a pair around the selection, or at the collapsed caret. For code the
 * fence is one backtick longer than the longest run in the content, and one
 * padding space is added on both sides when the content touches a backtick or
 * a space - CommonMark's rule for spelling such a span. */
static int fmt_wrap(yamd_doc *doc, const char *src, size_t a, size_t b, int collapsed,
                    yamd_format_inline kind, int own_txn, size_t *open_len_out,
                    size_t *close_len_out) {
    const char *open = "", *close = "";
    size_t open_len = 0, close_len = 0;
    char *heap_open = NULL, *heap_close = NULL;
    int ok;

    if (kind == YAMD_FORMAT_BOLD) {
        open = "**";
        close = "**";
        open_len = close_len = 2;
    } else if (kind == YAMD_FORMAT_ITALIC) {
        open = "*";
        close = "*";
        open_len = close_len = 1;
    } else if (kind == YAMD_FORMAT_STRIKE) {
        open = "~~";
        close = "~~";
        open_len = close_len = 2;
    } else if (kind == YAMD_FORMAT_UNDERLINE) {
        open = "<u>";
        close = "</u>";
        open_len = 3;
        close_len = 4;
    } else if (kind == YAMD_FORMAT_CODE) {
        size_t ticks = collapsed ? 1 : fmt_longest_run(src, a, b, '`') + 1;
        size_t i, cap;
        int pad = 0;
        if (!collapsed && b > a) {
            int all_space = 1;
            int edge_space = (src[a] == ' ' || src[b - 1] == ' ');
            for (i = a; i < b; i++) {
                if (src[i] != ' ') {
                    all_space = 0;
                    break;
                }
            }
            if (src[a] == '`' || src[b - 1] == '`' || (edge_space && !all_space)) pad = 1;
        }
        cap = ticks + (pad ? 1 : 0) + 1;
        heap_open = (char *)malloc(cap);
        heap_close = (char *)malloc(cap);
        if (!heap_open || !heap_close) {
            free(heap_open);
            free(heap_close);
            return 0;
        }
        memset(heap_open, '`', ticks);
        memset(heap_close, '`', ticks);
        open_len = ticks;
        close_len = ticks;
        if (pad) {
            heap_open[open_len++] = ' ';
            memmove(heap_close + 1, heap_close, ticks);
            heap_close[0] = ' ';
            close_len++;
        }
        heap_open[open_len] = '\0';
        heap_close[close_len] = '\0';
        open = heap_open;
        close = heap_close;
    } else {
        return 0;
    }

    if (open_len_out) *open_len_out = open_len;
    if (close_len_out) *close_len_out = close_len;
    if (collapsed) {
        char pair[80];
        size_t pair_len = open_len + close_len;
        if (pair_len >= sizeof pair) {
            free(heap_open);
            free(heap_close);
            return 0;
        }
        memcpy(pair, open, open_len);
        memcpy(pair + open_len, close, close_len);
        ok = yamd_doc_replace(doc, a, a, pair, pair_len);
        if (ok) doc->caret = doc->anchor = a + open_len;
    } else {
        if (own_txn) yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, b, b, close, close_len);
        if (ok) ok = yamd_doc_replace(doc, a, a, open, open_len);
        if (ok && own_txn) {
            /* The selection stays on the content, now inside the markers:
             * pressing the same shortcut again finds the node and removes it. */
            doc->anchor = a + open_len;
            doc->caret = b + open_len;
        }
        if (own_txn) yamd_doc_end_transaction(doc);
    }
    free(heap_open);
    free(heap_close);
    return ok;
}

/* A collapsed caret between the two halves of an empty pair we inserted is the
 * one case the tree cannot answer: empty emphasis is not a node. Checked in the
 * source, with exact runs so `**|**` is two stars for bold and not one for
 * italic. */
static int fmt_remove_empty(yamd_doc *doc, const char *src, size_t len, size_t at,
                            yamd_format_inline kind) {
    char ch = kind == YAMD_FORMAT_CODE ? '`' : (kind == YAMD_FORMAT_STRIKE ? '~' : '*');
    size_t want = (kind == YAMD_FORMAT_BOLD || kind == YAMD_FORMAT_STRIKE) ? 2 : 1;
    size_t before = 0, after = 0;
    int ok;

    if (at > len) return 0;
    while (before < at && src[at - 1 - before] == ch) before++;
    while (at + after < len && src[at + after] == ch) after++;
    if (before != want || after != want) return 0;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, at, at + after, NULL, 0);
    if (ok) ok = yamd_doc_replace(doc, at - before, at, NULL, 0);
    if (ok) doc->caret = doc->anchor = at - before;
    yamd_doc_end_transaction(doc);
    return ok;
}

/* One table cell touched by a selection, with the byte range of the cell's
 * text that the selection covers (clamped to the cell's trimmed source range,
 * so pipes and spaces between cells are never part of a piece). */
typedef struct fmt_piece {
    yamd_md_node *leaf;
    size_t a, b;
} fmt_piece;

static int fmt_piece_push(fmt_piece **list, size_t *count, size_t *cap, yamd_md_node *leaf,
                          size_t a, size_t b) {
    if (*count == *cap) {
        size_t next = *cap ? *cap * 2 : 8;
        fmt_piece *grown = (fmt_piece *)realloc(*list, next * sizeof *grown);
        if (!grown) return 0;
        *list = grown;
        *cap = next;
    }
    (*list)[*count].leaf = leaf;
    (*list)[*count].a = a;
    (*list)[*count].b = b;
    (*count)++;
    return 1;
}

/* Collects the cells under `node` (a table) that the selection [a, b) touches,
 * in document order. A cell is a leaf; the recursion stops there. Cells whose
 * text range does not overlap the selection (an empty cell, or a selection
 * sitting on the pipes) contribute no piece. */
static int fmt_collect_cells(yamd_md_node *node, size_t a, size_t b, fmt_piece **list,
                             size_t *count, size_t *cap) {
    yamd_md_node *child;
    if (!node || node->end <= a || node->start >= b) return 1;
    if (node->type == YAMD_MD_TABLE_CELL) {
        size_t pa = a > node->start ? a : node->start;
        size_t pb = b < node->end ? b : node->end;
        return pa < pb ? fmt_piece_push(list, count, cap, node, pa, pb) : 1;
    }
    for (child = node->first_child; child; child = child->next) {
        if (!fmt_collect_cells(child, a, b, list, count, cap)) return 0;
    }
    return 1;
}

/* Maps a byte offset through wrapping the piece [a, b] with `open_len` bytes
 * before it and `close_len` bytes after it. Positions inside the selection
 * (including its two ends) stay on the content inside the markers; positions
 * after it shift past both markers. */
static size_t fmt_map_wrap(size_t x, size_t a, size_t b, size_t open_len, size_t close_len) {
    if (x < a) return x;
    if (x <= b) return x + open_len;
    return x + open_len + close_len;
}

/* A selection spanning several cells of one table toggles each cell's selected
 * text in place. The cells are independent leaves, so a single wrap around the
 * whole source range would put markers on the pipes; instead each piece gets
 * its own pair inside its cell. When every piece is already inside a style of
 * that kind all of them are unwrapped; otherwise only the unstyled pieces are
 * wrapped, so a mixed selection ends up uniformly styled. All edits are made
 * right-to-left so the earlier pieces keep their original offsets, in one
 * transaction, and the selection is mapped onto the new source. Returns 1 when
 * the document changed. */
static int fmt_toggle_cells(yamd_doc *doc, yamd_md_document *md, yamd_md_node *table,
                            const char *src, size_t len, size_t a, size_t b,
                            yamd_format_inline kind, yamd_md_type type) {
    fmt_piece *pieces = NULL;
    const yamd_md_node **nodes = NULL;
    size_t count = 0, cap = 0, i, na = a, nb = b;
    int all_styled = 1, started = 0, any_edit = 0, ok = 1;
    int forward = doc->caret >= doc->anchor;

    if (!fmt_collect_cells(table, a, b, &pieces, &count, &cap)) {
        free(pieces);
        return 0;
    }
    if (count == 0) {
        free(pieces);
        return 0;
    }
    nodes = (const yamd_md_node **)calloc(count, sizeof *nodes);
    if (!nodes) {
        free(pieces);
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (yamd_md_ensure_inlines(md, pieces[i].leaf) != 0) {
            free(nodes);
            free(pieces);
            return 0;
        }
        nodes[i] = fmt_find_style(pieces[i].leaf, type, pieces[i].a, pieces[i].b, 0);
        if (!nodes[i]) all_styled = 0;
    }

    if (all_styled) {
        for (i = count; i-- > 0;) {
            size_t cs = 0, ce = 0;
            if (!fmt_style_bounds(nodes[i], type, src, len, &cs, &ce)) {
                ok = 0;
                break;
            }
            if (!started) {
                yamd_doc_begin_transaction(doc);
                started = 1;
            }
            if (!fmt_unwrap(doc, nodes[i], type, src, len, 0)) {
                ok = 0;
                break;
            }
            any_edit = 1;
            na = fmt_map_removed(na, nodes[i]->start, cs, ce, nodes[i]->end);
            nb = fmt_map_removed(nb, nodes[i]->start, cs, ce, nodes[i]->end);
        }
    } else {
        for (i = count; i-- > 0;) {
            size_t open_len = 0, close_len = 0;
            if (nodes[i]) continue;
            if (!started) {
                yamd_doc_begin_transaction(doc);
                started = 1;
            }
            if (!fmt_wrap(doc, src, pieces[i].a, pieces[i].b, 0, kind, 0, &open_len,
                          &close_len)) {
                ok = 0;
                break;
            }
            any_edit = 1;
            na = fmt_map_wrap(na, pieces[i].a, pieces[i].b, open_len, close_len);
            nb = fmt_map_wrap(nb, pieces[i].a, pieces[i].b, open_len, close_len);
        }
    }
    if (started) {
        if (any_edit) {
            if (forward) {
                doc->anchor = na;
                doc->caret = nb;
            } else {
                doc->anchor = nb;
                doc->caret = na;
            }
        }
        yamd_doc_end_transaction(doc);
    }
    free(nodes);
    free(pieces);
    return any_edit && ok;
}

static int fmt_toggle_underline(yamd_doc *doc);

int yamd_format_toggle_inline(yamd_doc *doc, yamd_format_inline kind) {
    if (kind == YAMD_FORMAT_UNDERLINE) return fmt_toggle_underline(doc);
    yamd_md_document *md;
    const char *src = NULL;
    size_t len = 0, a = 0, b = 0, bs = 0, be = 0;
    yamd_md_node *top, *leaf;
    const yamd_md_node *node;
    yamd_md_type type;
    int collapsed, changed = 0;

    if (!doc) return 0;
    switch (kind) {
    case YAMD_FORMAT_BOLD: type = YAMD_MD_STRONG; break;
    case YAMD_FORMAT_ITALIC: type = YAMD_MD_EMPH; break;
    case YAMD_FORMAT_STRIKE: type = YAMD_MD_DEL; break;
    case YAMD_FORMAT_CODE: type = YAMD_MD_CODE; break;
    default: return 0;
    }
    collapsed = !yamd_doc_selection(doc, &a, &b);
    if (collapsed) a = b = doc->caret;
    md = fmt_parse(doc, &src, &len);
    if (!md) return 0;
    top = fmt_block_at(md, a, &bs, &be);
    if (!top) goto done;
    if (!collapsed && b > be) goto done;
    /* A selection inside a table may span several cells: each cell is a leaf
     * of its own, so the batch path toggles every cell's selected text instead
     * of wrapping across the pipes. */
    if (!collapsed && top->type == YAMD_MD_TABLE) {
        changed = fmt_toggle_cells(doc, md, top, src, len, a, b, kind, type);
        goto done;
    }
    leaf = fmt_leaf_block(top, a);
    if (!leaf) goto done;
    /* A selection outside a table must lie in one leaf block: wrapping across
     * blocks (or across a list item or quote paragraph boundary) would put
     * markers around structure instead of text. */
    if (a < leaf->start || b > leaf->end) goto done;
    if (yamd_md_ensure_inlines(md, leaf) != 0) goto done;

    if (collapsed && kind == YAMD_FORMAT_BOLD) {
        size_t cs = 0, ce = 0;
        if (doc->pending_bold) {
            /* Pressing Ctrl+B again disarms bold input without touching text. */
            doc->pending_bold = 0;
            changed = 1;
            goto done;
        }
        doc->pending_bold = 0;
        if (fmt_remove_empty(doc, src, len, a, kind)) {
            changed = 1;
            goto done;
        }
        /* Only a caret inside the bold content unwraps it; a caret right next
         * to `**` (at node->start / node->end) must not tear the word apart. */
        node = fmt_find_style(leaf, type, a, b, 1);
        if (node && fmt_style_bounds(node, type, src, len, &cs, &ce) && a >= cs && a <= ce) {
            changed = fmt_unwrap(doc, node, type, src, len, 1);
        } else {
            doc->pending_bold = 1;
            changed = 1;
        }
        goto done;
    }
    if (collapsed && fmt_remove_empty(doc, src, len, a, kind)) {
        changed = 1;
        goto done;
    }
    node = fmt_find_style(leaf, type, a, b, collapsed);
    if (node) {
        changed = fmt_unwrap(doc, node, type, src, len, 1);
    } else {
        changed = fmt_wrap(doc, src, a, b, collapsed, kind, 1, NULL, NULL);
    }
done:
    yamd_md_free(md);
    return changed;
}

int yamd_format_insert_text(yamd_doc *doc, const char *text, size_t len) {
    size_t start;
    char *buf;
    int ok;

    if (!doc || (!text && len)) return 0;
    if (!doc->pending_bold) return yamd_doc_insert(doc, text, len);
    doc->pending_bold = 0;
    if (len == 0) return 1;
    start = doc->caret < doc->anchor ? doc->caret : doc->anchor;
    buf = (char *)malloc(len + 5);
    if (!buf) return 0;
    buf[0] = '*';
    buf[1] = '*';
    memcpy(buf + 2, text, len);
    buf[len + 2] = '*';
    buf[len + 3] = '*';
    buf[len + 4] = '\0';
    ok = yamd_doc_insert(doc, buf, len + 4);
    free(buf);
    if (ok) doc->caret = doc->anchor = start + 2 + len;
    return ok;
}

/* The address part of an inline link `[text](url)`: the bytes between the
 * parentheses, which is where the caret goes after the label or where an edit
 * starts. A reference link or an autolink has no parenthesised address; returns
 * 0 for those. `label_end` comes from the last child (the label's last inline
 * piece) so nested emphasis/code inside the label is fine; an empty label has
 * no children and is one byte after the opening bracket. */
static int fmt_link_url(const yamd_md_node *node, const char *src, size_t len, size_t *us_out,
                        size_t *ue_out) {
    size_t label_end, us, ue;

    if (!node || !src || node->end > len || node->start >= node->end) return 0;
    if (src[node->start] != '[') return 0;
    if (node->last_child && node->last_child->end > node->start)
        label_end = node->last_child->end;
    else
        label_end = node->start + 1;
    if (label_end + 2 >= node->end) return 0;
    if (src[label_end] != ']' || src[label_end + 1] != '(') return 0;
    if (src[node->end - 1] != ')') return 0;
    us = label_end + 2;
    ue = node->end - 1;
    if (us > ue) return 0;
    *us_out = us;
    *ue_out = ue;
    return 1;
}

int yamd_format_link(yamd_doc *doc) {
    yamd_md_document *md;
    const char *src = NULL;
    size_t len = 0, a = 0, b = 0, bs = 0, be = 0;
    yamd_md_node *top, *leaf;
    const yamd_md_node *link;
    int collapsed, changed = 0;

    if (!doc) return 0;
    collapsed = !yamd_doc_selection(doc, &a, &b);
    if (collapsed) a = b = doc->caret;
    md = fmt_parse(doc, &src, &len);
    if (!md) return 0;
    top = fmt_block_at(md, a, &bs, &be);
    if (!top) goto done;
    if (!collapsed && b > be) goto done;
    leaf = fmt_leaf_block(top, a);
    if (!leaf) goto done;
    if (a < leaf->start || b > leaf->end) goto done;
    if (yamd_md_ensure_inlines(md, leaf) != 0) goto done;

    link = fmt_find_style(leaf, YAMD_MD_LINK, a, b, collapsed);
    if (link) {
        size_t us = 0, ue = 0;
        if (!fmt_link_url(link, src, len, &us, &ue)) goto done;
        /* Editing the link: put the selection on the address part (a caret
         * between the parentheses when the address is empty). */
        doc->anchor = us;
        doc->caret = ue;
        changed = 1;
        goto done;
    }
    if (collapsed) {
        yamd_doc_begin_transaction(doc);
        if (yamd_doc_replace(doc, a, a, "[]()", 4)) {
            doc->caret = doc->anchor = a + 1; /* between the brackets */
            changed = 1;
        }
        yamd_doc_end_transaction(doc);
    } else {
        yamd_doc_begin_transaction(doc);
        if (yamd_doc_replace(doc, b, b, "]()", 3) &&
            yamd_doc_replace(doc, a, a, "[", 1)) {
            /* `]` lands at b+1, `(` at b+2, `)` at b+3: the caret goes between
             * the parentheses, at b+3. */
            doc->caret = doc->anchor = b + 3;
            changed = 1;
        }
        yamd_doc_end_transaction(doc);
    }
done:
    yamd_md_free(md);
    return changed;
}

/* Maps an offset across a block-prefix replacement: content bytes move by the
 * difference in marker length; a caret that sat inside the old marker lands
 * after the new one. */
static size_t fmt_map_prefix(size_t x, size_t start, size_t old_len, size_t new_len,
                             size_t new_total) {
    long delta = (long)new_len - (long)old_len;
    long res;
    if (x < start) res = (long)x;
    else if (old_len > 0 && x < start + old_len) res = (long)start + (long)new_len;
    else res = (long)x + delta;
    if (res < 0) res = 0;
    if ((size_t)res > new_total) res = (long)new_total;
    return (size_t)res;
}

int yamd_format_heading(yamd_doc *doc, int level) {
    yamd_md_document *md;
    yamd_md_node *block;
    size_t bs = 0, be = 0, start, old_len, new_len = 0;
    size_t old_caret, old_anchor;
    char prefix[8] = "";
    int current, empty_doc = 0;

    if (!doc || level < 0 || level > 6) return 0;
    md = fmt_parse(doc, NULL, NULL);
    if (!md) return 0;
    block = fmt_block_at(md, doc->caret, &bs, &be);
    if (!block) {
        /* A new document (or one holding only blank lines) has no block for the
         * caret to sit in, yet making its first line a heading is exactly what
         * the command is for. The marker goes at the start of the caret's line
         * and the line becomes the heading. */
        if (level == 0 || yamd_md_block_count(md) != 0 || doc->caret != doc->anchor) {
            yamd_md_free(md);
            return 0;
        }
        empty_doc = 1;
    } else if (block->type != YAMD_MD_PARAGRAPH && block->type != YAMD_MD_HEADING) {
        yamd_md_free(md);
        return 0;
    }
    current = empty_doc ? 0 : (block->type == YAMD_MD_HEADING ? block->level : 0);
    if (current == level) {
        yamd_md_free(md);
        return 0;
    }
    if (empty_doc) {
        const char *text = yamd_doc_text(doc);
        size_t ls = doc->caret < doc->len ? doc->caret : doc->len;
        while (ls > 0 && text && text[ls - 1] != '\n' && text[ls - 1] != '\r') ls--;
        start = ls;
        old_len = 0;
    } else {
        start = block->start;
        old_len = block->type == YAMD_MD_HEADING && block->content_start >= block->start &&
                          block->content_start <= block->end
                      ? block->content_start - block->start
                      : 0;
    }
    if (level > 0) {
        int i;
        for (i = 0; i < level; i++) prefix[new_len++] = '#';
        prefix[new_len++] = ' ';
    }
    old_caret = doc->caret;
    old_anchor = doc->anchor;
    yamd_doc_begin_transaction(doc);
    if (yamd_doc_replace(doc, start, start + old_len, prefix, new_len)) {
        doc->caret = fmt_map_prefix(old_caret, start, old_len, new_len, doc->len);
        doc->anchor = fmt_map_prefix(old_anchor, start, old_len, new_len, doc->len);
        yamd_doc_end_transaction(doc);
        yamd_md_free(md);
        return 1;
    }
    yamd_doc_end_transaction(doc);
    yamd_md_free(md);
    return 0;
}

/* ---- Typora default block/selection commands (docs/03 §3.8.1) ---- */

static void fmt_line_span(const char *src, size_t len, size_t a, size_t b, size_t *ls_out,
                          size_t *le_out) {
    size_t lo = a < b ? a : b, hi = a < b ? b : a, ls, le;
    if (lo > len) lo = len;
    if (hi > len) hi = len;
    ls = lo;
    while (ls > 0 && src[ls - 1] != '\n') ls--;
    if (hi > lo && src[hi - 1] == '\n') {
        le = hi;
    } else {
        le = hi;
        while (le < len && src[le] != '\n') le++;
        if (le < len) le++;
    }
    *ls_out = ls;
    *le_out = le;
}

static int fmt_is_u_tag(const char *src, size_t at, size_t end, size_t *tag_len) {
    if (at + 3 <= end && memcmp(src + at, "<u>", 3) == 0) {
        *tag_len = 3;
        return 1;
    }
    if (at + 4 <= end && memcmp(src + at, "</u>", 4) == 0) {
        *tag_len = 4;
        return 1;
    }
    return 0;
}

static int fmt_toggle_underline(yamd_doc *doc) {
    const char *src = yamd_doc_text(doc);
    size_t len = doc->len, a, b, pos = 0, sp = 0, stack[128];
    size_t best_s = SIZE_MAX, best_cs = 0, best_ce = 0, best_e = 0, cs, ce;
    int collapsed = !yamd_doc_selection(doc, &a, &b), ok;
    size_t old_caret = doc->caret, old_anchor = doc->anchor;

    if (!src) return 0;
    if (collapsed) a = b = doc->caret;
    while (pos < len) {
        size_t tl;
        if (fmt_is_u_tag(src, pos, len, &tl)) {
            if (tl == 3) {
                if (sp < 128) stack[sp++] = pos;
            } else if (sp > 0) {
                size_t op = stack[--sp], os_cs = op + 3, os_ce = pos, os_e = pos + 4;
                if (os_cs <= a && b <= os_ce &&
                    (best_s == SIZE_MAX || os_e - op < best_e - best_s)) {
                    best_s = op;
                    best_cs = os_cs;
                    best_ce = os_ce;
                    best_e = os_e;
                }
            }
            pos += tl;
            continue;
        }
        pos++;
    }
    doc->pending_bold = 0;
    if (best_s == SIZE_MAX)
        return fmt_wrap(doc, src, a, b, collapsed, YAMD_FORMAT_UNDERLINE, 1, NULL, NULL);
    cs = best_cs;
    ce = best_ce;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, ce, best_e, NULL, 0);
    if (ok) ok = yamd_doc_replace(doc, best_s, cs, NULL, 0);
    if (ok) {
        doc->caret = fmt_map_removed(old_caret, best_s, cs, ce, best_e);
        doc->anchor = fmt_map_removed(old_anchor, best_s, cs, ce, best_e);
    }
    yamd_doc_end_transaction(doc);
    return ok;
}

/* How many bytes of an existing list marker (plus its following spaces) sit at
 * `m`; 0 when the line does not start a list marker of `ordered`'s kind.
 * `any_list` also matches the other list kind for marker replacement. */
static size_t fmt_list_marker_at(const char *src, size_t m, size_t lend, int ordered,
                                 int *is_kind) {
    size_t p = m;
    if (ordered) {
        while (p < lend && src[p] >= '0' && src[p] <= '9') p++;
        if (p == m || p >= lend || (src[p] != '.' && src[p] != ')')) {
            if (is_kind) *is_kind = 0;
            return 0;
        }
        p++;
    } else {
        if (src[p] != '-' && src[p] != '*' && src[p] != '+') {
            if (is_kind) *is_kind = 0;
            return 0;
        }
        p++;
    }
    if (p < lend && src[p] == ' ') p++;
    else if (is_kind) {
        *is_kind = 0;
        return 0;
    }
    if (is_kind) *is_kind = 1;
    return p - m;
}

static int fmt_line_list_op(yamd_doc *doc, int ordered) {
    const char *src = yamd_doc_text(doc);
    size_t len = doc->len, a, b, ls, le, seg_len, pos, out = 0, cap;
    char *buf;
    int all_target = 1, changed, forward = doc->caret >= doc->anchor;

    if (!src) return 0;
    if (!yamd_doc_selection(doc, &a, &b)) a = b = doc->caret;
    fmt_line_span(src, len, a, b, &ls, &le);
    if (le < ls) return 0;
    seg_len = le - ls;
    pos = 0;
    while (pos < seg_len) {
        size_t lend = pos, m;
        int kind_ok = 0;
        while (lend < seg_len && src[ls + lend] != '\n') lend++;
        m = pos;
        while (m < lend && (src[ls + m] == ' ' || src[ls + m] == '\t')) m++;
        if (m < lend) {
            fmt_list_marker_at(src + ls, m, lend, ordered, &kind_ok);
            if (!kind_ok) all_target = 0;
        }
        pos = lend < seg_len ? lend + 1 : lend;
    }
    cap = seg_len * 2 + 256;
    buf = (char *)malloc(cap);
    if (!buf) return 0;
    pos = 0;
    while (pos < seg_len) {
        size_t lend = pos, eol_end, m, mlen = 0, rest;
        int is_kind = 0;
        while (lend < seg_len && src[ls + lend] != '\n') lend++;
        eol_end = lend < seg_len ? lend + 1 : lend;
        m = pos;
        while (m < lend && (src[ls + m] == ' ' || src[ls + m] == '\t')) m++;
        if (m < lend) {
            mlen = fmt_list_marker_at(src + ls, m, lend, ordered, &is_kind);
            if (!is_kind) {
                int other_kind = 0;
                size_t other_len = fmt_list_marker_at(src + ls, m, lend, !ordered, &other_kind);
                if (other_kind && other_len > 0) mlen = other_len;
                else mlen = 0;
            }
        }
        memcpy(buf + out, src + ls + pos, m - pos);
        out += m - pos;
        if (m < lend && !all_target) {
            if (ordered) {
                buf[out++] = '1';
                buf[out++] = '.';
            } else {
                buf[out++] = '-';
            }
            buf[out++] = ' ';
        }
        rest = (m < lend) ? m + mlen : m;
        memcpy(buf + out, src + ls + rest, eol_end - rest);
        out += eol_end - rest;
        pos = eol_end;
    }
    doc->pending_bold = 0;
    yamd_doc_begin_transaction(doc);
    changed = yamd_doc_replace(doc, ls, le, buf, out);
    if (changed) {
        doc->anchor = forward ? ls : ls + out;
        doc->caret = forward ? ls + out : ls;
    }
    yamd_doc_end_transaction(doc);
    free(buf);
    return changed;
}

int yamd_format_list(yamd_doc *doc, int ordered) {
    if (!doc) return 0;
    return fmt_line_list_op(doc, ordered != 0);
}

int yamd_format_quote(yamd_doc *doc) {
    const char *src = yamd_doc_text(doc);
    size_t len, a, b, ls, le, seg_len, pos, out = 0, cap;
    char *buf;
    int all_q = 1, changed, forward;

    if (!doc || !(src = yamd_doc_text(doc))) return 0;
    len = doc->len;
    if (!yamd_doc_selection(doc, &a, &b)) a = b = doc->caret;
    fmt_line_span(src, len, a, b, &ls, &le);
    seg_len = le - ls;
    pos = 0;
    while (pos < seg_len) {
        size_t lend = pos, m;
        while (lend < seg_len && src[ls + lend] != '\n') lend++;
        m = pos;
        while (m < lend && src[ls + m] == ' ') m++;
        if (m < lend && src[ls + m] != '>') all_q = 0;
        pos = lend < seg_len ? lend + 1 : lend;
    }
    cap = seg_len * 2 + 256;
    buf = (char *)malloc(cap);
    if (!buf) return 0;
    pos = 0;
    while (pos < seg_len) {
        size_t lend = pos, eol_end, m;
        while (lend < seg_len && src[ls + lend] != '\n') lend++;
        eol_end = lend < seg_len ? lend + 1 : lend;
        m = pos;
        while (m < lend && src[ls + m] == ' ') m++;
        if (all_q && m < lend && src[ls + m] == '>') {
            size_t skip = (m + 1 < lend && src[ls + m + 1] == ' ') ? 1 : 0;
            memcpy(buf + out, src + ls + pos, m - pos);
            out += m - pos;
            memcpy(buf + out, src + ls + m + 1 + skip, eol_end - (m + 1 + skip));
            out += eol_end - (m + 1 + skip);
        } else {
            if (m < lend) {
                buf[out++] = '>';
                buf[out++] = ' ';
            }
            memcpy(buf + out, src + ls + pos, eol_end - pos);
            out += eol_end - pos;
        }
        pos = eol_end;
    }
    doc->pending_bold = 0;
    forward = doc->caret >= doc->anchor;
    yamd_doc_begin_transaction(doc);
    changed = yamd_doc_replace(doc, ls, le, buf, out);
    if (changed) {
        doc->anchor = forward ? ls : ls + out;
        doc->caret = forward ? ls + out : ls;
    }
    yamd_doc_end_transaction(doc);
    free(buf);
    return changed;
}

int yamd_format_math_block(yamd_doc *doc) {
    yamd_md_document *md;
    yamd_md_node *block;
    const char *src;
    size_t a, b, bs = 0, be = 0;
    char *buf;
    int ok;

    if (!doc) return 0;
    src = yamd_doc_text(doc);
    if (!src) return 0;
    if (!yamd_doc_selection(doc, &a, &b)) a = b = doc->caret;
    md = fmt_parse(doc, NULL, NULL);
    if (md) {
        block = fmt_block_at(md, doc->caret, &bs, &be);
        if (block && block->type == YAMD_MD_MATH_BLOCK && be <= doc->len) {
            size_t open_nl = bs, cs, inner_s, inner_e;
            while (open_nl < be && src[open_nl] != '\n') open_nl++;
            cs = be;
            while (cs > open_nl && (src[cs - 1] == '\n' || src[cs - 1] == '\r')) cs--;
            while (cs > open_nl && src[cs - 1] != '\n') cs--;
            inner_s = open_nl < be ? open_nl + 1 : bs;
            inner_e = cs;
            while (inner_e > inner_s && (src[inner_e - 1] == '\n' || src[inner_e - 1] == '\r'))
                inner_e--;
            buf = (char *)malloc(inner_e - inner_s + 1);
            if (!buf) {
                yamd_md_free(md);
                return 0;
            }
            memcpy(buf, src + inner_s, inner_e - inner_s);
            doc->pending_bold = 0;
            yamd_doc_begin_transaction(doc);
            ok = yamd_doc_replace(doc, bs, be, buf, inner_e - inner_s);
            if (ok) {
                doc->caret = bs + (inner_e - inner_s);
                doc->anchor = bs;
            }
            yamd_doc_end_transaction(doc);
            free(buf);
            yamd_md_free(md);
            return ok;
        }
        yamd_md_free(md);
    }
    buf = (char *)malloc((b - a) + 8);
    if (!buf) return 0;
    memcpy(buf, "$$\n", 3);
    if (b > a) memcpy(buf + 3, src + a, b - a);
    memcpy(buf + 3 + (b - a), "\n$$", 3);
    doc->pending_bold = 0;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, a, b, buf, b - a + 6);
    if (ok) {
        size_t at = b > a ? a + 3 + (b - a) : a + 3;
        doc->caret = doc->anchor = at;
    }
    yamd_doc_end_transaction(doc);
    free(buf);
    return ok;
}

int yamd_format_heading_step(yamd_doc *doc, int promote) {
    yamd_md_document *md;
    yamd_md_node *block;
    size_t bs = 0, be = 0;
    int cur, next;

    if (!doc) return 0;
    md = fmt_parse(doc, NULL, NULL);
    if (!md) return 0;
    block = fmt_block_at(md, doc->caret, &bs, &be);
    if (!block || (block->type != YAMD_MD_PARAGRAPH && block->type != YAMD_MD_HEADING)) {
        yamd_md_free(md);
        return 0;
    }
    cur = block->type == YAMD_MD_HEADING ? block->level : 0;
    yamd_md_free(md);
    next = promote ? (cur == 0 ? 6 : cur - 1) : (cur >= 6 ? 0 : cur + 1);
    if (next == cur) return 0;
    return yamd_format_heading(doc, next);
}

static void fmt_clean_walk(const yamd_md_node *node, const char *src, size_t len, size_t a,
                           size_t b, char *out, size_t *at) {
    const yamd_md_node *c;
    size_t s0, e0;
    if (!node || node->end <= a || node->start >= b) return;
    if (node->first_child) {
        for (c = node->first_child; c; c = c->next)
            fmt_clean_walk(c, src, len, a, b, out, at);
        return;
    }
    if (node->type == YAMD_MD_HTML_INLINE) {
        size_t tl;
        if (fmt_is_u_tag(src, node->start, len, &tl)) return;
    }
    if (node->type == YAMD_MD_CODE) {
        size_t cs = 0, ce = 0;
        if (fmt_style_bounds(node, YAMD_MD_CODE, src, len, &cs, &ce)) {
            s0 = cs > a ? cs : a;
            e0 = ce < b ? ce : b;
            if (e0 > s0) {
                memcpy(out + *at, src + s0, e0 - s0);
                *at += e0 - s0;
            }
            return;
        }
    }
    if (node->type == YAMD_MD_SOFTBREAK || node->type == YAMD_MD_LINEBREAK) {
        out[(*at)++] = ' ';
        return;
    }
    s0 = node->start > a ? node->start : a;
    e0 = node->end < b ? node->end : b;
    if (node->end > len) e0 = len < b ? len : b;
    if (e0 > s0) {
        memcpy(out + *at, src + s0, e0 - s0);
        *at += e0 - s0;
    }
}

int yamd_format_clear_inline(yamd_doc *doc) {
    const char *src = yamd_doc_text(doc);
    size_t a, b, ls = 0, le = 0, out_n = 0, cap;
    char *out;
    yamd_md_document *md;
    int ok, forward;

    if (!doc || !(src = yamd_doc_text(doc))) return 0;
    forward = doc->caret >= doc->anchor;
    if (!yamd_doc_selection(doc, &a, &b)) {
        a = b = doc->caret;
        fmt_line_span(src, doc->len, a, b, &ls, &le);
        while (le > ls && (src[le - 1] == '\n' || src[le - 1] == '\r')) le--;
        a = ls;
        b = le;
    }
    if (a >= b) return 0;
    cap = (b - a) + 1;
    out = (char *)malloc(cap);
    if (!out) return 0;
    {
        yamd_md_options options;
        yamd_md_options_typora(&options);
        options.defer_inlines = 0;
        md = yamd_md_parse(src, doc->len, &options);
    }
    if (!md) {
        free(out);
        return 0;
    }
    {
        int bi, bc = yamd_md_block_count(md);
        for (bi = 0; bi < bc; bi++)
            fmt_clean_walk(yamd_md_block_at(md, bi, NULL, NULL), src, doc->len, a, b, out,
                           &out_n);
    }
    yamd_md_free(md);
    doc->pending_bold = 0;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, a, b, out, out_n);
    if (ok) {
        doc->anchor = forward ? a : a + out_n;
        doc->caret = forward ? a + out_n : a;
    }
    yamd_doc_end_transaction(doc);
    free(out);
    return ok;
}

static void fmt_find_smallest_style(const yamd_md_node *node, size_t caret,
                                    const yamd_md_node **best) {
    const yamd_md_node *c;
    int match;
    if (!node) return;
    if (node->type == YAMD_MD_STRONG || node->type == YAMD_MD_EMPH ||
        node->type == YAMD_MD_DEL || node->type == YAMD_MD_CODE || node->type == YAMD_MD_LINK)
        match = 1;
    else
        match = 0;
    if (match && node->start <= caret && caret <= node->end) {
        if (!*best || (node->end - node->start) <= ((*best)->end - (*best)->start)) *best = node;
    }
    for (c = node->first_child; c; c = c->next) fmt_find_smallest_style(c, caret, best);
}

int yamd_format_style_range(const yamd_doc *doc, size_t *start, size_t *end) {
    yamd_md_document *md;
    yamd_md_node *top, *leaf;
    const yamd_md_node *best = NULL;
    size_t bs = 0, be = 0, cs = 0, ce = 0;
    int ok = 0;

    if (!doc || !start || !end) return 0;
    md = fmt_parse(doc, NULL, NULL);
    if (!md) return 0;
    top = fmt_block_at(md, doc->caret, &bs, &be);
    if (top) {
        leaf = fmt_leaf_block(top, doc->caret);
        if (leaf && yamd_md_ensure_inlines(md, leaf) == 0) {
            fmt_find_smallest_style(leaf, doc->caret, &best);
            if (best) {
                if (best->type == YAMD_MD_LINK && best->first_child && best->last_child) {
                    cs = best->first_child->start;
                    ce = best->last_child->end;
                    ok = cs <= ce;
                } else {
                    ok = fmt_style_bounds(best, best->type, yamd_md_source(md, NULL), doc->len,
                                          &cs, &ce);
                }
            }
        }
    }
    if (ok) {
        *start = cs;
        *end = ce;
    }
    yamd_md_free(md);
    return ok;
}
