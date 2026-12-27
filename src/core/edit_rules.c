#include "core/edit_rules.h"

#include "core/grapheme.h"
#include "core/md.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- small source helpers ---- */

/* The line that holds `pos`: ls..le is its content (no line break), next is
 * the first byte after its break (or len). A position on the break belongs to
 * the line before it, which is what a caret at the line's end means. */
static void line_at(const char *s, size_t len, size_t pos, size_t *ls, size_t *le,
                    size_t *next) {
    size_t i;
    if (pos > len) pos = len;
    i = pos;
    while (i > 0 && s[i - 1] != '\n' && s[i - 1] != '\r') i--;
    *ls = i;
    i = pos;
    while (i < len && s[i] != '\n' && s[i] != '\r') i++;
    *le = i;
    *next = i;
    if (i < len) {
        if (s[i] == '\r' && i + 1 < len && s[i + 1] == '\n') *next = i + 2;
        else *next = i + 1;
    }
}

/* The document's own line break, written into new source text. */
static const char *doc_break(const yamd_doc *doc, size_t *len) {
    const char *brk = "\n";
    if (doc->eol == YAMD_EOL_CRLF) brk = "\r\n";
    else if (doc->eol == YAMD_EOL_CR) brk = "\r";
    if (len) *len = strlen(brk);
    return brk;
}

/* End of the last non-break byte in [start, end): node ranges include the
 * line break that ends the block, so the caret sits before it. */
static size_t content_tail(const char *s, size_t start, size_t end) {
    size_t pe = end;
    while (pe > start && (s[pe - 1] == '\n' || s[pe - 1] == '\r')) pe--;
    return pe;
}

/* Removes one line break ending at `ls`; returns its start. */
static size_t break_before(const char *s, size_t ls) {
    if (ls >= 2 && s[ls - 2] == '\r' && s[ls - 1] == '\n') return ls - 2;
    if (ls >= 1 && (s[ls - 1] == '\n' || s[ls - 1] == '\r')) return ls - 1;
    return ls;
}

static int only_blanks(const char *s, size_t from, size_t to) {
    size_t i;
    for (i = from; i < to; i++) {
        if (s[i] != ' ' && s[i] != '\t') return 0;
    }
    return 1;
}

static int rest_is_blank(const char *s, size_t from, size_t len) {
    size_t i;
    for (i = from; i < len; i++) {
        if (s[i] != '\n' && s[i] != '\r' && s[i] != ' ' && s[i] != '\t') return 0;
    }
    return 1;
}

/* ---- tree queries ---- */

static int node_holds(const yamd_md_node *n, size_t pos) {
    return n->start <= pos && pos <= n->end;
}

/* The deepest node of one of the wanted types that holds `pos`. */
static yamd_md_node *find_deep(yamd_md_node *n, size_t pos, const yamd_md_type *types,
                               int count) {
    yamd_md_node *child;
    yamd_md_node *hit = NULL;
    int i;
    if (!n) return NULL;
    for (child = n->first_child; child; child = child->next) {
        yamd_md_node *sub = find_deep(child, pos, types, count);
        if (sub) hit = sub;
    }
    if (hit) return hit;
    for (i = 0; i < count; i++) {
        if (n->type == types[i] && node_holds(n, pos)) return n;
    }
    return NULL;
}

static yamd_md_node *find_type(yamd_md_node *root, size_t pos, yamd_md_type type) {
    return find_deep(root, pos, &type, 1);
}

static yamd_md_node *find_two(yamd_md_node *root, size_t pos, yamd_md_type a,
                              yamd_md_type b) {
    yamd_md_type types[2];
    types[0] = a;
    types[1] = b;
    return find_deep(root, pos, types, 2);
}

/* The top-level block holding `pos`, found through the parser's dense block
 * array. Every rule below only needs the subtree of that block (a paragraph, a
 * list with its items, a table with its cells), so the search starts there
 * instead of walking all 118,000 blocks of a 10 MB document. */
static yamd_md_node *edit_block_at(yamd_md_document *md, size_t pos) {
    int lo = 0, hi, count;
    if (!md) return NULL;
    count = yamd_md_block_count(md);
    hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        size_t s = 0, e = 0;
        yamd_md_node *node = yamd_md_block_at(md, mid, &s, &e);
        if (!node) return NULL;
        if (pos < s) hi = mid;
        else if (pos >= e && mid + 1 < count) lo = mid + 1;
        else return node;
    }
    return NULL;
}

/* ---- list item helpers ---- */

static yamd_md_node *item_paragraph(yamd_md_node *item) {
    yamd_md_node *child;
    if (!item) return NULL;
    for (child = item->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_PARAGRAPH) return child;
    }
    return NULL;
}

static int item_has_sublist(const yamd_md_node *item) {
    const yamd_md_node *child;
    if (!item) return 0;
    for (child = item->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_LIST) return 1;
    }
    return 0;
}

/* The deepest item whose marker starts on line `ls` at or before `pos`: the
 * fallback that finds an empty item, whose range is empty and so does not hold
 * the caret after its marker. */
static yamd_md_node *find_item_on_line(yamd_md_node *n, const char *src, size_t len,
                                       size_t ls, size_t pos) {
    yamd_md_node *child, *best = NULL;
    if (!n) return NULL;
    for (child = n->first_child; child; child = child->next) {
        yamd_md_node *sub = find_item_on_line(child, src, len, ls, pos);
        if (sub) best = sub;
    }
    if (n->type == YAMD_MD_ITEM && n->start <= pos) {
        size_t ils = 0, ile = 0, inext = 0;
        line_at(src, len, n->start, &ils, &ile, &inext);
        (void)ile;
        (void)inext;
        if (ils == ls && (!best || n->start > best->start)) best = n;
    }
    return best;
}

/* Finds the list item that owns `pos`; `pos` may sit after an empty item's
 * marker, on the same line. */
static yamd_md_node *item_at(yamd_md_node *root, const char *src, size_t len, size_t pos) {
    yamd_md_type item_type = YAMD_MD_ITEM;
    yamd_md_node *hit = find_deep(root, pos, &item_type, 1);
    size_t ls = 0, le = 0, next = 0;
    if (hit) return hit;
    line_at(src, len, pos, &ls, &le, &next);
    (void)le;
    (void)next;
    return find_item_on_line(root, src, len, ls, pos);
}

/* The number a list item's marker starts with (0 when it is not ordered). */
static int marker_number(const yamd_md_node *item, const char *src, size_t len) {
    size_t i = 0;
    int num = 0;
    if (!item || !item->ordered || item->start >= len) return 0;
    while (item->start + i < len && src[item->start + i] >= '0' &&
           src[item->start + i] <= '9' && i < 9) {
        num = num * 10 + (int)(src[item->start + i] - '0');
        i++;
    }
    return num;
}

/* The marker a new sibling item starts with: the indentation of the item's
 * line, the next bullet or number, and an unchecked task box for a task. */
static size_t build_marker(const yamd_md_node *item, const char *src, size_t line_start,
                           char *out, size_t cap) {
    size_t n = 0, i;
    char mid[24];
    int mid_len;

    for (i = line_start; i < item->start && n + 1 < cap; i++) out[n++] = src[i];
    if (item->ordered) {
        int num = 0;
        i = item->start;
        while (i < item->start + 9 && i < item->end && src[i] >= '0' && src[i] <= '9') {
            num = num * 10 + (int)(src[i] - '0');
            i++;
        }
        num++;
        mid_len = snprintf(mid, sizeof mid, "%d%c ", num,
                           item->list_delim ? item->list_delim : '.');
    } else {
        mid_len = snprintf(mid, sizeof mid, "%c ", item->bullet ? item->bullet : '-');
    }
    if (mid_len > 0) {
        for (i = 0; i < (size_t)mid_len && n + 1 < cap; i++) out[n++] = mid[i];
    }
    if (item->task) {
        static const char box[] = "[ ] ";
        for (i = 0; i + 1 < sizeof box && n + 1 < cap; i++) out[n++] = box[i];
    }
    return n;
}

/* First text byte of an item's own line: after the marker, padding and an
 * optional task box. Used for an empty item that has no paragraph node. */
static size_t item_line_content(const yamd_md_node *item, const char *src, size_t line_end) {
    size_t i = item->start + 1;
    if (item->ordered) {
        while (i < line_end && src[i] >= '0' && src[i] <= '9') i++;
        if (i < line_end) i++;
    }
    while (i < line_end && (src[i] == ' ' || src[i] == '\t')) i++;
    if (item->task && i + 3 <= line_end && src[i] == '[' && src[i + 2] == ']') {
        i += 3;
        while (i < line_end && (src[i] == ' ' || src[i] == '\t')) i++;
    }
    return i;
}

/* ---- quote helpers ---- */

/* End of the blockquote marker prefix of the line starting at ls ("  > > "). */
static size_t quote_prefix_end(const char *s, size_t ls, size_t le) {
    size_t i = ls;
    while (i < le) {
        size_t j = i;
        while (j < le && (s[j] == ' ' || s[j] == '\t')) j++;
        if (j < le && s[j] == '>') {
            j++;
            if (j < le && s[j] == ' ') j++;
            i = j;
        } else {
            break;
        }
    }
    return i;
}

/* True when the line holding `pos` begins with a blockquote marker; a blank
 * quote line at the end of a quote may sit just past the quote node's range,
 * so the line text is the fallback. */
static int line_is_quote(const char *s, size_t len, size_t pos) {
    size_t ls = 0, le = 0, next = 0, i;
    int any = 0;
    line_at(s, len, pos, &ls, &le, &next);
    (void)next;
    /* A new quote line starts only with a marker followed by a space/tab
     * ("> "); a bare ">" is ordinary paragraph text. */
    i = ls;
    while (i < le) {
        while (i < le && (s[i] == ' ' || s[i] == '\t')) i++;
        if (i >= le || s[i] != '>') break;
        if (i + 1 >= le || (s[i + 1] != ' ' && s[i + 1] != '\t')) return 0;
        i += 2;
        any = 1;
    }
    return any;
}

/* ---- table helpers ---- */

static yamd_md_node *table_cell_at(yamd_md_node *root, size_t pos) {
    return find_type(root, pos, YAMD_MD_TABLE_CELL);
}

static int cell_column(const yamd_md_node *cell) {
    const yamd_md_node *p;
    int col = 0;
    if (!cell) return 0;
    for (p = cell->prev; p; p = p->prev) col++;
    return col;
}

static yamd_md_node *row_cell(const yamd_md_node *row, int col) {
    const yamd_md_node *c = row ? row->first_child : NULL;
    int i = 0;
    while (c && i < col) {
        c = c->next;
        i++;
    }
    return (yamd_md_node *)c;
}

/* The cell that owns `pos`, including an empty cell: the parser places an
 * empty cell's empty range at the next pipe, so a caret just after deleting
 * the last character can sit one byte before that range. Fall back to the
 * pipes on the row's line to find the column. */
static yamd_md_node *cell_for_pos(yamd_md_node *root, const char *src, size_t len,
                                  size_t pos) {
    yamd_md_node *cell = table_cell_at(root, pos);
    yamd_md_node *row;
    size_t ls = 0, le = 0, next = 0, i;
    int pipes = 0, leading_pipe;

    if (cell) return cell;
    row = find_type(root, pos, YAMD_MD_TABLE_ROW);
    if (!row) return NULL;
    line_at(src, len, pos, &ls, &le, &next);
    (void)le;
    (void)next;
    if (ls < row->start) return NULL;
    leading_pipe = src[ls] == '|';
    for (i = ls; i < pos; i++) {
        if (src[i] == '|') pipes++;
    }
    if (leading_pipe) pipes--;
    if (pipes < 0) pipes = 0;
    return row_cell(row, pipes);
}

/* ---- editable fenced block spans ---- */

/* The source range a keystroke may edit inside a code, math or diagram block:
 * the content between the opening and closing fence lines. For a block whose
 * content starts past its own start (there is an opening fence) the literal
 * length names the closing fence byte; an indented code block keeps its whole
 * range. */
static int block_span(const yamd_md_node *block, const char *src, size_t len, size_t *start,
                      size_t *end) {
    (void)src;
    if (block->content_start > block->start) {
        size_t s = block->content_start;
        size_t e = s + block->literal_len;
        if (e > len) e = len;
        if (e < s) return 0;
        *start = s;
        *end = e;
    } else {
        *start = block->start;
        *end = block->end > len ? len : block->end;
    }
    return 1;
}

static int replace_with(yamd_doc *doc, size_t start, size_t end, const char *text, size_t len,
                        size_t caret);

/* A fenced code block with nothing but whitespace between its fences is an
 * empty code input box: Backspace or Delete inside it removes the whole block
 * instead of being trapped at the fence boundary. */
static int fenced_block_blank(const char *src, size_t start, size_t end) {
    size_t i;
    for (i = start; i < end; i++) {
        if (src[i] != ' ' && src[i] != '\t' && src[i] != '\r' && src[i] != '\n') return 0;
    }
    return 1;
}

static size_t line_break_at(const char *src, size_t len, size_t pos) {
    if (pos >= len) return 0;
    if (src[pos] == '\r') return (pos + 1 < len && src[pos + 1] == '\n') ? 2 : 1;
    if (src[pos] == '\n') return 1;
    return 0;
}

static int delete_empty_fenced_block(yamd_doc *doc, const yamd_md_node *block, const char *src,
                                     size_t len) {
    size_t bs = block->start, be = block->end, ds, de, nl;
    if (bs > len) bs = len;
    if (be > len) be = len;
    if (bs > be) return 0;
    ds = bs;
    de = be;
    nl = line_break_at(src, len, de);
    if (nl) {
        /* Drop the blank separator line after the block. */
        de += nl;
    } else {
        /* No blank line after it: if nothing follows, also drop the blank
         * separator line before it. Between two neighbours the preceding
         * separator is the one that stays. */
        size_t i;
        int rest_blank = 1;
        for (i = de; i < len; i++) {
            if (src[i] != ' ' && src[i] != '\t' && src[i] != '\r' && src[i] != '\n') {
                rest_blank = 0;
                break;
            }
        }
        if (rest_blank && ds > 0) {
            size_t ls = ds, line_start;
            if (ls > 0 && src[ls - 1] == '\n') {
                ls--;
                if (ls > 0 && src[ls - 1] == '\r') ls--;
            } else if (ls > 0 && src[ls - 1] == '\r') {
                ls--;
            }
            line_start = ls;
            while (line_start > 0 && src[line_start - 1] != '\n' && src[line_start - 1] != '\r')
                line_start--;
            {
                int blank = 1;
                for (i = line_start; i < ls; i++) {
                    if (src[i] != ' ' && src[i] != '\t') {
                        blank = 0;
                        break;
                    }
                }
                if (blank) ds = line_start;
            }
        }
    }
    return replace_with(doc, ds, de, "", 0, ds);
}

static size_t line_indent(const char *s, size_t ls, size_t le) {
    size_t i = ls;
    while (i < le && (s[i] == ' ' || s[i] == '\t')) i++;
    return i - ls;
}

/* ---- source edit wrappers ---- */

static int insert_at(yamd_doc *doc, size_t at, const char *text, size_t len, size_t caret) {
    int ok;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, at, at, text, len);
    if (ok) doc->caret = doc->anchor = caret;
    yamd_doc_end_transaction(doc);
    return ok;
}

static int replace_with(yamd_doc *doc, size_t start, size_t end, const char *text,
                        size_t len, size_t caret) {
    int ok;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, start, end, text, len);
    if (ok) doc->caret = doc->anchor = caret;
    yamd_doc_end_transaction(doc);
    return ok;
}

/* Inserts a break and a list marker at `at` in one transaction, with the caret
 * after both (or before the break when `break_after` is false). */
static int insert_marked_line(yamd_doc *doc, size_t at, const char *marker, size_t marker_len,
                              int break_before) {
    char buf[512];
    const char *brk = doc_break(doc, NULL);
    size_t bl = strlen(brk), n = 0;
    int ok;

    if (marker_len + bl + 1 > sizeof buf) return 0;
    if (break_before) {
        memcpy(buf + n, brk, bl);
        n += bl;
    }
    memcpy(buf + n, marker, marker_len);
    n += marker_len;
    if (!break_before) {
        memcpy(buf + n, brk, bl);
        n += bl;
    }
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, at, at, buf, n);
    if (ok) doc->caret = doc->anchor = at + n;
    yamd_doc_end_transaction(doc);
    return ok;
}

/* ---- Enter rules ---- */

static int enter_table(yamd_doc *doc, yamd_md_node *cell, const char *src, size_t len,
                       int shift) {
    yamd_md_node *row = cell->parent;
    int col = cell_column(cell);

    if (shift) {
        int ok;
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, doc->caret, doc->caret, "<br>", 4);
        if (ok) doc->caret = doc->anchor = doc->caret + 4;
        yamd_doc_end_transaction(doc);
        return ok;
    }
    if (row && row->next) {
        yamd_md_node *next = row_cell(row->next, col);
        if (next) {
            doc->caret = doc->anchor = next->start;
            return 0;
        }
    }
    /* Last row: add an empty row with the table's column count and put the
     * caret in the same column of the new row. */
    {
        yamd_md_node *table = row ? row->parent : NULL;
        int cols = table ? table->columns : 0;
        char buf[512];
        const char *brk = doc_break(doc, NULL);
        size_t bl = strlen(brk), n = 0, at, row_start, caret;
        int i, ok, needs_break;

        if (!table || cols < 1 || cols > 64) return 0;
        at = table->end > len ? len : table->end;
        needs_break = (at == 0 || (src[at - 1] != '\n' && src[at - 1] != '\r'));
        if (needs_break) {
            if (n + bl >= sizeof buf) return 0;
            memcpy(buf + n, brk, bl);
            n += bl;
        }
        row_start = at + n;
        if (n + 3 * (size_t)cols + 2 + bl >= sizeof buf) return 0;
        buf[n++] = '|';
        for (i = 0; i < cols; i++) {
            buf[n++] = ' ';
            buf[n++] = ' ';
            buf[n++] = '|';
        }
        memcpy(buf + n, brk, bl);
        n += bl;
        caret = row_start + 2u + (size_t)col * 3u;
        if (caret > row_start + n) caret = row_start + n;
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, at, at, buf, n);
        if (ok) doc->caret = doc->anchor = caret;
        yamd_doc_end_transaction(doc);
        return ok;
    }
}

static int enter_fenced(yamd_doc *doc, yamd_md_node *block, const char *src, size_t len) {
    size_t start = 0, end = 0, ls = 0, le = 0, next = 0, ind, bl, at;
    const char *brk = doc_break(doc, &bl);
    char buf[128];
    int ok;

    if (!block_span(block, src, len, &start, &end)) return 0;
    at = doc->caret;
    if (at < start || at >= end) return 0;
    line_at(src, len, at, &ls, &le, &next);
    (void)next;
    ind = line_indent(src, ls, le);
    if (ind + bl >= sizeof buf) ind = sizeof buf - bl - 1;
    memcpy(buf, brk, bl);
    memcpy(buf + bl, src + ls, ind);
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, at, at, buf, bl + ind);
    if (ok) doc->caret = doc->anchor = at + bl + ind;
    yamd_doc_end_transaction(doc);
    return ok;
}

static int enter_list_item(yamd_doc *doc, yamd_md_node *item, const char *src, size_t len) {
    yamd_md_node *para = item_paragraph(item);
    size_t ls = 0, le = 0, next = 0, bl = 0, pe;
    const char *brk = doc_break(doc, &bl);
    char mark[256];
    size_t ml;

    line_at(src, len, item->start, &ls, &le, &next);
    (void)le;
    (void)next;
    ml = build_marker(item, src, ls, mark, sizeof mark);

    if (!para) {
        /* An empty item: Enter ends the list and leaves a paragraph slot. The
         * marker line becomes a blank line so the next paragraph is not a
         * lazy continuation of the list. */
        size_t caret = doc->caret;
        size_t cls = 0, cle = 0, cnext = 0;
        line_at(src, len, caret, &cls, &cle, &cnext);
        if (cls == 0 && cnext >= len) return replace_with(doc, 0, len, "", 0, 0);
        if (cnext < len) {
            char two[16];
            if (2 * bl > sizeof two) return 0;
            memcpy(two, brk, bl);
            memcpy(two + bl, brk, bl);
            return replace_with(doc, cls, cnext, two, 2 * bl, cls + bl);
        }
        return replace_with(doc, cls, cle, brk, bl, cls + bl);
    }

    /* End of a paragraph that has a nested list: a new sibling item goes after
     * the whole item so the sub-list keeps its indentation under this one. */
    pe = content_tail(src, para->start, para->end);
    if (item_has_sublist(item) && doc->caret >= pe) {
        if (item->end < len) return insert_marked_line(doc, item->end, mark, ml, 0);
        if (len > 0 && (src[len - 1] == '\n' || src[len - 1] == '\r'))
            return insert_at(doc, len, mark, ml, len + ml);
        return insert_marked_line(doc, len, mark, ml, 1);
    }

    /* Middle or end of the item's text: split / start a sibling item with the
     * same marker; a task box on the new item starts unchecked. */
    return insert_marked_line(doc, doc->caret, mark, ml, 1);
}

static int enter_quote(yamd_doc *doc, const char *src, size_t len) {
    size_t caret = doc->caret;
    size_t ls = 0, le = 0, next = 0, pfx_end, bl = 0, n = 0;
    const char *brk = doc_break(doc, &bl);
    char buf[256];

    line_at(src, len, caret, &ls, &le, &next);
    pfx_end = quote_prefix_end(src, ls, le);
    if (pfx_end <= ls) return 0; /* not a quote line: no rule */
    /* A quote line with no content (a blank ">" line): Enter ends the quote. */
    if (only_blanks(src, pfx_end, le)) {
        if (ls == 0 && next >= len) return replace_with(doc, 0, len, "", 0, 0);
        if (next < len) {
            if (2 * bl > sizeof buf) return 0;
            memcpy(buf, brk, bl);
            memcpy(buf + bl, brk, bl);
            return replace_with(doc, ls, next, buf, 2 * bl, ls + bl);
        }
        return replace_with(doc, ls, le, brk, bl, ls + bl);
    }
    {
        size_t seplen = pfx_end - ls;
        if (seplen > 0 && src[ls + seplen - 1] == ' ') seplen--;
        if (bl + seplen + bl + (pfx_end - ls) >= sizeof buf) return 0;
        memcpy(buf + n, brk, bl);
        n += bl;
        memcpy(buf + n, src + ls, seplen);
        n += seplen;
        memcpy(buf + n, brk, bl);
        n += bl;
        memcpy(buf + n, src + ls, pfx_end - ls);
        n += pfx_end - ls;
        yamd_doc_begin_transaction(doc);
        if (!yamd_doc_replace(doc, caret, caret, buf, n)) {
            yamd_doc_end_transaction(doc);
            return 0;
        }
        doc->caret = doc->anchor = caret + n;
        yamd_doc_end_transaction(doc);
        return 1;
    }
}

static int enter_heading(yamd_doc *doc, yamd_md_node *heading, const char *src, size_t len,
                         int shift) {
    size_t pe = content_tail(src, heading->start, heading->end);
    if (shift) return insert_at(doc, doc->caret, "  \n", 3, doc->caret + 3);
    {
        size_t bl = 0;
        const char *brk = doc_break(doc, &bl);
        char buf[16];
        if (2 * bl > sizeof buf) return 0;
        memcpy(buf, brk, bl);
        memcpy(buf + bl, brk, bl);
        if (pe > len) pe = len;
        if (rest_is_blank(src, pe, len))
            return replace_with(doc, pe, len, buf, 2 * bl, pe + 2 * bl);
        return insert_at(doc, pe, buf, 2 * bl, pe + 2 * bl);
    }
}

/* Splits a single line into the cells of a pipe-table header row, either
 * "| a | b |" or "a | b": unescaped pipes separate cells, outer pipes and
 * surrounding spaces/tabs are dropped, and a trailing pipe is not a cell of
 * its own. Returns the cell count (1 or more), or 0 when the line is empty or
 * has too many cells. `cell_off`/`cell_len` receive trimmed cell ranges; the
 * caller decides how many columns a table needs. */
static int pipe_header_cells(const char *s, size_t ls, size_t le, size_t *cell_off,
                             size_t *cell_len, int cap) {
    size_t p = ls, b = le, i, seg;
    int count = 0;

    while (p < b && (s[p] == ' ' || s[p] == '\t')) p++;
    while (b > p && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    if (p >= b) return 0;
    if (s[p] == '|') p++;
    if (b > p && s[b - 1] == '|') b--;
    seg = p;
    for (i = p; i <= b; i++) {
        if (i < b && s[i] == '\\' && i + 1 < b) {
            i++;
            continue;
        }
        if (i == b || s[i] == '|') {
            size_t cs = seg, ce = i;
            while (cs < ce && (s[cs] == ' ' || s[cs] == '\t')) cs++;
            while (ce > cs && (s[ce - 1] == ' ' || s[ce - 1] == '\t')) ce--;
            if (count >= cap) return 0;
            cell_off[count] = cs;
            cell_len[count] = ce - cs;
            count++;
            seg = i + 1;
        }
    }
    return count;
}

/* A paragraph that is one pipe-table header row turns into a table on Enter:
 * the header line, a delimiter row of the same columns, and one empty body
 * row with the caret in its first cell (FR-TBL-001). The table then has two
 * rows and `cols` columns. One undo transaction. Returns 1 when converted. */
static int enter_pipe_table(yamd_doc *doc, yamd_md_node *para, const char *src) {
    /* The paragraph's range starts after up to three bytes of indentation,
     * so the replacement has to begin at the line's first byte. */
    size_t ls = para->start;
    size_t pe = content_tail(src, para->start, para->end);
    size_t cell_off[64], cell_len[64];
    size_t bl = 0, n = 0, i, header_len, delim_len, body_len, body_start, caret, end;
    const char *brk = doc_break(doc, &bl);
    char buf[4096];
    int cols, c;

    while (ls > 0 && src[ls - 1] != '\n' && src[ls - 1] != '\r') ls--;
    for (i = ls; i < pe; i++)
        if (src[i] == '\n' || src[i] == '\r') return 0;
    cols = pipe_header_cells(src, ls, pe, cell_off, cell_len, 64);
    if (cols < 2) return 0;
    header_len = 1;
    for (c = 0; c < cols; c++) header_len += cell_len[c] + 3;
    delim_len = 1 + (size_t)cols * 6;
    body_len = 1 + (size_t)cols * 3;
    if (header_len + delim_len + body_len + 3 * bl > sizeof buf) return 0;

    buf[n++] = '|';
    for (c = 0; c < cols; c++) {
        buf[n++] = ' ';
        if (cell_len[c]) {
            memcpy(buf + n, src + cell_off[c], cell_len[c]);
            n += cell_len[c];
        }
        buf[n++] = ' ';
        buf[n++] = '|';
    }
    memcpy(buf + n, brk, bl);
    n += bl;
    buf[n++] = '|';
    for (c = 0; c < cols; c++) {
        memcpy(buf + n, " --- |", 6);
        n += 6;
    }
    memcpy(buf + n, brk, bl);
    n += bl;
    body_start = n;
    buf[n++] = '|';
    for (c = 0; c < cols; c++) {
        memcpy(buf + n, "  |", 3);
        n += 3;
    }
    memcpy(buf + n, brk, bl);
    n += bl;
    /* replace_with takes a document offset; body_start is relative to buf. */
    caret = ls + body_start + 2; /* after "| " in the first cell of the body row */
    end = para->end;
    if (end < pe) end = pe;
    if (end > doc->len) end = doc->len;
    return replace_with(doc, ls, end, buf, n, caret);
}

static int enter_paragraph(yamd_doc *doc, yamd_md_node *para, const char *src, size_t len,
                           int shift) {
    size_t caret = doc->caret;
    size_t pe = content_tail(src, para->start, para->end);
    size_t bl = 0;
    const char *brk = doc_break(doc, &bl);
    char buf[16];

    if (shift) return insert_at(doc, caret, "  \n", 3, caret + 3);
    if (enter_pipe_table(doc, para, src)) return 1;
    if (2 * bl > sizeof buf) return 0;
    memcpy(buf, brk, bl);
    memcpy(buf + bl, brk, bl);

    /* Start of the paragraph: a new paragraph goes above, the caret stays
     * before the break it inserted so typing fills the new one. */
    if (caret <= para->start) return insert_at(doc, para->start, buf, 2 * bl, para->start);
    /* End of the paragraph's last line. */
    if (caret >= pe) {
        if (pe <= len && rest_is_blank(src, pe, len))
            return replace_with(doc, pe, len, buf, 2 * bl, pe + 2 * bl);
        if (caret > len) caret = len;
        return insert_at(doc, caret, buf, 2 * bl, caret + 2 * bl);
    }
    /* Inside the paragraph, at an embedded source line break: the existing
     * break becomes one of the two, so only one more is inserted. */
    if (caret < len && (src[caret] == '\n' || src[caret] == '\r')) {
        size_t eol = (src[caret] == '\r' && caret + 1 < len && src[caret + 1] == '\n') ? 2u : 1u;
        return insert_at(doc, caret, brk, bl, caret + bl + eol);
    }
    if (caret > 0 && (src[caret - 1] == '\n' || src[caret - 1] == '\r'))
        return insert_at(doc, caret, brk, bl, caret + bl);
    return insert_at(doc, caret, buf, 2 * bl, caret + 2 * bl);
}

static int edit_enter_impl(yamd_doc *doc, int shift, yamd_md_document *given) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *root, *cell, *fenced, *item, *quote, *para, *heading;
    const char *src = NULL;
    size_t len = 0, mlen = 0;
    int changed = 0, owned = 0;

    if (!doc) return 0;
    if (doc->caret != doc->anchor) {
        /* A selection is replaced by the key: removing it first makes the rule
         * below see a collapsed caret at the old selection start. The borrowed
         * tree no longer matches after the deletion, so re-parse below. */
        yamd_doc_begin_transaction(doc);
        if (!yamd_doc_backspace(doc)) {
            yamd_doc_end_transaction(doc);
            return 0;
        }
        yamd_doc_end_transaction(doc);
        changed = 1;
        given = NULL;
    }
    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (given && yamd_md_source(given, &mlen) && mlen == doc->len) {
        md = given;
    } else {
        md = yamd_md_parse(yamd_doc_text(doc), doc->len, &options);
        owned = 1;
    }
    if (!md) return changed;
    src = yamd_md_source(md, &len);
    root = edit_block_at(md, doc->caret);

    cell = cell_for_pos(root, src, len, doc->caret);
    if (cell) {
        changed = enter_table(doc, cell, src, len, shift) || changed;
        if (owned) yamd_md_free(md);
        return changed;
    }
    if (find_type(root, doc->caret, YAMD_MD_TABLE)) {
        if (owned) yamd_md_free(md);
        return changed;
    }
    {
        yamd_md_type types[3];
        types[0] = YAMD_MD_CODE_BLOCK;
        types[1] = YAMD_MD_MATH_BLOCK;
        types[2] = YAMD_MD_DIAGRAM_BLOCK;
        fenced = find_deep(root, doc->caret, types, 3);
    }
    if (fenced) {
        size_t start = 0, end = 0;
        if (block_span(fenced, src, len, &start, &end) && doc->caret >= start &&
            doc->caret < end) {
            changed = enter_fenced(doc, fenced, src, len) || changed;
            if (owned) yamd_md_free(md);
            return changed;
        }
    }
    item = item_at(root, src, len, doc->caret);
    if (item) {
        changed = enter_list_item(doc, item, src, len) || changed;
        if (owned) yamd_md_free(md);
        return changed;
    }
    quote = find_type(root, doc->caret, YAMD_MD_BLOCK_QUOTE);
    if (quote || line_is_quote(src, len, doc->caret)) {
        changed = enter_quote(doc, src, len) || changed;
        if (owned) yamd_md_free(md);
        return changed;
    }
    heading = find_type(root, doc->caret, YAMD_MD_HEADING);
    if (heading) {
        changed = enter_heading(doc, heading, src, len, shift) || changed;
        if (owned) yamd_md_free(md);
        return changed;
    }
    para = find_type(root, doc->caret, YAMD_MD_PARAGRAPH);
    if (para) {
        changed = enter_paragraph(doc, para, src, len, shift) || changed;
        if (owned) yamd_md_free(md);
        return changed;
    }
    if (owned) yamd_md_free(md);
    /* Shift+Enter outside any block still inserts a hard break where it can. */
    if (shift) return insert_at(doc, doc->caret, "  \n", 3, doc->caret + 3) || changed;
    {
        size_t bl = 0;
        const char *brk = doc_break(doc, &bl);
        return insert_at(doc, doc->caret, brk, bl, doc->caret + bl) || changed;
    }
}

/* ---- Backspace rules ---- */

/* Deletes both halves of an empty inline pair at the caret (`**|**`, `*|*`,
 * `` `|` ``, `~~|~~`). The exact run length matters so a bold pair is not
 * mistaken for two italic ones. */
static int remove_empty_pair(yamd_doc *doc, const char *src, size_t len, size_t at) {
    char ch;
    size_t before = 0, after = 0;

    if (at == 0 || at > len) return 0;
    ch = src[at - 1];
    if (ch != '*' && ch != '`' && ch != '~') return 0;
    while (before < at && src[at - 1 - before] == ch) before++;
    while (at + after < len && src[at + after] == ch) after++;
    if (before != after) return 0;
    if (ch == '*' && before != 1 && before != 2) return 0;
    if (ch == '`' && before != 1) return 0;
    if (ch == '~' && before != 2) return 0;
    {
        int ok;
        yamd_doc_begin_transaction(doc);
        ok = yamd_doc_replace(doc, at, at + after, NULL, 0);
        if (ok) ok = yamd_doc_replace(doc, at - before, at, NULL, 0);
        if (ok) doc->caret = doc->anchor = at - before;
        yamd_doc_end_transaction(doc);
        return ok;
    }
}

static int backspace_table(yamd_doc *doc, yamd_md_node *cell, const char *src) {
    size_t caret = doc->caret;
    size_t from;
    /* An empty cell has no text to delete and the caret must not walk over
     * the pipe and padding into the previous cell. */
    if (!cell->first_child && (!cell->literal || cell->literal_len == 0)) return 0;
    if (caret <= cell->start) return 0;
    from = yamd_grapheme_prev(src, doc->len, caret);
    if (from < cell->start) from = cell->start;
    if (from >= caret) return 0;
    return replace_with(doc, from, caret, "", 0, from);
}

/* Returns 1 when it edited, 0 when the key is handled without an edit, and -1
 * when Backspace is a plain character deletion here. */
static int backspace_item(yamd_doc *doc, yamd_md_node *item, const char *src, size_t len) {
    yamd_md_node *para = item_paragraph(item);
    size_t caret = doc->caret;
    size_t ls = 0, le = 0, next = 0;
    size_t content, bl = 0;
    const char *brk = doc_break(doc, &bl);

    line_at(src, len, caret, &ls, &le, &next);
    (void)next;
    content = (para && para->start >= ls && para->start <= le) ? para->start
                                                              : item_line_content(item, src, le);
    if (caret == content) {
        /* Start of the item's own line: remove the marker and make the text a
         * paragraph. A second item also needs its own paragraph break so it
         * does not become a lazy continuation of the previous item. */
        if (item->prev && item->prev->type == YAMD_MD_ITEM)
            return replace_with(doc, ls, caret, brk, bl, ls + bl);
        return replace_with(doc, ls, caret, "", 0, ls);
    }
    if (caret == ls && ls > content) {
        /* A continuation line of the item's paragraph: join it with the line
         * above. */
        size_t pe = break_before(src, ls);
        if (pe < ls) return replace_with(doc, pe, ls, "", 0, pe);
    }
    return -1;
}

static int backspace_quote(yamd_doc *doc, const char *src, size_t len) {
    size_t caret = doc->caret;
    size_t ls = 0, le = 0, next = 0, pfx, j;
    line_at(src, len, caret, &ls, &le, &next);
    (void)next;
    pfx = quote_prefix_end(src, ls, le);
    if (pfx <= ls || caret != pfx) return 0;
    /* Remove the innermost "> " marker: the last '>' before the caret and the
     * single space that follows it. */
    j = caret;
    while (j > ls && (src[j - 1] == ' ' || src[j - 1] == '\t')) j--;
    if (j <= ls || src[j - 1] != '>') return 0;
    return replace_with(doc, j - 1, caret, "", 0, j - 1);
}

/* Returns 1 when it edited, 0 when the key is handled without an edit, and -1
 * when Backspace is a plain character deletion here. */
static int backspace_para_or_heading(yamd_doc *doc, yamd_md_node *node, const char *src,
                                     size_t len) {
    size_t caret = doc->caret;
    size_t ls = 0, le = 0, next = 0;

    line_at(src, len, caret, &ls, &le, &next);
    (void)le;
    (void)next;
    if (node->type == YAMD_MD_HEADING) {
        if (caret != node->content_start) return -1;
        {
            yamd_md_node *prev = node->prev;
            if (prev && (prev->type == YAMD_MD_PARAGRAPH || prev->type == YAMD_MD_HEADING)) {
                size_t pe = content_tail(src, prev->start, prev->end);
                if (pe <= caret) return replace_with(doc, pe, caret, "", 0, pe);
                return -1;
            }
            if (node->start < node->content_start)
                return replace_with(doc, node->start, node->content_start, "", 0, node->start);
        }
        return -1;
    }
    /* Paragraph: at a source line start Backspace joins with the line/block
     * before it. */
    if (caret != ls) return -1;
    if (ls > node->start) {
        size_t pe = break_before(src, ls);
        if (pe < ls) return replace_with(doc, pe, ls, "", 0, pe);
        return -1;
    }
    {
        yamd_md_node *prev = node->prev;
        if (prev && (prev->type == YAMD_MD_PARAGRAPH || prev->type == YAMD_MD_HEADING)) {
            size_t pe = content_tail(src, prev->start, prev->end);
            if (pe <= caret) return replace_with(doc, pe, caret, "", 0, pe);
        }
    }
    return -1;
}

static int edit_backspace_impl(yamd_doc *doc, yamd_md_document *given) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *root, *cell, *fenced, *item, *para;
    const char *src;
    size_t len = 0, caret, mlen = 0;
    int changed, owned = 0;

    if (!doc) return 0;
    if (doc->caret != doc->anchor) return yamd_doc_backspace(doc);
    caret = doc->caret;
    if (caret == 0) return 0;
    src = yamd_doc_text(doc);
    if (!src) return 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (given && yamd_md_source(given, &mlen) && mlen == doc->len) {
        md = given;
    } else {
        md = yamd_md_parse(src, doc->len, &options);
        owned = 1;
    }
    if (!md) return yamd_doc_backspace(doc);
    src = yamd_md_source(md, &len);
    root = edit_block_at(md, caret);

    cell = cell_for_pos(root, src, len, caret);
    if (cell) {
        changed = backspace_table(doc, cell, src);
        if (owned) yamd_md_free(md);
        return changed;
    }
    if (find_type(root, caret, YAMD_MD_TABLE)) {
        if (owned) yamd_md_free(md);
        return 0;
    }
    {
        yamd_md_type types[3];
        types[0] = YAMD_MD_CODE_BLOCK;
        types[1] = YAMD_MD_MATH_BLOCK;
        types[2] = YAMD_MD_DIAGRAM_BLOCK;
        fenced = find_deep(root, caret, types, 3);
    }
    if (fenced) {
        size_t start = 0, end = 0;
        int ok = block_span(fenced, src, len, &start, &end);
        if (ok && fenced->type == YAMD_MD_CODE_BLOCK && fenced->fenced &&
            fenced->parent && fenced->parent->type == YAMD_MD_DOCUMENT &&
            fenced_block_blank(src, start, end) && caret >= start && caret <= end) {
            int removed = delete_empty_fenced_block(doc, fenced, src, len);
            if (owned) yamd_md_free(md);
            return removed;
        }
        if (owned) yamd_md_free(md);
        if (ok && (caret <= start || caret > end)) return 0;
        return yamd_doc_backspace(doc);
    }
    if (remove_empty_pair(doc, src, len, caret)) {
        if (owned) yamd_md_free(md);
        return 1;
    }
    item = item_at(root, src, len, caret);
    if (item) {
        changed = backspace_item(doc, item, src, len);
        if (owned) yamd_md_free(md);
        if (changed >= 0) return changed;
        return yamd_doc_backspace(doc);
    }
    if ((find_type(root, caret, YAMD_MD_BLOCK_QUOTE) || line_is_quote(src, len, caret)) &&
        backspace_quote(doc, src, len)) {
        if (owned) yamd_md_free(md);
        return 1;
    }
    para = find_two(root, caret, YAMD_MD_PARAGRAPH, YAMD_MD_HEADING);
    if (para) {
        changed = backspace_para_or_heading(doc, para, src, len);
        if (owned) yamd_md_free(md);
        if (changed >= 0) return changed;
        return yamd_doc_backspace(doc);
    }
    if (owned) yamd_md_free(md);
    return yamd_doc_backspace(doc);
}

/* ---- Delete rules (the mirror image of Backspace) ---- */

static int delete_table(yamd_doc *doc, yamd_md_node *cell, const char *src) {
    size_t caret = doc->caret;
    size_t to;
    if (!cell->first_child && (!cell->literal || cell->literal_len == 0)) return 0;
    if (caret >= cell->end) return 0;
    to = yamd_grapheme_next(src, doc->len, caret);
    if (to > cell->end) to = cell->end;
    if (to <= caret) return 0;
    return replace_with(doc, caret, to, "", 0, caret);
}

/* Returns 1 edited, 0 handled no-op, -1 fall through to plain Delete. */
static int delete_item(yamd_doc *doc, yamd_md_node *item, const char *src, size_t len) {
    yamd_md_node *para = item_paragraph(item);
    size_t caret = doc->caret;
    size_t pe, ls = 0, le = 0, next = 0;

    if (!para) return -1;
    pe = content_tail(src, para->start, para->end);
    if (caret < pe) {
        line_at(src, len, caret, &ls, &le, &next);
        (void)ls;
        if (caret == le && next > caret)
            return replace_with(doc, caret, next, "", 0, caret);
        return -1;
    }
    if (caret != pe) return -1;
    if (item_has_sublist(item)) return 0;
    {
        yamd_md_node *nb = item->next;
        if (nb && nb->type == YAMD_MD_ITEM) {
            yamd_md_node *np = item_paragraph(nb);
            size_t target;
            if (np) {
                target = np->start;
            } else {
                size_t nls = 0, nle = 0, nnext = 0;
                line_at(src, len, nb->start, &nls, &nle, &nnext);
                (void)nls;
                (void)nnext;
                target = item_line_content(nb, src, nle);
            }
            if (target > caret) return replace_with(doc, caret, target, "", 0, caret);
            return 0;
        }
    }
    if (rest_is_blank(src, caret, len)) return 0;
    return -1;
}

/* Returns 1 edited, 0 handled no-op, -1 fall through to plain Delete. */
static int delete_quote(yamd_doc *doc, const char *src, size_t len) {
    size_t caret = doc->caret;
    size_t ls = 0, le = 0, next = 0, nls = 0, nle = 0, nnext = 0, npfx;

    line_at(src, len, caret, &ls, &le, &next);
    if (quote_prefix_end(src, ls, le) <= ls) return -1;
    if (caret != le) return -1;
    if (next <= caret || next >= len) return 0;
    line_at(src, len, next, &nls, &nle, &nnext);
    (void)nnext;
    npfx = quote_prefix_end(src, nls, nle);
    if (npfx <= nls) return 0;
    if (caret < npfx) return replace_with(doc, caret, npfx, "", 0, caret);
    return 0;
}

/* Returns 1 edited, 0 handled no-op, -1 fall through to plain Delete. */
static int delete_para_or_heading(yamd_doc *doc, yamd_md_node *node, const char *src,
                                  size_t len) {
    size_t caret = doc->caret;
    size_t pe = content_tail(src, node->start, node->end);
    size_t ls = 0, le = 0, nxt = 0;

    line_at(src, len, caret, &ls, &le, &nxt);
    (void)ls;
    if (caret < pe) {
        /* Inside the block: only the end of an embedded source line has a
         * structural answer (join it with the next line). */
        if (caret == le && nxt > caret)
            return replace_with(doc, caret, nxt, "", 0, caret);
        return -1;
    }
    if (caret != pe) return -1;
    {
        yamd_md_node *nb = node->next;
        if (nb && (nb->type == YAMD_MD_PARAGRAPH || nb->type == YAMD_MD_HEADING)) {
            size_t target = nb->type == YAMD_MD_HEADING ? nb->content_start : nb->start;
            if (target > caret) return replace_with(doc, caret, target, "", 0, caret);
            return 0;
        }
    }
    if (rest_is_blank(src, caret, len)) return 0;
    return -1;
}

static int edit_delete_impl(yamd_doc *doc, yamd_md_document *given) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *root, *cell, *fenced, *item, *para;
    const char *src;
    size_t len = 0, caret, mlen = 0;
    int changed, owned = 0;

    if (!doc) return 0;
    if (doc->caret != doc->anchor) return yamd_doc_delete(doc);
    caret = doc->caret;
    if (caret >= doc->len) return 0;
    src = yamd_doc_text(doc);
    if (!src) return 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (given && yamd_md_source(given, &mlen) && mlen == doc->len) {
        md = given;
    } else {
        md = yamd_md_parse(src, doc->len, &options);
        owned = 1;
    }
    if (!md) return yamd_doc_delete(doc);
    src = yamd_md_source(md, &len);
    root = edit_block_at(md, caret);

    cell = cell_for_pos(root, src, len, caret);
    if (cell) {
        changed = delete_table(doc, cell, src);
        if (owned) yamd_md_free(md);
        return changed;
    }
    if (find_type(root, caret, YAMD_MD_TABLE)) {
        if (owned) yamd_md_free(md);
        return 0;
    }
    {
        yamd_md_type types[3];
        types[0] = YAMD_MD_CODE_BLOCK;
        types[1] = YAMD_MD_MATH_BLOCK;
        types[2] = YAMD_MD_DIAGRAM_BLOCK;
        fenced = find_deep(root, caret, types, 3);
    }
    if (fenced) {
        size_t start = 0, end = 0;
        int ok = block_span(fenced, src, len, &start, &end);
        if (ok && fenced->type == YAMD_MD_CODE_BLOCK && fenced->fenced &&
            fenced->parent && fenced->parent->type == YAMD_MD_DOCUMENT &&
            fenced_block_blank(src, start, end) && caret >= start && caret <= end) {
            int removed = delete_empty_fenced_block(doc, fenced, src, len);
            if (owned) yamd_md_free(md);
            return removed;
        }
        if (owned) yamd_md_free(md);
        if (ok && (caret < start || caret >= end)) return 0;
        return yamd_doc_delete(doc);
    }
    if (remove_empty_pair(doc, src, len, caret)) {
        if (owned) yamd_md_free(md);
        return 1;
    }
    item = item_at(root, src, len, caret);
    if (item) {
        changed = delete_item(doc, item, src, len);
        if (owned) yamd_md_free(md);
        if (changed >= 0) return changed;
        return yamd_doc_delete(doc);
    }
    if (find_type(root, caret, YAMD_MD_BLOCK_QUOTE) || line_is_quote(src, len, caret)) {
        changed = delete_quote(doc, src, len);
        if (changed > 0) {
            if (owned) yamd_md_free(md);
            return 1;
        }
        if (changed == 0) {
            if (owned) yamd_md_free(md);
            return 0;
        }
    }
    para = find_two(root, caret, YAMD_MD_PARAGRAPH, YAMD_MD_HEADING);
    if (para) {
        changed = delete_para_or_heading(doc, para, src, len);
        if (owned) yamd_md_free(md);
        if (changed >= 0) return changed;
        return yamd_doc_delete(doc);
    }
    if (owned) yamd_md_free(md);
    return yamd_doc_delete(doc);
}

/* ---- Tab / Shift+Tab rules (docs/03 §3.6.2) ---- */

/* Shifts every non-blank line of `item` (its marker line through the last
 * line of its range, sub-lists included) right by `step` spaces or left by up
 * to `step` spaces / one tab. Edits run bottom-up in one transaction, and
 * yamd_doc_replace maps the caret through each one. */
static int shift_item_lines(yamd_doc *doc, const yamd_md_node *item, int add, size_t step,
                            int new_number) {
    const char *src = yamd_doc_text(doc);
    size_t len = doc->len;
    size_t first_ls = 0, first_le = 0, first_next = 0, last_pos, last_ls, ls;
    int changed = 0;

    if (step == 0) step = 2;
    line_at(src, len, item->start, &first_ls, &first_le, &first_next);
    (void)first_le;
    (void)first_next;
    last_pos = item->end;
    while (last_pos > item->start &&
           (src[last_pos - 1] == '\n' || src[last_pos - 1] == '\r'))
        last_pos--;
    if (last_pos > len) last_pos = len;
    line_at(src, len, last_pos, &last_ls, &first_le, &first_next);
    (void)first_le;
    (void)first_next;

    yamd_doc_begin_transaction(doc);
    ls = last_ls;
    for (;;) {
        size_t lstart = 0, lend = 0, lnext = 0;
        /* Every yamd_doc_replace may reallocate the materialized buffer, so
         * the source pointer and the line bounds are re-read after each edit:
         * using the old `src` below is a use-after-free (found by the 24-hour
         * fuzz soak). Edits are bottom-up, so lines above `ls` keep their
         * offsets and `ls`/`first_ls` stay valid as line starts. */
        src = yamd_doc_text(doc);
        len = doc->len;
        line_at(src, len, ls, &lstart, &lend, &lnext);
        (void)lnext;
        /* The item's own marker line may need its ordered number rewritten:
         * nesting starts a new list at 1 (so it can interrupt the previous
         * item's paragraph without a blank line), and un-nesting renumbers it
         * after the item that owns its parent list. */
        if (new_number > 0 && lstart == first_ls && item->ordered) {
            char numbuf[16];
            size_t dstart = item->start, dlen = 0;
            int nl;
            while (dstart + dlen < len && src[dstart + dlen] >= '0' &&
                   src[dstart + dlen] <= '9')
                dlen++;
            nl = snprintf(numbuf, sizeof numbuf, "%d", new_number);
            if (dlen > 0 && nl > 0 &&
                ((size_t)nl != dlen || memcmp(src + dstart, numbuf, dlen) != 0)) {
                if (!yamd_doc_replace(doc, dstart, dstart + dlen, numbuf, (size_t)nl))
                    break;
                changed = 1;
                /* The number changed length: refresh src and this line's end
                 * before the indent step reads them. */
                src = yamd_doc_text(doc);
                len = doc->len;
                line_at(src, len, lstart, &lstart, &lend, &lnext);
                (void)lnext;
            }
        }
        if (!only_blanks(src, lstart, lend)) {
            if (add) {
                char pad[32];
                size_t k = step >= sizeof pad ? sizeof pad - 1 : step;
                memset(pad, ' ', k);
                if (!yamd_doc_replace(doc, lstart, lstart, pad, k)) break;
                changed = 1;
            } else {
                size_t rm = 0;
                if (src[lstart] == '\t') {
                    rm = 1;
                } else {
                    while (rm < step && lstart + rm < lend && src[lstart + rm] == ' ')
                        rm++;
                }
                if (rm > 0) {
                    if (!yamd_doc_replace(doc, lstart, lstart + rm, NULL, 0)) break;
                    changed = 1;
                }
            }
        }
        if (ls <= first_ls) break;
        {
            size_t prev_end, prev_ls = 0, a = 0, b = 0;
            src = yamd_doc_text(doc);
            len = doc->len;
            prev_end = break_before(src, ls);
            line_at(src, len, prev_end, &prev_ls, &a, &b);
            (void)a;
            (void)b;
            if (prev_ls >= ls) break;
            ls = prev_ls;
        }
    }
    yamd_doc_end_transaction(doc);
    doc->anchor = doc->caret;
    return changed;
}

/* Finds the fenced code block whose node range holds `pos`, via the top-level
 * dense block at `pos`. Indented (non-fenced) code blocks return NULL. */
static yamd_md_node *fenced_code_at(yamd_md_document *md, size_t pos) {
    yamd_md_node *root = edit_block_at(md, pos);
    yamd_md_node *b;
    if (!root) return NULL;
    b = find_type(root, pos, YAMD_MD_CODE_BLOCK);
    if (!b || !b->fenced) return NULL;
    return b;
}

/* Source bounds of a fenced code block's content lines:
 * [lo, hi) spans complete physical content lines, so the opening fence line is
 * entirely below `lo` and the closing fence line is at or after `hi`.
 * `*first_ls` / `*last_ls` are the first and last content line starts.
 * Returns 0 when the block is not fenced code or has no content lines. */
static int code_content_bounds(const yamd_md_node *block, const char *src, size_t len,
                               size_t *first_ls, size_t *last_ls, size_t *lo, size_t *hi) {
    size_t open_ls = 0, open_le = 0, open_next = 0;
    size_t region_end = 0, last_content_ls = 0, le = 0, next = 0, probe;

    if (!block || block->type != YAMD_MD_CODE_BLOCK || !block->fenced || !src ||
        !first_ls || !last_ls || !lo || !hi)
        return 0;
    line_at(src, len, block->start < len ? block->start : len, &open_ls, &open_le, &open_next);
    (void)open_ls;
    (void)open_le;
    if (block->fence_close_end > 0) {
        size_t p = block->fence_close_end > len ? len : block->fence_close_end;
        size_t q = p, cls = 0, cle = 0, cnext = 0;
        if (q > 0 && src[q - 1] == '\n') q--;
        if (q > 0 && src[q - 1] == '\r') q--;
        line_at(src, len, q, &cls, &cle, &cnext);
        (void)cnext;
        (void)cle;
        if (cls > len) return 0;
        region_end = cls;
    } else {
        region_end = block->end > len ? len : block->end;
    }
    if (open_next >= region_end) return 0;

    probe = region_end;
    if (probe > 0 && src[probe - 1] == '\n') probe--;
    if (probe > 0 && src[probe - 1] == '\r') probe--;
    line_at(src, len, probe, &last_content_ls, &le, &next);
    (void)le;
    (void)next;
    if (last_content_ls < open_next || last_content_ls >= region_end) return 0;
    *first_ls = open_next;
    *last_ls = last_content_ls;
    *lo = open_next;
    *hi = region_end;
    return 1;
}

/* First and last line starts covered by [a, b): the line holding `b` is
 * excluded when `b > a` and `b` sits exactly at a physical line start. */
static int selection_line_bounds(const char *src, size_t len, size_t a, size_t b,
                                 size_t *first_ls, size_t *last_ls) {
    size_t le = 0, next = 0, probe = b;
    if (!src || !first_ls || !last_ls || a > b || b > len) return 0;
    line_at(src, len, a, first_ls, &le, &next);
    if (b > a && b > 0 &&
        (src[b - 1] == '\n' || (src[b - 1] == '\r' && (b >= len || src[b] != '\n')))) {
        probe = break_before(src, b);
    }
    line_at(src, len, probe, last_ls, &le, &next);
    return *first_ls <= *last_ls;
}

/* Start of code indentation on a content line [ls, le): for a fenced block
 * nested in block quotes / list items, skips the container prefix first so
 * added spaces land inside the container and outdent never eats `> `. */
static size_t code_line_body(const yamd_md_node *block, const char *src, size_t ls, size_t le) {
    const yamd_md_node *anc[64];
    const yamd_md_node *p;
    size_t body = ls;
    int n = 0, k;

    for (p = block ? block->parent : NULL; p && n < 64; p = p->parent) {
        if (p->type == YAMD_MD_DOCUMENT) break;
        anc[n++] = p;
    }
    for (k = n; k > 0; k--) {
        const yamd_md_node *a = anc[k - 1];
        if (a->type == YAMD_MD_BLOCK_QUOTE) {
            int s = 0;
            while (s < 3 && body < le && src[body] == ' ') {
                body++;
                s++;
            }
            if (body < le && src[body] == '>') {
                body++;
                if (body < le && (src[body] == ' ' || src[body] == '\t')) body++;
            }
        } else if (a->type == YAMD_MD_ITEM) {
            int off = a->marker_offset + a->padding;
            size_t spaces = off > 0 ? (size_t)off : 0, s = 0;
            while (s < spaces && body < le && src[body] == ' ') {
                body++;
                s++;
            }
        }
    }
    return body;
}

/* Applies +4-space indent or up-to-4-space outdent to content lines from line
 * start `first_ls` through line start `last_ls` (inclusive), bottom-up inside
 * one transaction. `block` and `first_ls`/`last_ls` must come from the caller's
 * parse before any edit; only line-prefix bytes change, so line starts above
 * the current line never move. */
static int indent_code_lines(yamd_doc *doc, const yamd_md_node *block, size_t first_ls,
                             size_t last_ls, int outdent) {
    int changed = 0;
    size_t ls;

    if (!doc || !block || first_ls > last_ls || first_ls >= doc->len) return 0;
    ls = last_ls;
    yamd_doc_begin_transaction(doc);
    for (;;) {
        const char *src = yamd_doc_text(doc);
        size_t lstart = 0, lend = 0, lnext = 0, body;
        if (!src || ls > doc->len) break;
        line_at(src, doc->len, ls, &lstart, &lend, &lnext);
        (void)lnext;
        if (lstart != ls || lstart < first_ls) break;
        body = code_line_body(block, src, lstart, lend);
        if (outdent) {
            size_t rm = 0;
            while (rm < 4 && body + rm < lend && src[body + rm] == ' ') rm++;
            if (rm == 0 && body < lend && src[body] == '\t') rm = 1;
            if (rm > 0) {
                if (!yamd_doc_replace(doc, body, body + rm, NULL, 0)) break;
                changed = 1;
            }
        } else {
            static const char pad4[] = "    ";
            if (!yamd_doc_replace(doc, body, body, pad4, sizeof pad4 - 1)) break;
            changed = 1;
        }
        if (lstart <= first_ls) break;
        {
            size_t prev_end, prev_ls = 0, a = 0, b = 0;
            src = yamd_doc_text(doc);
            if (!src) break;
            prev_end = break_before(src, lstart);
            if (prev_end >= lstart) break;
            line_at(src, doc->len, prev_end, &prev_ls, &a, &b);
            (void)a;
            (void)b;
            if (prev_ls >= lstart || prev_ls < first_ls) break;
            ls = prev_ls;
        }
    }
    yamd_doc_end_transaction(doc);
    if (doc->caret > doc->len) doc->caret = doc->len;
    if (doc->anchor > doc->len) doc->anchor = doc->len;
    return changed;
}

/* Outdents a code/math/diagram line by one level; returns 1 when it removed
 * something. */
static int outdent_code_line(yamd_doc *doc, size_t caret) {
    const char *src = yamd_doc_text(doc);
    size_t len = doc->len;
    size_t ls = 0, le = 0, next = 0, rm = 0;

    line_at(src, len, caret, &ls, &le, &next);
    (void)next;
    if (src[ls] == '\t') {
        rm = 1;
    } else {
        while (rm < 2 && ls + rm < le && src[ls + rm] == ' ') rm++;
    }
    if (rm == 0) return 0;
    return replace_with(doc, ls, ls + rm, NULL, 0, caret > ls + rm ? caret - rm : ls);
}

static int edit_tab_impl(yamd_doc *doc, int outdent, yamd_md_document *given) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *root, *cell, *fenced, *item, *para;
    const char *src;
    size_t len = 0, caret, mlen = 0;
    int owned = 0;

    if (!doc) return -1;
    caret = doc->caret;
    src = yamd_doc_text(doc);
    if (!src) return -1;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (given && yamd_md_source(given, &mlen) && mlen == doc->len) {
        md = given;
    } else {
        md = yamd_md_parse(src, doc->len, &options);
        owned = 1;
    }
    if (!md) return -1;
    src = yamd_md_source(md, &len);
    if (!src) {
        if (owned) yamd_md_free(md);
        return -1;
    }
    /* FR-WYS-022: a multi-line selection fully inside one fenced code block
     * shifts all its covered content lines together. Collapsed selections and
     * selections spanning other blocks keep the legacy path below. */
    {
        size_t sel_a = 0, sel_b = 0, k;
        if (yamd_doc_selection(doc, &sel_a, &sel_b) && sel_a < sel_b && sel_b <= len) {
            int has_break = 0;
            for (k = sel_a; k < sel_b; k++) {
                if (src[k] == '\n' || src[k] == '\r') {
                    has_break = 1;
                    break;
                }
            }
            if (has_break) {
                yamd_md_node *cb = fenced_code_at(md, sel_a);
                size_t f = 0, l = 0, lo = 0, hi = 0, tf = 0, tl = 0;
                if (cb && code_content_bounds(cb, src, len, &f, &l, &lo, &hi) &&
                    sel_a >= lo && sel_b <= hi &&
                    selection_line_bounds(src, len, sel_a, sel_b, &tf, &tl)) {
                    if (tf < lo) tf = lo;
                    if (tl > l) tl = l;
                    if (tf <= tl && tf >= lo && tl <= l) {
                        int changed = indent_code_lines(doc, cb, tf, tl, outdent);
                        if (owned) yamd_md_free(md);
                        return changed;
                    }
                }
            }
        }
    }
    root = edit_block_at(md, caret);

    cell = cell_for_pos(root, src, len, caret);
    if (cell || find_type(root, caret, YAMD_MD_TABLE)) {
        if (owned) yamd_md_free(md);
        return 0;
    }
    {
        yamd_md_type types[3];
        types[0] = YAMD_MD_CODE_BLOCK;
        types[1] = YAMD_MD_MATH_BLOCK;
        types[2] = YAMD_MD_DIAGRAM_BLOCK;
        fenced = find_deep(root, caret, types, 3);
    }
    if (fenced) {
        size_t start = 0, end = 0;
        if (block_span(fenced, src, len, &start, &end) && caret >= start && caret < end) {
            int changed;
            if (owned) yamd_md_free(md);
            if (outdent) return outdent_code_line(doc, caret);
            changed = yamd_doc_insert(doc, "  ", 2);
            return changed ? 1 : 0;
        }
    }
    item = item_at(root, src, len, caret);
    if (item) {
        size_t step = item->padding > 0 ? (size_t)item->padding : 2;
        int changed;
        if (!outdent) {
            /* An item nests under the item before it: the step is that parent's
             * padding, and an ordered item starts a new nested list at 1 so the
             * parser sees a list interrupting the paragraph. The first item of a
             * list has nothing to nest under, so Tab is a no-op there. */
            if (!item->prev || item->prev->type != YAMD_MD_ITEM) {
                if (owned) yamd_md_free(md);
                return 0;
            }
            if (item->prev->padding > 0) step = (size_t)item->prev->padding;
            changed = shift_item_lines(doc, item, 1, step, item->ordered ? 1 : 0);
            if (owned) yamd_md_free(md);
            return changed;
        }
        {
            /* A nested item has whitespace before its marker on the line; the
             * parser's marker_offset is relative to its container and is 0 for
             * every item here, so the source line is the truth. */
            size_t ls = 0, le = 0, next = 0;
            int nested;
            line_at(src, len, item->start, &ls, &le, &next);
            (void)le;
            (void)next;
            nested = ls < item->start;
            if (nested) {
                yamd_md_node *owner = (item->parent && item->parent->type == YAMD_MD_LIST)
                                          ? item->parent->parent
                                          : NULL;
                int new_number = 0;
                if (owner && owner->type == YAMD_MD_ITEM) {
                    if (owner->padding > 0) step = (size_t)owner->padding;
                    if (item->ordered && owner->ordered &&
                        owner->list_delim == item->list_delim) {
                        int on = marker_number(owner, src, len);
                        if (on > 0 && on < 100000000) new_number = on + 1;
                    }
                }
                changed = shift_item_lines(doc, item, 0, step, new_number);
                if (owned) yamd_md_free(md);
                return changed;
            }
        }
        /* Outermost item: Shift+Tab turns it into a paragraph. */
        {
            yamd_md_node *p = item_paragraph(item);
            size_t ls = 0, le = 0, next = 0, content;
            int ok, prev_item;
            line_at(src, len, item->start, &ls, &le, &next);
            (void)next;
            content = (p && p->start >= ls && p->start <= le)
                          ? p->start
                          : item_line_content(item, src, le);
            if (content <= ls) {
                if (owned) yamd_md_free(md);
                return 0;
            }
            prev_item = item->prev && item->prev->type == YAMD_MD_ITEM;
            if (owned) yamd_md_free(md);
            yamd_doc_begin_transaction(doc);
            if (prev_item) {
                size_t bl = 0;
                const char *brk = doc_break(doc, &bl);
                ok = yamd_doc_replace(doc, ls, content, brk, bl);
            } else {
                ok = yamd_doc_replace(doc, ls, content, NULL, 0);
            }
            yamd_doc_end_transaction(doc);
            if (ok) doc->anchor = doc->caret;
            return ok;
        }
    }
    para = find_two(root, caret, YAMD_MD_PARAGRAPH, YAMD_MD_HEADING);
    if (para) {
        if (owned) yamd_md_free(md);
        if (outdent) return 0;
        return yamd_doc_insert(doc, "\t", 1) ? 1 : 0;
    }
    if (owned) yamd_md_free(md);
    return -1;
}

int yamd_edit_enter(yamd_doc *doc, int shift) {
    return edit_enter_impl(doc, shift, NULL);
}

int yamd_edit_enter_md(yamd_doc *doc, int shift, struct yamd_md_document *md) {
    return edit_enter_impl(doc, shift, md);
}

int yamd_edit_backspace(yamd_doc *doc) {
    return edit_backspace_impl(doc, NULL);
}

int yamd_edit_backspace_md(yamd_doc *doc, struct yamd_md_document *md) {
    return edit_backspace_impl(doc, md);
}

int yamd_edit_delete(yamd_doc *doc) {
    return edit_delete_impl(doc, NULL);
}

int yamd_edit_delete_md(yamd_doc *doc, struct yamd_md_document *md) {
    return edit_delete_impl(doc, md);
}

int yamd_edit_tab(yamd_doc *doc, int outdent) {
    return edit_tab_impl(doc, outdent, NULL);
}

int yamd_edit_tab_md(yamd_doc *doc, int outdent, struct yamd_md_document *md) {
    return edit_tab_impl(doc, outdent, md);
}

int yamd_edit_code_autoindent(yamd_doc *doc, int outdent, int whole_block) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_md_node *block = NULL;
    const char *src;
    size_t len = 0, first = 0, last = 0, lo = 0, hi = 0;
    int changed;

    if (!doc) return 0;
    src = yamd_doc_text(doc);
    if (!src && doc->len > 0) return 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(src ? src : "", doc->len, &options);
    if (!md) return 0;
    src = yamd_md_source(md, &len);
    if (!src) {
        yamd_md_free(md);
        return 0;
    }

    if (whole_block) {
        size_t pos = doc->caret > len ? len : doc->caret;
        block = fenced_code_at(md, pos);
        if (!block || !code_content_bounds(block, src, len, &first, &last, &lo, &hi)) {
            yamd_md_free(md);
            return 0;
        }
        (void)lo;
        (void)hi;
    } else {
        size_t a = 0, b = 0, sf = 0, sl = 0;
        if (yamd_doc_selection(doc, &a, &b)) {
            if (a > len) a = len;
            if (b > len) b = len;
        } else {
            a = b = doc->caret > len ? len : doc->caret;
        }
        block = fenced_code_at(md, a);
        if (!block || !code_content_bounds(block, src, len, &first, &last, &lo, &hi) ||
            !selection_line_bounds(src, len, a, b, &sf, &sl)) {
            yamd_md_free(md);
            return 0;
        }
        if (sf < lo) sf = lo;
        if (sl > last) sl = last;
        if (sf > sl || sf < lo || sl < first || sl >= hi) {
            yamd_md_free(md);
            return 0;
        }
        first = sf;
        last = sl;
    }

    changed = indent_code_lines(doc, block, first, last, outdent);
    yamd_md_free(md);
    return changed;
}

/* ---- task checkbox toggle ---- */

int yamd_edit_toggle_task(yamd_doc *doc, size_t marker_start) {
    const char *src;
    char now;
    int ok;

    if (!doc) return 0;
    src = yamd_doc_text(doc);
    if (!src || marker_start + 2 >= doc->len) return 0;
    if (src[marker_start] != '[' || src[marker_start + 2] != ']') return 0;
    if (src[marker_start + 1] == ' ') now = 'x';
    else if (src[marker_start + 1] == 'x' || src[marker_start + 1] == 'X') now = ' ';
    else return 0;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, marker_start + 1, marker_start + 2, &now, 1);
    yamd_doc_end_transaction(doc);
    if (ok) doc->anchor = doc->caret;
    return ok;
}


/* Inserts an empty table as its own block at the caret (FR-TBL-001, Ctrl+T).
 * A blank document or an empty paragraph slot is replaced; inside any other
 * block the table follows that block, separated from its neighbours by blank
 * lines. The caret goes after "| " of the header row's first cell. */
int yamd_edit_insert_table(yamd_doc *doc, int rows, int cols) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *block = NULL;
    const char *src;
    const char *brk;
    size_t bl = 0, n = 0, i, tlen, out_len = 0, start, end, prefix = 0, suffix, caret;
    size_t bs = 0, be = 0;
    char table[8192], out[8500];
    int r, c, blank_doc, blank_block = 0, has_block = 0;

    if (!doc || rows < 1 || rows > 64 || cols < 1 || cols > 32) return 0;
    src = yamd_doc_text(doc);
    if (!src) return 0;
    brk = doc_break(doc, &bl);

    /* The table text, joined by the document's own line break:
     * header row, delimiter row, rows - 1 body rows. */
    table[n++] = '|';
    for (c = 0; c < cols; c++) {
        table[n++] = ' ';
        table[n++] = ' ';
        table[n++] = '|';
    }
    memcpy(table + n, brk, bl);
    n += bl;
    table[n++] = '|';
    for (c = 0; c < cols; c++) {
        memcpy(table + n, " --- |", 6);
        n += 6;
    }
    for (r = 1; r < rows; r++) {
        memcpy(table + n, brk, bl);
        n += bl;
        table[n++] = '|';
        for (c = 0; c < cols; c++) {
            memcpy(table + n, "  |", 3);
            n += 3;
        }
    }
    tlen = n;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (src && doc->len) md = yamd_md_parse(src, doc->len, &options);
    if (md) {
        block = edit_block_at(md, doc->caret);
        if (block) {
            has_block = 1;
            bs = block->start;
            be = block->end > doc->len ? doc->len : block->end;
            blank_block = block->type == YAMD_MD_PARAGRAPH;
            for (i = bs; blank_block && i < be; i++)
                if (src[i] != ' ' && src[i] != '\t' && src[i] != '\n' && src[i] != '\r')
                    blank_block = 0;
        }
        yamd_md_free(md);
        block = NULL;
    }
    blank_doc = rest_is_blank(src, 0, doc->len);

    if (blank_doc) {
        start = 0;
        end = doc->len;
        suffix = bl;
    } else if (has_block && blank_block) {
        start = bs;
        end = be;
        suffix = bl;
    } else {
        /* After the block that holds the caret, with blank-line separation
         * before the table and after it when content follows directly. */
        start = end = has_block ? be : doc->len;
        if (start == 0 || src[start - 1] == '\n' || src[start - 1] == '\r') prefix = bl;
        else prefix = 2 * bl;
        if (start < doc->len && src[start] != '\n' && src[start] != '\r') suffix = 2 * bl;
        else suffix = bl;
    }
    if (prefix + tlen + suffix > sizeof out) return 0;
    if (prefix) {
        memcpy(out + out_len, brk, bl);
        out_len += bl;
        if (prefix == 2 * bl) {
            memcpy(out + out_len, brk, bl);
            out_len += bl;
        }
    }
    memcpy(out + out_len, table, tlen);
    out_len += tlen;
    memcpy(out + out_len, brk, bl);
    out_len += bl;
    if (suffix == 2 * bl) {
        memcpy(out + out_len, brk, bl);
        out_len += bl;
    }
    caret = start + prefix + 2;
    return replace_with(doc, start, end, out, out_len, caret);
}

/* Sets the info string of a top-level fenced code block (FR-CODE-001): replace
 * everything after the opening fence on its line with " <language>" (or
 * nothing when cleared). The block is located by its top-level index, which is
 * what the rendered view's hover controls carry; nested code blocks are not
 * addressed here. Invalid values leave the document untouched. */
/* Trims and validates a fence info string token for a new code block. */
static int edit_code_language_token(const char *language, char *out, size_t cap) {
    const char *s = language ? language : "";
    size_t start = 0, end = strlen(s), i, n = 0;
    while (s[start] == ' ' || s[start] == '\t') start++;
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t')) end--;
    if (!out || cap == 0 || end - start + 1 > cap) return 0;
    for (i = start; i < end; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || c == '`') return 0;
        out[n++] = (char)c;
    }
    out[n] = '\0';
    return 1;
}

/* Inserts an empty fenced code block (FR-CODE-001, Ctrl+Shift+K). Mirrors
 * table insertion's placement rules: a blank document or blank paragraph is
 * replaced, otherwise the block follows the caret's top-level block with
 * blank-line separation. A caret already in a fenced block is refused so the
 * new fence never nests inside another one. */
int yamd_edit_insert_code_block(yamd_doc *doc, const char *language) {
    yamd_md_options options;
    yamd_md_document *md = NULL;
    yamd_md_node *block = NULL;
    const char *src;
    const char *brk;
    size_t bl = 0, i, out_len = 0, start, end, prefix = 0, suffix, caret;
    size_t bs = 0, be = 0, lang_len, opening_len;
    char lang[128];
    char out[512];
    int blank_doc, blank_block = 0, has_block = 0;

    if (!doc) return 0;
    if (!edit_code_language_token(language, lang, sizeof lang)) return 0;
    lang_len = strlen(lang);
    src = yamd_doc_text(doc);
    if (!src) return 0;
    brk = doc_break(doc, &bl);

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (src && doc->len) md = yamd_md_parse(src, doc->len, &options);
    if (md) {
        block = edit_block_at(md, doc->caret);
        if (block) {
            has_block = 1;
            bs = block->start;
            be = block->end > doc->len ? doc->len : block->end;
            if (block->type == YAMD_MD_CODE_BLOCK) {
                yamd_md_free(md);
                return 0;
            }
            blank_block = block->type == YAMD_MD_PARAGRAPH;
            for (i = bs; blank_block && i < be; i++)
                if (src[i] != ' ' && src[i] != '\t' && src[i] != '\n' && src[i] != '\r')
                    blank_block = 0;
        }
        yamd_md_free(md);
    }
    blank_doc = rest_is_blank(src ? src : "", 0, doc->len);

    if (blank_doc) {
        start = 0;
        end = doc->len;
        suffix = bl;
    } else if (has_block && blank_block) {
        start = bs;
        end = be;
        suffix = bl;
    } else {
        start = end = has_block ? be : doc->len;
        if (start == 0 || src[start - 1] == '\n' || src[start - 1] == '\r') prefix = bl;
        else prefix = 2 * bl;
        if (start < doc->len && src[start] != '\n' && src[start] != '\r') suffix = 2 * bl;
        else suffix = bl;
    }

    if (prefix) {
        memcpy(out + out_len, brk, bl);
        out_len += bl;
        if (prefix == 2 * bl) {
            memcpy(out + out_len, brk, bl);
            out_len += bl;
        }
    }
    memcpy(out + out_len, "```", 3);
    out_len += 3;
    if (lang_len) {
        memcpy(out + out_len, lang, lang_len);
        out_len += lang_len;
    }
    memcpy(out + out_len, brk, bl);
    out_len += bl;
    memcpy(out + out_len, brk, bl);
    out_len += bl;
    memcpy(out + out_len, "```", 3);
    out_len += 3;
    memcpy(out + out_len, brk, bl);
    out_len += bl;
    if (suffix == 2 * bl) {
        memcpy(out + out_len, brk, bl);
        out_len += bl;
    }
    opening_len = 3 + lang_len + bl;
    caret = start + prefix + opening_len;
    return replace_with(doc, start, end, out, out_len, caret);
}

int yamd_edit_set_code_language(yamd_doc *doc, int block_index, const char *language) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_md_node *block;
    const char *src, *s = language ? language : "";
    size_t len = 0, start = 0, bs = 0, be = 0;
    size_t line_end, fence_end, i, n = 0, old_caret, old_anchor;
    char lang[128];
    char repl[132];
    int ok;

    if (!doc || block_index < 0) return 0;
    while (s[start] == ' ' || s[start] == '\t') start++;
    len = strlen(s);
    while (len > start && (s[len - 1] == ' ' || s[len - 1] == '\t')) len--;
    if (len - start + 1 > sizeof lang) return 0;
    for (i = start; i < len; i++) {
        if (s[i] == '\r' || s[i] == '\n' || ((unsigned char)s[i] < 0x20 && s[i] != '\t'))
            return 0;
        lang[n++] = s[i];
    }
    lang[n] = '\0';

    src = yamd_doc_text(doc);
    if (!src) return 0;
    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(src, doc->len, &options);
    if (!md) return 0;
    block = yamd_md_block_at(md, block_index, &bs, &be);
    if (!block || block->type != YAMD_MD_CODE_BLOCK || !block->fenced || block->fence_len <= 0) {
        yamd_md_free(md);
        return 0;
    }
    line_end = block->start;
    while (line_end < doc->len && src[line_end] != '\n' && src[line_end] != '\r') line_end++;
    fence_end = block->start + (size_t)block->fence_len;
    if (fence_end > line_end) {
        yamd_md_free(md);
        return 0;
    }
    if (block->fence_char == '`' && strchr(lang, '`')) {
        yamd_md_free(md);
        return 0;
    }
    if (n) {
        memcpy(repl, lang, n);
        i = n;
    } else {
        i = 0;
    }
    if (line_end - fence_end == i && (i == 0 || memcmp(src + fence_end, repl, i) == 0)) {
        yamd_md_free(md);
        return 0;
    }
    old_caret = doc->caret;
    old_anchor = doc->anchor;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, fence_end, line_end, repl, i);
    if (ok) {
        /* Keep the caret where it was: editing the language field must not
         * pull the caret (or the active block) out of the code block.
         * Positions after the replaced span follow the length delta; positions
         * inside it clamp to its new end. */
        long long delta = (long long)i - (long long)(line_end - fence_end);
        if (old_caret >= line_end)
            doc->caret = (size_t)((long long)old_caret + delta);
        else if (old_caret > fence_end)
            doc->caret = fence_end + i;
        else
            doc->caret = old_caret;
        if (old_anchor >= line_end)
            doc->anchor = (size_t)((long long)old_anchor + delta);
        else if (old_anchor > fence_end)
            doc->anchor = fence_end + i;
        else
            doc->anchor = old_anchor;
        if (doc->caret > doc->len) doc->caret = doc->len;
        if (doc->anchor > doc->len) doc->anchor = doc->len;
    }
    yamd_doc_end_transaction(doc);
    yamd_md_free(md);
    return ok;
}

/* ---- auto-pairing (FR-WYS-017) ------------------------------------------ */

static char pair_closer_for(char open) {
    switch (open) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    default: return 0;
    }
}

static int pair_is_closer(char c) { return c == ')' || c == ']' || c == '}'; }

static int pair_is_markdown_symmetric(char c) {
    return c == '*' || c == '~' || c == '`' || c == '_';
}

static int pair_is_markdown_wrap(char c) { return c == '=' || c == '$' || c == '^'; }

static int pair_insert_at_caret(yamd_doc *doc, size_t at, char open, char close) {
    char pair[2];
    pair[0] = open;
    pair[1] = close;
    if (!yamd_doc_replace(doc, at, at, pair, 2)) return 0;
    doc->caret = at + 1;
    doc->anchor = at + 1;
    return 1;
}

int yamd_edit_auto_pair(yamd_doc *doc, const char *text, size_t len, int brackets,
                        int markdown) {
    const char *src;
    char ch, open = 0, close = 0;
    size_t start, end, at, inner;

    if (!doc || !text || len != 1) return 0;
    ch = text[0];
    if ((unsigned char)ch >= 0x80) return 0;
    src = yamd_doc_text(doc);
    if (!src) src = "";

    /* A selection is wrapped by the pair this character opens. */
    if (yamd_doc_selection(doc, &start, &end)) {
        if (brackets) {
            open = pair_closer_for(ch);
            if (open) {
                close = open;
                open = ch;
            } else if (ch == '"' || ch == '\'') {
                open = close = ch;
            }
        }
        if (!open && markdown &&
            (pair_is_markdown_symmetric(ch) || pair_is_markdown_wrap(ch))) {
            open = close = ch;
        }
        if (!open) return 0;
        inner = end - start;
        if (inner > (size_t)-3) return 0;
        {
            char *buf = (char *)malloc(inner + 2);
            int ok;
            if (!buf) return 0;
            buf[0] = open;
            memcpy(buf + 1, src + start, inner);
            buf[inner + 1] = close;
            ok = yamd_doc_replace(doc, start, end, buf, inner + 2);
            free(buf);
            if (!ok) return 0;
        }
        doc->anchor = start + 1;
        doc->caret = start + 1 + inner;
        return 1;
    }

    at = doc->caret > doc->len ? doc->len : doc->caret;
    if (brackets) {
        open = pair_closer_for(ch);
        if (open) {
            close = open;
            open = ch;
            return pair_insert_at_caret(doc, at, open, close);
        }
        if (ch == '"' || ch == '\'') {
            if (at < doc->len && src[at] == ch) {
                doc->caret = doc->anchor = at + 1;
                return 1;
            }
            return pair_insert_at_caret(doc, at, ch, ch);
        }
        if (pair_is_closer(ch)) {
            if (at < doc->len && src[at] == ch) {
                doc->caret = doc->anchor = at + 1;
                return 1;
            }
            return 0;
        }
    }
    if (markdown && pair_is_markdown_symmetric(ch)) {
        if (at < doc->len && src[at] == ch) {
            doc->caret = doc->anchor = at + 1;
            return 1;
        }
        return pair_insert_at_caret(doc, at, ch, ch);
    }
    return 0;
}


/* ---- smart punctuation (FR-WYS-021) -------------------------------------- */

static int smart_prev_cp(const char *s, size_t at, uint32_t *cp) {
    int n;
    size_t start;
    if (at == 0) return 0;
    n = yamd_utf8_prev(s, at, at);
    if (n <= 0) n = 1;
    start = at - (size_t)n;
    if (yamd_utf8_decode(s, at, start, cp) <= 0) *cp = (unsigned char)s[start];
    return 1;
}

static int smart_next_cp(const char *s, size_t len, size_t at, uint32_t *cp) {
    if (at >= len) return 0;
    if (yamd_utf8_decode(s, len, at, cp) <= 0) *cp = (unsigned char)s[at];
    return 1;
}

static int smart_is_space(uint32_t cp) {
    return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\f' || cp == '\v' ||
           cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||
           cp == 0x202F || cp == 0x205F || cp == 0x3000 || cp == 0xFEFF;
}

static int smart_is_open_punct(uint32_t cp) {
    switch (cp) {
    case '(':
    case '[':
    case '{':
    case '<':
    case '-':
    case '/':
    case '\\':
    case '=':
    case '+':
    case '*':
    case '`':
    case 0x00AB: /* left-pointing double angle quote */
    case 0x2013: /* en dash */
    case 0x2014: /* em dash */
    case 0x2026: /* ellipsis */
    case 0x2039: /* single left-pointing angle quote */
    case 0x3008:
    case 0x300A:
    case 0x300C:
    case 0x300E:
    case 0x3010:
    case 0x3014:
    case 0xFF08:
    case 0xFF3B:
    case 0xFF5B:
        return 1;
    default:
        return 0;
    }
}

/* True when `pos` is preceded by an odd run of backslashes. */
static int smart_escaped(const char *s, size_t pos) {
    size_t n = 0;
    while (pos > 0 && s[pos - 1] == '\\') {
        pos--;
        n++;
    }
    return (n & 1u) != 0;
}

static int smart_encode(uint32_t cp, char out[4]) {
    size_t used = 0;
    int n = yamd_utf8_encode(cp, out, 4, &used);
    return n > 0 ? (int)used : 0;
}

static uint32_t smart_quote_cp(char quote, int opening) {
    if (quote == '"') return opening ? 0x201C : 0x201D;
    return opening ? 0x2018 : 0x2019;
}

static int smart_is_blocked_type(yamd_md_type type) {
    return type == YAMD_MD_CODE_BLOCK || type == YAMD_MD_MATH_BLOCK ||
           type == YAMD_MD_DIAGRAM_BLOCK || type == YAMD_MD_FRONT_MATTER ||
           type == YAMD_MD_HTML_BLOCK;
}

static int smart_find_inline(const yamd_md_node *n, size_t at, const yamd_md_type *types,
                             int count) {
    const yamd_md_node *child;
    int i;
    for (child = n->first_child; child; child = child->next) {
        if (smart_find_inline(child, at, types, count)) return 1;
    }
    for (i = 0; i < count; i++) {
        if (n->type == types[i] && n->start < at && at < n->end) return 1;
    }
    return 0;
}

/* True when the byte position `at` is inside code, math, a diagram, front
 * matter, raw HTML or an inline code/math/HTML span, where smart punctuation
 * leaves the text alone. `given` may be a tree for this document. */
static int smart_in_code(const yamd_doc *doc, const char *src, size_t len, size_t at,
                         yamd_md_document *given) {
    yamd_md_options options;
    yamd_md_document *md = given;
    yamd_md_node *root;
    const char *msrc;
    size_t mlen = 0;
    int owned = 0, blocked = 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    if (md && (!yamd_md_source(md, &mlen) || mlen != doc->len)) md = NULL;
    if (!md) {
        md = yamd_md_parse(src, len, &options);
        owned = 1;
    }
    if (!md) return 0;
    msrc = yamd_md_source(md, &mlen);
    if (!msrc || mlen != len) {
        if (owned) yamd_md_free(md);
        return 0;
    }
    root = edit_block_at(md, at);
    if (root && smart_is_blocked_type(root->type)) {
        if (root->type == YAMD_MD_FRONT_MATTER || root->type == YAMD_MD_HTML_BLOCK) {
            blocked = at >= root->start && at <= root->end;
        } else {
            size_t start = 0, end = 0;
            if (block_span(root, msrc, mlen, &start, &end))
                blocked = at >= start && at <= end;
            else
                blocked = at >= root->start && at <= root->end;
        }
    }
    if (!blocked && root && yamd_md_ensure_inlines(md, root) == 0) {
        yamd_md_type types[3];
        types[0] = YAMD_MD_CODE;
        types[1] = YAMD_MD_MATH_INLINE;
        types[2] = YAMD_MD_HTML_INLINE;
        blocked = smart_find_inline(root, at, types, 3);
    }
    if (owned) yamd_md_free(md);
    return blocked;
}

int yamd_edit_smart_punct_md(yamd_doc *doc, const char *text, size_t len, int flags,
                             int pair_quotes, yamd_md_document *md) {
    const char *src;
    char ch;
    size_t at, start = 0, end = 0;
    int selected, has_prev, has_next;
    uint32_t prev = 0, next = 0;

    if (!doc || !text || len != 1 || flags == 0) return 0;
    ch = text[0];
    if ((unsigned char)ch >= 0x80) return 0;
    if (ch != '"' && ch != '\'' && ch != '-' && ch != '.') return 0;
    if (ch == '"' || ch == '\'') {
        if (!(flags & YAMD_SMART_QUOTES)) return 0;
    } else if (ch == '-') {
        if (!(flags & YAMD_SMART_DASHES)) return 0;
    } else if (!(flags & YAMD_SMART_ELLIPSIS)) {
        return 0;
    }
    src = yamd_doc_text(doc);
    if (!src) return 0;
    selected = yamd_doc_selection(doc, &start, &end);
    at = doc->caret > doc->len ? doc->len : doc->caret;
    if (smart_in_code(doc, src, doc->len, selected ? start : at, md)) return 0;

    if (selected) {
        char open[4], close[4];
        char *buf;
        size_t inner = end - start;
        int olen, clen, ok;

        if (ch != '"' && ch != '\'') return 0;
        olen = smart_encode(smart_quote_cp(ch, 1), open);
        clen = smart_encode(smart_quote_cp(ch, 0), close);
        if (olen <= 0 || clen <= 0 || inner > (size_t)-9) return 0;
        buf = (char *)malloc(inner + (size_t)olen + (size_t)clen);
        if (!buf) return 0;
        memcpy(buf, open, (size_t)olen);
        if (inner) memcpy(buf + olen, src + start, inner);
        memcpy(buf + olen + inner, close, (size_t)clen);
        ok = yamd_doc_replace(doc, start, end, buf, inner + (size_t)olen + (size_t)clen);
        free(buf);
        if (!ok) return 0;
        doc->anchor = start + (size_t)olen;
        doc->caret = start + (size_t)olen + inner;
        return 1;
    }

    has_prev = smart_prev_cp(src, at, &prev);
    has_next = smart_next_cp(src, doc->len, at, &next);

    if (ch == '"' || ch == '\'') {
        int opening = !has_prev || smart_is_space(prev) || smart_is_open_punct(prev);
        char q[4], other[4];
        int qlen, olen;

        if (smart_escaped(src, at)) {
            /* Keep the straight quote literal and consume it so auto-pairing
             * does not turn an escaped quote into a pair. */
            return yamd_doc_insert(doc, &ch, 1);
        }
        qlen = smart_encode(smart_quote_cp(ch, opening), q);
        olen = smart_encode(smart_quote_cp(ch, 0), other);
        if (qlen <= 0 || olen <= 0) return 0;
        if (pair_quotes) {
            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {
                doc->caret = doc->anchor = at + (size_t)olen;
                return 1;
            }
            if (opening) {
                char pair[8];
                memcpy(pair, q, (size_t)qlen);
                memcpy(pair + qlen, other, (size_t)olen);
                if (!yamd_doc_replace(doc, at, at, pair, (size_t)qlen + (size_t)olen)) return 0;
                doc->caret = doc->anchor = at + (size_t)qlen;
                return 1;
            }
        }
        if (!yamd_doc_insert(doc, q, (size_t)qlen)) return 0;
        return 1;
    }

    if (ch == '-') {
        if (has_prev && prev == '-') {
            size_t p = at - 1;
            char dash[4];
            int dlen;
            if (p > 0 && src[p - 1] == '-') return 0;
            if (smart_escaped(src, p)) return 0;
            dlen = smart_encode(0x2013, dash);
            if (dlen <= 0) return 0;
            if (!yamd_doc_replace(doc, p, at, dash, (size_t)dlen)) return 0;
            doc->caret = doc->anchor = p + (size_t)dlen;
            return 1;
        }
        if (has_prev && prev == 0x2013) {
            int nprev = yamd_utf8_prev(src, doc->len, at);
            size_t p;
            char dash[4];
            int dlen;
            if (nprev <= 0) nprev = 3;
            p = at - (size_t)nprev;
            if (smart_escaped(src, p)) return 0;
            dlen = smart_encode(0x2014, dash);
            if (dlen <= 0) return 0;
            if (!yamd_doc_replace(doc, p, at, dash, (size_t)dlen)) return 0;
            doc->caret = doc->anchor = p + (size_t)dlen;
            return 1;
        }
        return 0;
    }

    /* ch == '.' */
    if (at >= 2 && src[at - 1] == '.' && src[at - 2] == '.' &&
        (at == 2 || src[at - 3] != '.') && !smart_escaped(src, at - 2)) {
        char ell[4];
        int elen = smart_encode(0x2026, ell);
        if (elen <= 0) return 0;
        if (!yamd_doc_replace(doc, at - 2, at, ell, (size_t)elen)) return 0;
        doc->caret = doc->anchor = at - 2 + (size_t)elen;
        return 1;
    }
    return 0;
}

int yamd_edit_smart_punct(yamd_doc *doc, const char *text, size_t len, int flags,
                          int pair_quotes) {
    return yamd_edit_smart_punct_md(doc, text, len, flags, pair_quotes, NULL);
}
