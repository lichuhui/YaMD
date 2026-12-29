#include "core/diagram_board.h"

#include "core/diag.h"
#include "core/md.h"

#include <stdlib.h>
#include <string.h>

typedef struct board_group_rec {
    const char *id;
    const char *title;
    float x, y, w, h;
    int pin_index;          /* index in model items, or -1 */
} board_group_rec;

static char *board_strdup_len(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1u);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *board_strdup(const char *s) {
    if (!s) s = "";
    return board_strdup_len(s, strlen(s));
}

/* Link labels sit in a fixed pill at the midpoint of a board line: flatten
 * multi-line labels to one space-separated line so they never spill out. */
static char *board_flatten_label(const char *s) {
    char *out, *w;
    const char *r;
    size_t n;
    int pending_space = 0;
    if (!s || !s[0]) return NULL;
    out = (char *)malloc(strlen(s) + 1u);
    if (!out) return NULL;
    w = out;
    for (r = s; *r; r++) {
        if (*r == ' ' || *r == '\t' || *r == '\r' || *r == '\n') {
            if (w != out) pending_space = 1;
        } else {
            if (pending_space) *w++ = ' ';
            pending_space = 0;
            *w++ = *r;
        }
    }
    *w = '\0';
    n = strlen(out);
    if (n == 0) {
        free(out);
        return NULL;
    }
    return out;
}

static int board_str_eq(const char *a, const char *b, size_t blen) {
    size_t alen = a ? strlen(a) : 0;
    return alen == blen && (alen == 0 || memcmp(a, b, alen) == 0);
}

static int board_find_node_item(const yamd_diag_board_model *m, const char *id, size_t ilen) {
    int i;
    for (i = 0; i < m->item_count; i++) {
        if (!m->items[i].is_group_pin && board_str_eq(m->items[i].id_text, id, ilen))
            return i;
    }
    return -1;
}

static int board_ensure_group_pin(yamd_diag_board_model *m, board_group_rec *g) {
    float min_top = g->y + 44.0f;
    float pin_w, pin_h = 30.0f, pin_x, pin_y;
    yamd_diag_board_item *it;
    int i, pin_index = m->item_count;

    if (g->pin_index >= 0) return g->pin_index;
    /* Put the chip above the topmost node card in this band's horizontal
     * span so it never overlaps a node card (background group frames are
     * not drawn on the board). */
    for (i = 0; i < m->item_count; i++) {
        const yamd_diag_board_item *ni = &m->items[i];
        float cx = ni->x + ni->w * 0.5f;
        if (!ni->is_group_pin && cx >= g->x - 8.0f && cx <= g->x + g->w + 8.0f &&
            ni->y + ni->h > g->y && ni->y < g->y + g->h && ni->y < min_top)
            min_top = ni->y;
    }
    pin_w = g->w * 0.45f;
    if (pin_w > 200.0f) pin_w = 200.0f;
    if (pin_w < 96.0f) pin_w = 96.0f;
    pin_x = g->x + (g->w - pin_w) * 0.5f;
    pin_y = min_top - pin_h - 10.0f;

    it = &m->items[m->item_count];
    memset(it, 0, sizeof *it);
    it->id = m->item_count + 1;
    it->x = pin_x;
    it->y = pin_y;
    it->w = pin_w;
    it->h = pin_h;
    it->init_x = pin_x;
    it->init_y = pin_y;
    it->text = board_strdup(g->title && g->title[0] ? g->title : g->id);
    it->id_text = board_strdup(g->id);
    it->shape = 0;
    it->font_size = 12.0f;
    it->is_group_pin = 1;
    if (!it->text || !it->id_text) {
        free(it->text);
        free(it->id_text);
        memset(it, 0, sizeof *it);
        return -1;
    }
    m->item_count++;
    g->pin_index = pin_index;
    return pin_index;
}

int yamd_diag_board_build_from_canvas(const yamd_box *canvas_root,
                                      size_t src_start, size_t src_end,
                                      const char *info,
                                      yamd_diag_board_model *out) {
    board_group_rec *groups = NULL;
    int group_count = 0, node_count = 0, i;
    size_t edge_count = 0, item_cap;
    const yamd_box *b;

    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!canvas_root) return 0;

    for (b = canvas_root->first_child; b; b = b->next) {
        if (b->type == YAMD_BOX_DIAGRAM_NODE) node_count++;
        else if (b->type == YAMD_BOX_DIAGRAM_GROUP && b->alt && b->alt[0]) group_count++;
        else if (b->type == YAMD_BOX_DIAGRAM_EDGE) edge_count++;
    }
    if (node_count == 0) return 0;

    /* Every item comes from a node child or (at most once) from a group
     * child; every link comes from an edge child. */
    item_cap = (size_t)(node_count + group_count);
    out->items = (yamd_diag_board_item *)calloc(item_cap, sizeof *out->items);
    out->links = (yamd_diag_board_link *)calloc(edge_count > 0 ? edge_count : 1u, sizeof *out->links);
    if (!out->items || !out->links) {
        yamd_diag_board_free(out);
        return 0;
    }

    groups = (board_group_rec *)calloc((size_t)(group_count > 0 ? group_count : 1), sizeof *groups);
    if (!groups) {
        yamd_diag_board_free(out);
        return 0;
    }
    {
        int gi = 0;
        for (b = canvas_root->first_child; b; b = b->next) {
            if (b->type == YAMD_BOX_DIAGRAM_GROUP && b->alt && b->alt[0]) {
                groups[gi].id = b->alt;
                groups[gi].title = b->text;
                groups[gi].x = (float)b->x;
                groups[gi].y = (float)b->y;
                groups[gi].w = (float)b->w;
                groups[gi].h = (float)b->h;
                groups[gi].pin_index = -1;
                gi++;
            }
        }
    }

    for (b = canvas_root->first_child; b; b = b->next) {
        if (b->type == YAMD_BOX_DIAGRAM_NODE) {
            yamd_diag_board_item *it = &out->items[out->item_count];
            memset(it, 0, sizeof *it);
            it->id = out->item_count + 1;
            it->x = (float)b->x;
            it->y = (float)b->y;
            it->w = (float)b->w;
            it->h = (float)b->h;
            it->init_x = it->x;
            it->init_y = it->y;
            it->text = board_strdup(b->text);
            it->id_text = board_strdup(b->alt);
            it->shape = b->shape;
            it->font_size = (b->size > 0.0 && b->size < 30.0) ? (float)b->size : 13.0f;
            it->is_group_pin = 0;
            if (!it->text || !it->id_text) {
                int k;
                for (k = 0; k < out->item_count; k++) {
                    free(out->items[k].text);
                    free(out->items[k].id_text);
                }
                free(groups);
                yamd_diag_board_free(out);
                return 0;
            }
            out->item_count++;
        }
    }

    for (b = canvas_root->first_child; b; b = b->next) {
        const char *arrow, *sid, *did;
        size_t sl, dl;
        int fi = -1, ti = -1;
        yamd_diag_board_link *lk;

        if (b->type != YAMD_BOX_DIAGRAM_EDGE || !b->alt) continue;
        arrow = strstr(b->alt, "->");
        if (!arrow) continue;
        sid = b->alt;
        sl = (size_t)(arrow - sid);
        did = arrow + 2;
        dl = strlen(did);
        if (sl == 0 || dl == 0) continue;

        for (i = 0; i < group_count; i++)
            if (board_str_eq(groups[i].id, sid, sl)) {
                fi = board_ensure_group_pin(out, &groups[i]);
                break;
            }
        if (fi < 0) fi = board_find_node_item(out, sid, sl);
        for (i = 0; i < group_count; i++)
            if (board_str_eq(groups[i].id, did, dl)) {
                ti = board_ensure_group_pin(out, &groups[i]);
                break;
            }
        if (ti < 0) ti = board_find_node_item(out, did, dl);
        if (fi < 0 || ti < 0 || fi == ti) continue;

        lk = &out->links[out->link_count];
        memset(lk, 0, sizeof *lk);
        lk->id = 100001 + out->link_count;
        lk->from = fi;
        lk->to = ti;
        lk->label = board_flatten_label(b->text);
        lk->dashed = (b->style & YAMD_DIAG_EDGE_DASHED) ? 1 : 0;
        lk->start_arrow = (b->style & YAMD_DIAG_EDGE_BIDIR) ? 1 : 0;
        lk->end_arrow = 1;
        out->link_count++;
    }

    free(groups);
    out->src_start = src_start;
    out->src_end = src_end;
    out->info = board_strdup(info);
    if (!out->info) {
        yamd_diag_board_free(out);
        return 0;
    }
    yamd_diag_board_recompute_bounds(out);
    return out->item_count > 0;
}

void yamd_diag_board_recompute_bounds(yamd_diag_board_model *m) {
    int i;
    if (!m || m->item_count <= 0) {
        if (m) m->min_x = m->min_y = m->max_x = m->max_y = 0.0f;
        return;
    }
    m->min_x = m->max_x = m->items[0].x;
    m->min_y = m->max_y = m->items[0].y;
    for (i = 0; i < m->item_count; i++) {
        float x0 = m->items[i].x, y0 = m->items[i].y;
        float x1 = x0 + m->items[i].w, y1 = y0 + m->items[i].h;
        if (x0 < m->min_x) m->min_x = x0;
        if (y0 < m->min_y) m->min_y = y0;
        if (x1 > m->max_x) m->max_x = x1;
        if (y1 > m->max_y) m->max_y = y1;
    }
}

void yamd_diag_board_reset_positions(yamd_diag_board_model *m) {
    int i;
    if (!m) return;
    for (i = 0; i < m->item_count; i++) {
        m->items[i].x = m->items[i].init_x;
        m->items[i].y = m->items[i].init_y;
    }
    yamd_diag_board_recompute_bounds(m);
}

void yamd_diag_board_free(yamd_diag_board_model *m) {
    int i;
    if (!m) return;
    for (i = 0; i < m->item_count; i++) {
        free(m->items[i].text);
        free(m->items[i].id_text);
    }
    for (i = 0; i < m->link_count; i++) free(m->links[i].label);
    free(m->items);
    free(m->links);
    free(m->info);
    memset(m, 0, sizeof *m);
}

static int board_info_first_word(const char *s, size_t n, char *buf, size_t cap) {
    size_t a = 0, b = n, k = 0;
    if (!s) return 0;
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    /* Stop at whitespace or fence-attributes brace. */
    {
        size_t end = a;
        while (end < b && s[end] != ' ' && s[end] != '\t' && s[end] != '{') end++;
        while (a < end && k + 1u < cap) buf[k++] = s[a++];
        buf[k] = '\0';
    }
    return k > 0;
}

static int board_hint_for_info(const char *info, size_t info_len) {
    char word[32];
    if (!board_info_first_word(info, info_len, word, sizeof word)) return 0;
    if (strcmp(word, "sequence") == 0) return 2;
    if (strcmp(word, "flow") == 0) return 1;
    return 0;
}

int yamd_diag_board_node_is_flow_candidate(int node_type, int fenced,
                                           const char *info, size_t info_len,
                                           const char *literal, size_t literal_len) {
    char word[32];
    (void)fenced;
    (void)literal;
    (void)literal_len;
    if (node_type == YAMD_MD_DIAGRAM_BLOCK)
        return board_hint_for_info(info, info_len) != 2;
    if (node_type != YAMD_MD_CODE_BLOCK) return 0;
    if (!board_info_first_word(info, info_len, word, sizeof word)) return 0;
    if (strcmp(word, "flow") == 0) return 1;
    if (strcmp(word, "mermaid") == 0) return 1;
    return 0;
}

typedef struct board_md_pick {
    const yamd_md_node *node;
    size_t start, end;
    int matched_offset;
} board_md_pick;

static void board_md_collect(const yamd_md_node *n,
                             size_t ns, size_t ne, size_t offset,
                             board_md_pick *picks, int *pick_count, int max_picks) {
    const yamd_md_node *c;
    if (!n || *pick_count >= max_picks) return;
    if (yamd_diag_board_node_is_flow_candidate(n->type, n->fenced, n->info, n->info_len,
                                               n->literal, n->literal_len)) {
        board_md_pick *p = &picks[*pick_count];
        p->node = n;
        p->start = ns;
        p->end = ne;
        p->matched_offset = (offset >= ns && offset <= ne) ? 1 : 0;
        (*pick_count)++;
    }
    for (c = n->first_child; c && *pick_count < max_picks; c = c->next)
        board_md_collect(c, c->start, c->end, offset, picks, pick_count, max_picks);
}

static int board_try_build_md_node(const yamd_md_node *node,
                                   yamd_diag_board_model *out) {
    int hint = board_hint_for_info(node->info, node->info_len);
    yamd_diag *diag;
    yamd_box *root = NULL;
    int ok;

    if (hint == 2) return 0;
    if (!node->literal || node->literal_len == 0) return 0;
    diag = yamd_diag_parse(node->literal, node->literal_len, hint);
    if (!diag) return 0;
    if (yamd_diag_get_kind(diag) != YAMD_DIAG_FLOW) {
        yamd_diag_free(diag);
        return 0;
    }
    root = yamd_diag_layout(diag);
    yamd_diag_free(diag);
    if (!root) return 0;
    ok = yamd_diag_board_build_from_canvas(root, node->start, node->end, node->info, out);
    yamd_box_free(root);
    return ok;
}

int yamd_diag_board_build_from_md(const char *text, size_t len,
                                  size_t preferred_offset,
                                  int prefer_offset_only,
                                  yamd_diag_board_model *out) {
    yamd_md_options options;
    yamd_md_document *md;
    board_md_pick *picks = NULL;
    int count = 0, i, block_count;
    int ok = 0;

    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!text) return 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    options.diagrams = 1;
    md = yamd_md_parse(text, len, &options);
    if (!md) return 0;

    block_count = yamd_md_block_count(md);
    /* Bounded dynamic list of matching nodes (generous cap per top-level block). */
    {
        size_t cap = (size_t)(block_count > 0 ? block_count : 1) * 16u + 16u;
        if (cap > 65536u) cap = 65536u;
        picks = (board_md_pick *)calloc(cap, sizeof *picks);
        if (!picks) {
            yamd_md_free(md);
            return 0;
        }
        for (i = 0; i < block_count && count < (int)cap; i++) {
            size_t s = 0, e = 0;
            const yamd_md_node *top = yamd_md_block_at(md, i, &s, &e);
            if (!top) continue;
            board_md_collect(top, s, e, preferred_offset, picks, &count, (int)cap);
        }
    }

    /* First pass: a flow diagram at the preferred offset. */
    for (i = 0; i < count; i++) {
        if (!picks[i].matched_offset) continue;
        if (board_try_build_md_node(picks[i].node, out)) {
            ok = 1;
            break;
        }
    }
    /* Second pass (menu command): fall back to the first flow diagram. */
    if (!ok && !prefer_offset_only) {
        for (i = 0; i < count; i++) {
            if (board_try_build_md_node(picks[i].node, out)) {
                ok = 1;
                break;
            }
        }
    }

    free(picks);
    yamd_md_free(md);
    return ok;
}
