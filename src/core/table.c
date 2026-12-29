#include "core/table.h"

#include "core/md.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TBL_MAX_COLS 64

typedef struct tbl_cell {
    size_t seg_start, seg_end; /* raw segment between pipes, spaces included */
    size_t start, len;         /* trimmed content in the source */
} tbl_cell;

typedef struct tbl_line {
    size_t start, end; /* the whole source line, line break excluded */
    int count;
    tbl_cell cell[TBL_MAX_COLS];
} tbl_line;

typedef struct tbl_ctx {
    const char *src;
    size_t len;
    size_t start, end; /* the table's source range, indentation line starts */
    int cols;
    int lines; /* header, delimiter, then one line per body row */
    int tail;  /* the source range ends with a line break */
    tbl_line *line;
} tbl_ctx;

typedef struct tbl_ocell {
    const char *ptr;
    size_t len;
} tbl_ocell;

typedef struct tbl_oline {
    tbl_ocell cell[TBL_MAX_COLS];
} tbl_oline;

static const char k_empty[] = "";
static const char k_dashes[] = "---";

static const char *doc_break(const yamd_doc *doc, size_t *len) {
    const char *brk = "\n";
    if (doc->eol == YAMD_EOL_CRLF) brk = "\r\n";
    else if (doc->eol == YAMD_EOL_CR) brk = "\r";
    if (len) *len = strlen(brk);
    return brk;
}

static void tbl_free(tbl_ctx *t) {
    if (!t) return;
    free(t->line);
    t->line = NULL;
}

/* The deepest top-level block whose source range holds `pos`, via the dense
 * block array (the same binary search the editing rules use). */
static yamd_md_node *tbl_block_at(yamd_md_document *md, size_t pos) {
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

/* Adds one cell from the raw segment [a, b) of `s`. */
static void tbl_add_cell(const char *s, size_t a, size_t b, tbl_line *line) {
    tbl_cell *cell;
    size_t ts = a, te = b;
    if (line->count >= TBL_MAX_COLS) return;
    cell = &line->cell[line->count++];
    cell->seg_start = a;
    cell->seg_end = b;
    while (ts < te && (s[ts] == ' ' || s[ts] == '\t')) ts++;
    while (te > ts && (s[te - 1] == ' ' || s[te - 1] == '\t')) te--;
    cell->start = ts;
    cell->len = te - ts;
}

/* Splits one table source line into cells: escaped pipes and pipes inside
 * code spans do not split, an outer pipe pair does not add cells, and cell
 * text is trimmed of surrounding spaces/tabs. Mirrors md_split_cells. */
static void tbl_split_line(const char *s, size_t a, size_t b, tbl_line *line, size_t ls,
                           size_t le) {
    size_t i, cell_start;
    int had_pipe = 0, trailing_pipe;

    line->start = ls;
    line->end = le;
    line->count = 0;
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    if (a >= b) return;
    trailing_pipe = s[b - 1] == '|';
    i = a;
    cell_start = a;
    if (s[a] == '|') {
        i = a + 1;
        cell_start = i;
    }
    while (i < b) {
        if (s[i] == '\\' && i + 1 < b) {
            i += 2;
            continue;
        }
        if (s[i] == '`') {
            size_t run = 0, j;
            int found = 0;
            while (i + run < b && s[i + run] == '`') run++;
            j = i + run;
            while (j < b) {
                if (s[j] == '`') {
                    size_t run2 = 0;
                    while (j + run2 < b && s[j + run2] == '`') run2++;
                    if (run2 == run) {
                        j += run2;
                        found = 1;
                        break;
                    }
                    j += run2;
                } else {
                    j++;
                }
            }
            i = found ? j : i + run;
            continue;
        }
        if (s[i] == '|') {
            tbl_add_cell(s, cell_start, i, line);
            had_pipe = 1;
            i++;
            cell_start = i;
            continue;
        }
        i++;
    }
    if (cell_start < b || !had_pipe || !trailing_pipe) tbl_add_cell(s, cell_start, b, line);
}

/* Loads the table whose top-level block holds `pos`. On failure returns 0
 * with nothing to free. */
static int tbl_load(const yamd_doc *doc, size_t pos, tbl_ctx *t) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_md_node *node;
    const char *src;
    size_t start, end, p;
    int nlines = 0, li = 0;

    memset(t, 0, sizeof *t);
    if (!doc || doc->len == 0) return 0;
    src = yamd_doc_text(doc);
    if (!src) return 0;
    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(src, doc->len, &options);
    if (!md) return 0;
    node = tbl_block_at(md, pos);
    if (!node || node->type != YAMD_MD_TABLE || node->columns < 1 ||
        node->columns > TBL_MAX_COLS) {
        yamd_md_free(md);
        return 0;
    }
    start = node->start;
    while (start > 0 && src[start - 1] != '\n' && src[start - 1] != '\r') start--;
    end = node->end;
    if (end > doc->len) end = doc->len;
    if (end <= start) {
        yamd_md_free(md);
        return 0;
    }
    t->src = src;
    t->len = doc->len;
    t->start = start;
    t->end = end;
    t->cols = node->columns;
    yamd_md_free(md);

    p = start;
    while (p < end) {
        while (p < end && src[p] != '\n' && src[p] != '\r') p++;
        if (p < end) {
            if (src[p] == '\r') {
                p++;
                if (p < end && src[p] == '\n') p++;
            } else {
                p++;
            }
        }
        nlines++;
    }
    if (nlines < 2) return 0;
    t->line = (tbl_line *)calloc((size_t)nlines, sizeof *t->line);
    if (!t->line) return 0;
    t->lines = nlines;
    p = start;
    while (li < nlines) {
        size_t ls = p, le;
        while (p < end && src[p] != '\n' && src[p] != '\r') p++;
        le = p;
        if (p < end) {
            if (src[p] == '\r') {
                p++;
                if (p < end && src[p] == '\n') p++;
            } else {
                p++;
            }
        }
        tbl_split_line(src, ls, le, &t->line[li], ls, le);
        li++;
    }
    t->tail = end > start && (src[end - 1] == '\n' || src[end - 1] == '\r');
    return 1;
}

/* Data rows: 0 is the header (source line 0), row r >= 1 is body row r - 1
 * (source line r + 1). */
static int tbl_data_line(int row) {
    return row == 0 ? 0 : row + 1;
}

/* The caret's data row, column and offset inside the cell text. A caret on
 * the delimiter line is treated as the header row with the delimiter's column
 * for column operations. */
static void tbl_locate(const tbl_ctx *t, size_t pos, int *row, int *col, size_t *intra) {
    int li, use_li = -1, i, r = 0, c = 0;
    size_t off = 0;
    const tbl_line *ln;

    for (li = 0; li < t->lines; li++) {
        if (pos >= t->line[li].start && pos <= t->line[li].end) {
            use_li = li;
            break;
        }
    }
    if (use_li < 0) use_li = pos < t->line[0].start ? 0 : t->lines - 1;
    if (use_li == 0 || use_li == 1) r = 0;
    else r = use_li - 1;
    ln = &t->line[use_li];
    if (ln->count > 0) {
        for (i = 0; i < ln->count; i++) {
            if (pos >= ln->cell[i].seg_start && pos <= ln->cell[i].seg_end) {
                c = i;
                break;
            }
            if (pos > ln->cell[i].seg_end) c = i;
        }
        if (c >= t->cols) c = t->cols - 1;
        if (c < 0) c = 0;
        if (c < ln->count) {
            const tbl_cell *cell = &ln->cell[c];
            if (pos > cell->start) {
                off = pos - cell->start;
                if (off > cell->len) off = cell->len;
            }
        }
    }
    *row = r;
    *col = c;
    *intra = off;
}

static void tbl_blank_line(tbl_oline *out, int cols, int delim) {
    int i;
    for (i = 0; i < cols; i++) {
        if (delim) {
            out->cell[i].ptr = k_dashes;
            out->cell[i].len = sizeof k_dashes - 1;
        } else {
            out->cell[i].ptr = k_empty;
            out->cell[i].len = 0;
        }
    }
}

/* Copies columns 0..cols-1 of a source line into an output line; short lines
 * are padded (empty cell, or `---` on a delimiter) and extra cells dropped. */
static void tbl_copy_line(const tbl_ctx *t, int line_idx, tbl_oline *out, int delim) {
    const tbl_line *ln = &t->line[line_idx];
    int c;
    for (c = 0; c < t->cols; c++) {
        if (c < ln->count) {
            out->cell[c].ptr = t->src + ln->cell[c].start;
            out->cell[c].len = ln->cell[c].len;
        } else if (delim) {
            out->cell[c].ptr = k_dashes;
            out->cell[c].len = sizeof k_dashes - 1;
        } else {
            out->cell[c].ptr = k_empty;
            out->cell[c].len = 0;
        }
    }
}

typedef struct tbl_buf {
    char *data;
    size_t len, cap;
} tbl_buf;

static int tbl_put(tbl_buf *b, const char *p, size_t n) {
    if (n == 0) return 1;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        char *grown;
        while (cap < b->len + n + 1) cap *= 2;
        grown = (char *)realloc(b->data, cap);
        if (!grown) return 0;
        b->data = grown;
        b->cap = cap;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 1;
}

static size_t tbl_utf8_floor(const char *buf, size_t at, size_t floor) {
    while (at > floor && ((unsigned char)buf[at] & 0xC0u) == 0x80u) at--;
    return at;
}

/* Writes the output lines (canonical `| cell | cell |` form, the document's
 * own line break between lines, and after the last line when the table ended
 * with one) over the old table range in one transaction, placing the caret
 * in (caret_line, caret_col) + caret_intra. */
static int tbl_emit(yamd_doc *doc, const tbl_ctx *t, const tbl_oline *out, int n_lines, int cols,
                    int caret_line, int caret_col, size_t caret_intra) {
    size_t bl = 0;
    const char *brk = doc_break(doc, &bl);
    tbl_buf b;
    size_t need = 0, cell_off = 0, cell_len = 0, caret = 0;
    int l, c, ok;

    memset(&b, 0, sizeof b);
    for (l = 0; l < n_lines; l++) {
        need += 1 + (l + 1 < n_lines || t->tail ? bl : 0);
        for (c = 0; c < cols; c++) need += 3 + out[l].cell[c].len;
    }
    b.data = (char *)malloc(need + 1);
    if (!b.data) return 0;
    b.cap = need + 1;
    b.len = 0;
    for (l = 0; l < n_lines; l++) {
        if (!tbl_put(&b, "|", 1)) goto fail;
        for (c = 0; c < cols; c++) {
            const tbl_ocell *oc = &out[l].cell[c];
            if (!tbl_put(&b, " ", 1)) goto fail;
            if (l == caret_line && c == caret_col) {
                cell_off = b.len;
                cell_len = oc->len;
            }
            if (oc->len && !tbl_put(&b, oc->ptr, oc->len)) goto fail;
            if (!tbl_put(&b, " |", 2)) goto fail;
        }
        if ((l + 1 < n_lines || t->tail) && !tbl_put(&b, brk, bl)) goto fail;
    }
    b.data[b.len] = '\0';
    if (cell_len < caret_intra) caret_intra = cell_len;
    caret = tbl_utf8_floor(b.data, cell_off + caret_intra, cell_off);
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, t->start, t->end, b.data, b.len);
    if (ok) doc->caret = doc->anchor = t->start + caret;
    yamd_doc_end_transaction(doc);
    free(b.data);
    return ok;

fail:
    free(b.data);
    return 0;
}

int yamd_edit_table_insert_rows(yamd_doc *doc, int above, int count) {
    tbl_ctx t;
    tbl_oline *out;
    int r = 0, c = 0, body_count, body_ins = 0, j, out_lines, caret_line, caret_col, ok;
    size_t intra = 0;

    if (!doc || count <= 0 || !tbl_load(doc, doc->caret, &t)) return 0;
    tbl_locate(&t, doc->caret, &r, &c, &intra);
    body_count = t.lines - 2;
    if ((size_t)count > ((size_t)-1) / sizeof *out - (size_t)t.lines) {
        tbl_free(&t);
        return 0;
    }
    out_lines = t.lines + count;
    out = (tbl_oline *)calloc((size_t)out_lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    caret_col = c;
    if (!above) {
        body_ins = r; /* body slots before which the new rows go; r = header or body row index */
        if (body_ins > body_count) body_ins = body_count;
        tbl_copy_line(&t, 0, &out[0], 0);
        tbl_copy_line(&t, 1, &out[1], 1);
        for (j = 0; j < body_count + count; j++) {
            if (j >= body_ins && j < body_ins + count) {
                tbl_blank_line(&out[2 + j], t.cols, 0);
            } else {
                int src = j < body_ins ? j : j - count;
                tbl_copy_line(&t, 2 + src, &out[2 + j], 0);
            }
        }
        caret_line = 2 + body_ins;
    } else if (r == 0) {
        /* Above the header: the first new blank row becomes the header, any
         * further new rows become body rows above the old header. */
        tbl_blank_line(&out[0], t.cols, 0);
        tbl_copy_line(&t, 1, &out[1], 1);
        for (j = 0; j < count - 1; j++) tbl_blank_line(&out[2 + j], t.cols, 0);
        tbl_copy_line(&t, 0, &out[2 + count - 1], 0);
        for (j = 0; j < body_count; j++) tbl_copy_line(&t, 2 + j, &out[2 + count + j], 0);
        caret_line = 0;
    } else {
        body_ins = r - 1;
        tbl_copy_line(&t, 0, &out[0], 0);
        tbl_copy_line(&t, 1, &out[1], 1);
        for (j = 0; j < body_count + count; j++) {
            if (j >= body_ins && j < body_ins + count) {
                tbl_blank_line(&out[2 + j], t.cols, 0);
            } else {
                int src = j < body_ins ? j : j - count;
                tbl_copy_line(&t, 2 + src, &out[2 + j], 0);
            }
        }
        caret_line = 2 + body_ins;
    }
    (void)intra;
    ok = tbl_emit(doc, &t, out, out_lines, t.cols, caret_line, caret_col, 0);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_insert_row(yamd_doc *doc, int above) {
    return yamd_edit_table_insert_rows(doc, above, 1);
}

int yamd_edit_table_delete_row(yamd_doc *doc) {
    tbl_ctx t;
    tbl_oline *out;
    int r = 0, c = 0, body_count, j, out_lines, caret_line, caret_col, ok;
    size_t intra = 0;

    if (!doc || !tbl_load(doc, doc->caret, &t)) return 0;
    tbl_locate(&t, doc->caret, &r, &c, &intra);
    body_count = t.lines - 2;
    if (r == 0 && body_count < 1) {
        tbl_free(&t);
        return 0;
    }
    if (r > body_count) r = body_count;
    out_lines = t.lines - 1;
    out = (tbl_oline *)calloc((size_t)out_lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    caret_col = c;
    if (r == 0) {
        tbl_copy_line(&t, 2, &out[0], 0);
        tbl_copy_line(&t, 1, &out[1], 1);
        for (j = 0; j < body_count - 1; j++) tbl_copy_line(&t, 3 + j, &out[2 + j], 0);
        caret_line = 0;
    } else {
        int del = r - 1;
        tbl_copy_line(&t, 0, &out[0], 0);
        tbl_copy_line(&t, 1, &out[1], 1);
        for (j = 0; j < body_count - 1; j++) {
            int src = j < del ? j : j + 1;
            tbl_copy_line(&t, 2 + src, &out[2 + j], 0);
        }
        caret_line = tbl_data_line(r - 1);
    }
    (void)intra;
    ok = tbl_emit(doc, &t, out, out_lines, t.cols, caret_line, caret_col, 0);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_insert_cols(yamd_doc *doc, int right, int count) {
    tbl_ctx t;
    tbl_oline *out;
    int r = 0, c = 0, l, j, p, new_cols, caret_line, caret_col, ok;
    size_t intra = 0;

    if (!doc || count <= 0 || !tbl_load(doc, doc->caret, &t)) return 0;
    if (count > TBL_MAX_COLS - t.cols) {
        tbl_free(&t);
        return 0;
    }
    tbl_locate(&t, doc->caret, &r, &c, &intra);
    p = right ? c + 1 : c;
    new_cols = t.cols + count;
    out = (tbl_oline *)calloc((size_t)t.lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    for (l = 0; l < t.lines; l++) {
        int delim = l == 1;
        for (j = 0; j < new_cols && j < TBL_MAX_COLS; j++) {
            if (j >= p && j < p + count) {
                out[l].cell[j].ptr = delim ? k_dashes : k_empty;
                out[l].cell[j].len = delim ? sizeof k_dashes - 1 : 0;
            } else {
                int src_c = j < p ? j : j - count;
                if (src_c >= 0 && src_c < t.line[l].count && src_c < TBL_MAX_COLS) {
                    out[l].cell[j].ptr = t.src + t.line[l].cell[src_c].start;
                    out[l].cell[j].len = t.line[l].cell[src_c].len;
                } else {
                    out[l].cell[j].ptr = delim ? k_dashes : k_empty;
                    out[l].cell[j].len = delim ? sizeof k_dashes - 1 : 0;
                }
            }
        }
    }
    caret_line = tbl_data_line(r);
    caret_col = right ? c : c + count;
    ok = tbl_emit(doc, &t, out, t.lines, new_cols, caret_line, caret_col, intra);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_insert_col(yamd_doc *doc, int right) {
    return yamd_edit_table_insert_cols(doc, right, 1);
}

int yamd_edit_table_delete_col(yamd_doc *doc) {
    tbl_ctx t;
    tbl_oline *out;
    int r = 0, c = 0, l, j, new_cols, caret_line, caret_col, ok;
    size_t intra = 0;

    if (!doc || !tbl_load(doc, doc->caret, &t)) return 0;
    if (t.cols <= 1) {
        tbl_free(&t);
        return 0;
    }
    tbl_locate(&t, doc->caret, &r, &c, &intra);
    if (c >= t.cols) c = t.cols - 1;
    new_cols = t.cols - 1;
    out = (tbl_oline *)calloc((size_t)t.lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    for (l = 0; l < t.lines; l++) {
        int delim = l == 1;
        for (j = 0; j < new_cols; j++) {
            int src_c = j < c ? j : j + 1;
            if (src_c < t.line[l].count) {
                out[l].cell[j].ptr = t.src + t.line[l].cell[src_c].start;
                out[l].cell[j].len = t.line[l].cell[src_c].len;
            } else {
                out[l].cell[j].ptr = delim ? k_dashes : k_empty;
                out[l].cell[j].len = delim ? sizeof k_dashes - 1 : 0;
            }
        }
    }
    caret_line = tbl_data_line(r);
    caret_col = c > 0 ? c - 1 : 0;
    ok = tbl_emit(doc, &t, out, t.lines, new_cols, caret_line, caret_col, 0);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_move_row(yamd_doc *doc, int dir) {
    tbl_ctx t;
    tbl_oline *out;
    int r = 0, c = 0, body_count, b, target, i, caret_line, caret_col, ok;
    size_t intra = 0;

    if (!doc || !tbl_load(doc, doc->caret, &t)) return 0;
    tbl_locate(&t, doc->caret, &r, &c, &intra);
    body_count = t.lines - 2;
    if (r <= 0 || body_count < 2) {
        tbl_free(&t);
        return 0;
    }
    b = r - 1;
    if (b >= body_count) b = body_count - 1;
    target = b + (dir > 0 ? 1 : -1);
    if (target < 0 || target >= body_count) {
        tbl_free(&t);
        return 0;
    }
    out = (tbl_oline *)calloc((size_t)t.lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    tbl_copy_line(&t, 0, &out[0], 0);
    tbl_copy_line(&t, 1, &out[1], 1);
    for (i = 0; i < body_count; i++) {
        int src = i == b ? target : (i == target ? b : i);
        tbl_copy_line(&t, 2 + src, &out[2 + i], 0);
    }
    caret_line = tbl_data_line(target + 1);
    caret_col = c;
    ok = tbl_emit(doc, &t, out, t.lines, t.cols, caret_line, caret_col, intra);
    free(out);
    tbl_free(&t);
    return ok;
}

static int tbl_parse_delim(const char *p, size_t len, int *left, int *right, int *dashes) {
    size_t a = 0, b = len;
    int l = 0, r = 0, n = 0;
    if (a < b && p[a] == ':') {
        l = 1;
        a++;
    }
    if (b > a && p[b - 1] == ':') {
        r = 1;
        b--;
    }
    while (a < b && p[a] == '-') {
        n++;
        a++;
    }
    if (a != b || n == 0) return 0;
    *left = l;
    *right = r;
    *dashes = n;
    return 1;
}

static int tbl_load_delim(const tbl_ctx *t, int *dashes, int *left, int *right) {
    int i;
    if (t->lines < 2 || t->line[1].count < t->cols) return 0;
    for (i = 0; i < t->cols; i++) {
        const tbl_cell *cell = &t->line[1].cell[i];
        if (!tbl_parse_delim(t->src + cell->start, cell->len, &left[i], &right[i], &dashes[i]))
            return 0;
    }
    return 1;
}

/* Rewrites the delimiter row canonically from dash counts and alignment
 * flags; only that line's bytes are replaced, in one undo transaction. The
 * caret and anchor follow the length change through the document's offset
 * mapping. */
static int tbl_rewrite_delim(yamd_doc *doc, const tbl_ctx *t, const int *dashes, const int *left,
                             const int *right) {
    tbl_buf b;
    int i, ok;

    memset(&b, 0, sizeof b);
    if (!tbl_put(&b, "|", 1)) return 0;
    for (i = 0; i < t->cols; i++) {
        int k;
        if (!tbl_put(&b, " ", 1)) goto fail;
        if (left[i] && !tbl_put(&b, ":", 1)) goto fail;
        for (k = 0; k < dashes[i]; k++)
            if (!tbl_put(&b, "-", 1)) goto fail;
        if (right[i] && !tbl_put(&b, ":", 1)) goto fail;
        if (!tbl_put(&b, " |", 2)) goto fail;
    }
    b.data[b.len] = '\0';
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, t->line[1].start, t->line[1].end, b.data, b.len);
    yamd_doc_end_transaction(doc);
    free(b.data);
    return ok;

fail:
    free(b.data);
    return 0;
}

int yamd_edit_table_resize_col(yamd_doc *doc, size_t table_pos, int col, double dx,
                               double width) {
    tbl_ctx t;
    int dashes[TBL_MAX_COLS] = {0}, left[TBL_MAX_COLS], right[TBL_MAX_COLS];
    int i, total = 0, d0, d1, new0, new1, ok;
    double delta;

    if (!doc || col < 0 || col >= TBL_MAX_COLS - 1 || !(width > 0.0)) return 0;
    if (!tbl_load(doc, table_pos, &t)) return 0;
    if (t.cols < 2 || t.cols > TBL_MAX_COLS || col >= t.cols - 1 ||
        !tbl_load_delim(&t, dashes, left, right)) {
        tbl_free(&t);
        return 0;
    }
    for (i = 0; i < t.cols; i++) total += dashes[i];
    d0 = dashes[col];
    d1 = dashes[col + 1];
    delta = dx * (double)total / width;
    new0 = (int)floor((double)d0 + delta + 0.5);
    if (new0 < 1) new0 = 1;
    if (new0 > d0 + d1 - 1) new0 = d0 + d1 - 1;
    new1 = d0 + d1 - new0;
    if (new0 == d0) {
        tbl_free(&t);
        return 0;
    }
    dashes[col] = new0;
    dashes[col + 1] = new1;
    ok = tbl_rewrite_delim(doc, &t, dashes, left, right);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_set_align(yamd_doc *doc, size_t table_pos, int col, int align) {
    tbl_ctx t;
    int dashes[TBL_MAX_COLS], left[TBL_MAX_COLS], right[TBL_MAX_COLS];
    int want_l, want_r, ok;

    if (!doc || col < 0 || align < 0 || align > 3) return 0;
    if (!tbl_load(doc, table_pos, &t)) return 0;
    if (col >= t.cols || !tbl_load_delim(&t, dashes, left, right)) {
        tbl_free(&t);
        return 0;
    }
    want_l = align == 1 || align == 2;
    want_r = align == 2 || align == 3;
    if (left[col] == want_l && right[col] == want_r) {
        tbl_free(&t);
        return 0;
    }
    left[col] = want_l;
    right[col] = want_r;
    ok = tbl_rewrite_delim(doc, &t, dashes, left, right);
    tbl_free(&t);
    return ok;
}

int yamd_table_col_align(const yamd_doc *doc, size_t table_pos, int col) {
    tbl_ctx t;
    int dashes[TBL_MAX_COLS], left[TBL_MAX_COLS], right[TBL_MAX_COLS];
    int result = -1;

    if (!doc || col < 0) return -1;
    if (!tbl_load(doc, table_pos, &t)) return -1;
    if (col < t.cols && tbl_load_delim(&t, dashes, left, right))
        result = left[col] ? (right[col] ? 2 : 1) : (right[col] ? 3 : 0);
    tbl_free(&t);
    return result;
}

int yamd_edit_table_delete_table(yamd_doc *doc, size_t table_pos) {
    tbl_ctx t;
    size_t new_len, caret;
    int ok;

    if (!doc || !tbl_load(doc, table_pos, &t)) return 0;
    new_len = doc->len - (t.end - t.start);
    caret = t.start > new_len ? new_len : t.start;
    yamd_doc_begin_transaction(doc);
    ok = yamd_doc_replace(doc, t.start, t.end, NULL, 0);
    if (ok) doc->caret = doc->anchor = caret;
    yamd_doc_end_transaction(doc);
    tbl_free(&t);
    return ok;
}

/* Maps a final index j to the source index for moving an item from `from` to
 * final position `to` (remove and insert). */
static int tbl_move_index(int j, int from, int to) {
    if (from < to) {
        if (j < from) return j;
        if (j < to) return j + 1;
        if (j == to) return from;
        return j;
    }
    if (j < to) return j;
    if (j == to) return from;
    if (j <= from) return j - 1;
    return j;
}

int yamd_edit_table_move_body_row(yamd_doc *doc, size_t table_pos, int from_body, int to_body) {
    tbl_ctx t;
    tbl_oline *out;
    int body_count, i, caret_line, ok;

    if (!doc || !tbl_load(doc, table_pos, &t)) return 0;
    body_count = t.lines - 2;
    if (body_count < 2 || from_body < 0 || from_body >= body_count || to_body < 0 ||
        to_body >= body_count || from_body == to_body) {
        tbl_free(&t);
        return 0;
    }
    out = (tbl_oline *)calloc((size_t)t.lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    tbl_copy_line(&t, 0, &out[0], 0);
    tbl_copy_line(&t, 1, &out[1], 1);
    for (i = 0; i < body_count; i++) {
        int src = tbl_move_index(i, from_body, to_body);
        tbl_copy_line(&t, 2 + src, &out[2 + i], 0);
    }
    caret_line = tbl_data_line(to_body + 1);
    ok = tbl_emit(doc, &t, out, t.lines, t.cols, caret_line, 0, 0);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_edit_table_move_col(yamd_doc *doc, size_t table_pos, int from_col, int to_col) {
    tbl_ctx t;
    tbl_oline *out;
    int l, j, ok;

    if (!doc || !tbl_load(doc, table_pos, &t)) return 0;
    if (from_col < 0 || from_col >= t.cols || to_col < 0 || to_col >= t.cols ||
        from_col == to_col) {
        tbl_free(&t);
        return 0;
    }
    out = (tbl_oline *)calloc((size_t)t.lines, sizeof *out);
    if (!out) {
        tbl_free(&t);
        return 0;
    }
    for (l = 0; l < t.lines; l++) {
        int delim = l == 1;
        for (j = 0; j < t.cols; j++) {
            int src = tbl_move_index(j, from_col, to_col);
            if (src >= 0 && src < t.line[l].count) {
                out[l].cell[j].ptr = t.src + t.line[l].cell[src].start;
                out[l].cell[j].len = t.line[l].cell[src].len;
            } else {
                out[l].cell[j].ptr = delim ? k_dashes : k_empty;
                out[l].cell[j].len = delim ? sizeof k_dashes - 1 : 0;
            }
        }
    }
    ok = tbl_emit(doc, &t, out, t.lines, t.cols, 0, to_col, 0);
    free(out);
    tbl_free(&t);
    return ok;
}

int yamd_table_cell_position(const yamd_doc *doc, size_t table_pos, int row, int col,
                             size_t *out) {
    tbl_ctx t;
    int line_idx;
    size_t pos;

    if (!doc || !out || !tbl_load(doc, table_pos, &t)) return 0;
    if (row < 0 || row >= t.lines - 1 || col < 0 || col >= t.cols) {
        tbl_free(&t);
        return 0;
    }
    line_idx = tbl_data_line(row);
    if (col < t.line[line_idx].count) pos = t.line[line_idx].cell[col].start;
    else pos = t.line[line_idx].end;
    if (pos > doc->len) pos = doc->len;
    *out = pos;
    tbl_free(&t);
    return 1;
}

int yamd_table_shape_at(const yamd_doc *doc, size_t table_pos, int *rows, int *cols) {
    tbl_ctx t;
    if (!doc || !tbl_load(doc, table_pos, &t)) return 0;
    if (rows) *rows = t.lines - 1; /* header + body, the delimiter row does not count */
    if (cols) *cols = t.cols;
    tbl_free(&t);
    return 1;
}

/* Source line index for `pos` on a header or body row; -1 on the delimiter
 * row, on line-break bytes or outside the table's lines. */
static int tbl_selectable_line(const tbl_ctx *t, size_t pos) {
    int i;
    for (i = 0; i < t->lines; i++) {
        if (pos >= t->line[i].start && pos <= t->line[i].end) {
            return i == 1 ? -1 : i;
        }
    }
    return -1;
}

int yamd_table_row_range(const yamd_doc *doc, size_t pos, size_t *start, size_t *end) {
    tbl_ctx t;
    int li;

    if (!doc || !start || !end) return 0;
    *start = 0;
    *end = 0;
    if (pos > doc->len || !tbl_load(doc, pos, &t)) return 0;
    li = tbl_selectable_line(&t, pos);
    if (li < 0 || li >= t.lines) {
        tbl_free(&t);
        return 0;
    }
    *start = t.line[li].start;
    *end = t.line[li].end;
    tbl_free(&t);
    return 1;
}

int yamd_table_cell_range(const yamd_doc *doc, size_t pos, size_t *start, size_t *end) {
    tbl_ctx t;
    const tbl_line *ln;
    int li, i, c = 0;

    if (!doc || !start || !end) return 0;
    *start = 0;
    *end = 0;
    if (pos > doc->len || !tbl_load(doc, pos, &t)) return 0;
    li = tbl_selectable_line(&t, pos);
    if (li < 0 || li >= t.lines) {
        tbl_free(&t);
        return 0;
    }
    ln = &t.line[li];
    if (ln->count <= 0) {
        tbl_free(&t);
        return 0;
    }
    for (i = 0; i < ln->count; i++) {
        if (pos >= ln->cell[i].seg_start && pos <= ln->cell[i].seg_end) {
            c = i;
            break;
        }
        if (pos > ln->cell[i].seg_end) c = i;
    }
    if (c >= ln->count) c = ln->count - 1;
    *start = ln->cell[c].start;
    *end = ln->cell[c].start + ln->cell[c].len;
    tbl_free(&t);
    return 1;
}
