#include "core/diag.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct diag_node {
    char *id;
    char *label;
    int layer;
    int shape; /* yamd_diag_shape; RECT for Mermaid and placeholders */
    double value; /* FR-DIA-004 pie value; 0.0 for other diagrams */
    int owner_sub; /* innermost Mermaid subgraph index owning the node, or -1 */
} diag_node;

typedef struct diag_edge {
    int from;      /* node index, or -1 when from_group >= 0 */
    int to;        /* node index, or -1 when to_group >= 0 */
    char *label;
    unsigned style; /* YAMD_DIAG_EDGE_DASHED / YAMD_DIAG_EDGE_BIDIR */
    int from_group; /* subgraph index when endpoint is a subgraph frame, else -1 */
    int to_group;
} diag_edge;

typedef struct diag_subgraph {
    char *id;
    char *label;
    int parent; /* enclosing open subgraph index, or -1 */
} diag_subgraph;

typedef struct diag_actor {
    char *id;
    char *label;
} diag_actor;

typedef struct diag_message {
    int from;
    int to;
    char *text;
    int number; /* 1-based autonumber, 0 when numbering is off */
} diag_message;

typedef struct diag_activation {
    int actor;
    int start;
    int end;
    int level;
} diag_activation;

/* One open `activate` for an actor. A linked stack per actor replaces the
 * former fixed 8-level table, so nesting is limited only by memory. */
typedef struct diag_active {
    int start;
    int level;
    struct diag_active *prev;
} diag_active;

struct yamd_diag {
    yamd_diag_kind kind;
    int left_to_right;
    int flowchart_js;
    int enhanced_flow; /* Mermaid flowchart uses subgraphs/advanced links/labels */
    yamd_diag_subtype sub_kind; /* FR-DIA-004; SUB_NONE for flow and sequence */
    diag_subgraph *subgraphs;
    int sub_count;
    int sub_cap;
    int *open_subs; /* stack of currently open subgraph indices */
    int open_count;
    int open_cap;
    char *title;
    int body_depth; /* open `{` depth inside class/state/ER declaration bodies */
    diag_node *nodes;
    int node_count;
    int node_cap;
    diag_edge *edges;
    int edge_count;
    int edge_cap;
    diag_actor *actors;
    int actor_count;
    int actor_cap;
    diag_message *messages;
    int message_count;
    int message_cap;
    diag_activation *activations;
    int activation_count;
    int activation_cap;
    diag_active **active_top;
    int active_cap;
    int autonumber;
    int autonumber_next;
    int autonumber_step;
};

static void compute_layers(yamd_diag *diag);
static void compute_layers_flow_compact(yamd_diag *diag);

typedef struct diag_buf {
    char *data;
    size_t len;
    size_t cap;
} diag_buf;

static char *diag_strndup(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static void trim_span(const char *s, size_t *start, size_t *end) {
    while (*start < *end && (s[*start] == ' ' || s[*start] == '\t')) (*start)++;
    while (*end > *start && (s[*end - 1] == ' ' || s[*end - 1] == '\t')) (*end)--;
}

static int ci_prefix(const char *s, size_t len, const char *word) {
    size_t i;
    for (i = 0; word[i]; i++) {
        char a;
        if (i >= len) return 0;
        a = s[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
        if (a != word[i]) return 0;
    }
    return 1;
}

static int mem_contains(const char *s, size_t len, const char *needle) {
    size_t n = strlen(needle);
    size_t i;
    if (n == 0 || len < n) return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(s + i, needle, n) == 0) return 1;
    }
    return 0;
}

static int find_node(const yamd_diag *diag, const char *id, size_t id_len) {
    int i;
    if (!diag || !id) return -1;
    for (i = 0; i < diag->node_count; i++) {
        const char *nid = diag->nodes[i].id;
        if (nid && strlen(nid) == id_len &&
            (id_len == 0 || memcmp(nid, id, id_len) == 0)) {
            return i;
        }
    }
    return -1;
}

/* Invariant maintained for every i < node_count: nodes[i].id and nodes[i].label
 * are non-NULL. A placeholder created by an edge reference has label "" so a
 * later `id=>type: label` definition (or id fallback at layout) can fill it.
 * `id` is a span of `id_len` bytes (need not be NUL-terminated). */
static int add_node(yamd_diag *diag, const char *id, size_t id_len, const char *label,
                    size_t label_len) {
    int index;
    char *id_copy, *label_copy;
    if (!diag || !id || id_len == 0) return -1;
    if (!label) label_len = 0;
    index = find_node(diag, id, id_len);
    if (index >= 0) {
        if (label && label_len > 0 &&
            (!diag->nodes[index].label || diag->nodes[index].label[0] == '\0')) {
            char *copy = diag_strndup(label, label_len);
            if (copy) {
                free(diag->nodes[index].label);
                diag->nodes[index].label = copy;
            }
        }
        return index;
    }
    if (diag->node_count == diag->node_cap) {
        int next = diag->node_cap ? diag->node_cap * 2 : 8;
        diag_node *grown = (diag_node *)realloc(diag->nodes, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        diag->nodes = grown;
        diag->node_cap = next;
    }
    id_copy = diag_strndup(id, id_len);
    label_copy = diag_strndup(label ? label : "", label_len);
    if (!id_copy || !label_copy) {
        free(id_copy);
        free(label_copy);
        return -1;
    }
    diag->nodes[diag->node_count].id = id_copy;
    diag->nodes[diag->node_count].label = label_copy;
    diag->nodes[diag->node_count].layer = -1;
    diag->nodes[diag->node_count].shape = YAMD_DIAG_SHAPE_RECT;
    diag->nodes[diag->node_count].value = 0.0;
    diag->nodes[diag->node_count].owner_sub = -1;
    return diag->node_count++;
}

/* Only valid node indices in [0, node_count) (or subgraph endpoints with
 * from_group/to_group set and matching from/to == -1) are accepted and label
 * is always duplicated (never NULL) before the edge is committed. */
static int add_edge_ex(yamd_diag *diag, int from, int to, int from_group, int to_group,
                       unsigned style, const char *label, size_t label_len) {
    char *label_copy;
    if (!diag) return 0;
    if (from_group < 0 && (from < 0 || from >= diag->node_count)) return 0;
    if (to_group < 0 && (to < 0 || to >= diag->node_count)) return 0;
    if (from_group >= diag->sub_count || to_group >= diag->sub_count) return 0;
    if (!label) label_len = 0;
    label_copy = diag_strndup(label ? label : "", label_len);
    if (!label_copy) return 0;
    if (diag->edge_count == diag->edge_cap) {
        int next = diag->edge_cap ? diag->edge_cap * 2 : 8;
        diag_edge *grown = (diag_edge *)realloc(diag->edges, (size_t)next * sizeof *grown);
        if (!grown) {
            free(label_copy);
            return 0;
        }
        diag->edges = grown;
        diag->edge_cap = next;
    }
    diag->edges[diag->edge_count].from = from_group >= 0 ? -1 : from;
    diag->edges[diag->edge_count].to = to_group >= 0 ? -1 : to;
    diag->edges[diag->edge_count].label = label_copy;
    diag->edges[diag->edge_count].style = style;
    diag->edges[diag->edge_count].from_group = from_group;
    diag->edges[diag->edge_count].to_group = to_group;
    diag->edge_count++;
    return 1;
}

static int add_edge(yamd_diag *diag, int from, int to, const char *label, size_t label_len) {
    return add_edge_ex(diag, from, to, -1, -1, 0u, label, label_len);
}

static int find_actor(const yamd_diag *diag, const char *id, size_t id_len) {
    int i;
    for (i = 0; i < diag->actor_count; i++) {
        if (strlen(diag->actors[i].id) == id_len &&
            memcmp(diag->actors[i].id, id, id_len) == 0) {
            return i;
        }
    }
    return -1;
}

static int add_actor(yamd_diag *diag, const char *id, size_t id_len, const char *label,
                     size_t label_len) {
    int index;
    if (diag->actor_count < 0) return -1;
    index = find_actor(diag, id, id_len);
    if (index >= 0) return index;
    if (diag->actor_count == diag->actor_cap) {
        int next = diag->actor_cap ? diag->actor_cap * 2 : 8;
        diag_actor *grown = (diag_actor *)realloc(diag->actors, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        diag->actors = grown;
        diag->actor_cap = next;
    }
    diag->actors[diag->actor_count].id = diag_strndup(id, id_len);
    diag->actors[diag->actor_count].label = diag_strndup(label, label_len);
    return diag->actor_count++;
}

static int add_activation(yamd_diag *diag, int actor, int start, int end, int level) {
    if (diag->activation_count == diag->activation_cap) {
        int next = diag->activation_cap ? diag->activation_cap * 2 : 8;
        diag_activation *grown =
            (diag_activation *)realloc(diag->activations, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        diag->activations = grown;
        diag->activation_cap = next;
    }
    diag->activations[diag->activation_count].actor = actor;
    diag->activations[diag->activation_count].start = start;
    diag->activations[diag->activation_count].end = end;
    diag->activations[diag->activation_count].level = level;
    diag->activation_count++;
    return 1;
}

static int ensure_active_top(yamd_diag *diag) {
    int i;
    int next = diag->actor_count + 4;
    if (diag->active_cap >= next) return 1;
    {
        diag_active **grown =
            (diag_active **)realloc(diag->active_top, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        for (i = diag->active_cap; i < next; i++) grown[i] = NULL;
        diag->active_top = grown;
        diag->active_cap = next;
    }
    return 1;
}

static int push_activation(yamd_diag *diag, int actor, int start) {
    diag_active *node;
    if (!ensure_active_top(diag) || actor < 0 || actor >= diag->active_cap) return 0;
    node = (diag_active *)malloc(sizeof *node);
    if (!node) return 0;
    node->start = start;
    node->level = diag->active_top[actor] ? diag->active_top[actor]->level + 1 : 0;
    node->prev = diag->active_top[actor];
    diag->active_top[actor] = node;
    return 1;
}

static int pop_activation(yamd_diag *diag, int actor, int end) {
    diag_active *node;
    if (!diag->active_top || actor < 0 || actor >= diag->active_cap) return 0;
    node = diag->active_top[actor];
    if (!node) return 0;
    diag->active_top[actor] = node->prev;
    (void)add_activation(diag, actor, node->start, end, node->level);
    free(node);
    return 1;
}

static int add_message(yamd_diag *diag, int from, int to, const char *text, size_t text_len) {
    if (diag->message_count == diag->message_cap) {
        int next = diag->message_cap ? diag->message_cap * 2 : 8;
        diag_message *grown =
            (diag_message *)realloc(diag->messages, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        diag->messages = grown;
        diag->message_cap = next;
    }
    diag->messages[diag->message_count].from = from;
    diag->messages[diag->message_count].to = to;
    diag->messages[diag->message_count].text = diag_strndup(text, text_len);
    if (diag->autonumber) {
        diag->messages[diag->message_count].number = diag->autonumber_next;
        diag->autonumber_next += diag->autonumber_step > 0 ? diag->autonumber_step : 1;
    } else {
        diag->messages[diag->message_count].number = 0;
    }
    diag->message_count++;
    return 1;
}

/* ---- Mermaid flowchart line parser (quotes, cylinders, & chains, rich links) */

typedef struct mmd_tok {
    char *id;
    char *label;
    int shape;
    int has_bracket;
    int group_idx; /* >= 0 when the token references a subgraph id instead of a node */
} mmd_tok;

static size_t skip_hspace_at(const char *s, size_t len, size_t p) {
    while (p < len && (s[p] == ' ' || s[p] == '\t')) p++;
    return p;
}

/* Cleans a Mermaid label/edge-label span: trims outer blanks, strips a single
 * pair of surrounding double quotes, and turns `<br>`, `<br/>`, `<br />` into
 * real newlines for multi-line layout and rendering. */
static char *clean_mmd_label(const char *s, size_t a, size_t b) {
    size_t i, out_len = 0;
    char *out;
    trim_span(s, &a, &b);
    if (b - a >= 2 && s[a] == '"' && s[b - 1] == '"') {
        a++;
        b--;
        trim_span(s, &a, &b);
    }
    out = (char *)malloc(b - a + 1u);
    if (!out) return NULL;
    for (i = a; i < b;) {
        if (s[i] == '<' && i + 3 < b && (s[i + 1] == 'b' || s[i + 1] == 'B') &&
            (s[i + 2] == 'r' || s[i + 2] == 'R')) {
            size_t j = i + 3;
            while (j < b && s[j] == ' ') j++;
            if (j < b && s[j] == '/') j++;
            if (j < b && s[j] == '>') {
                out[out_len++] = '\n';
                i = j + 1;
                continue;
            }
        }
        out[out_len++] = s[i++];
    }
    out[out_len] = '\0';
    return out;
}

static int mmd_id_char(char c) {
    return c != '[' && c != '(' && c != '{' && c != ' ' && c != '\t' && c != '-' &&
           c != '>' && c != '<' && c != '=' && c != '&' && c != '|' && c != ':' &&
           c != ';' && c != '"';
}

static size_t find_matching_delim(const char *s, size_t len, size_t open_pos, char open,
                                  char close) {
    size_t i = open_pos + 1;
    int in_quote = 0;
    (void)open;
    while (i < len) {
        if (in_quote) {
            if (s[i] == '\\' && i + 1 < len) {
                i += 2;
                continue;
            }
            if (s[i] == '"') in_quote = 0;
            i++;
            continue;
        }
        if (s[i] == '"') {
            in_quote = 1;
            i++;
            continue;
        }
        if (s[i] == close) return i;
        i++;
    }
    return len;
}

/* Reads `ID["Label"]`, `ID[("Label")]` (cylinder), `ID{Label}`, `ID(Label)` or a
 * bare `ID`. Never fails partially without cleaning up; returns end position. */
static size_t parse_mmd_node_token(const char *s, size_t len, size_t start, mmd_tok *out) {
    size_t i, id_start, id_end;
    size_t label_start = 0, label_end = 0;
    memset(out, 0, sizeof *out);
    out->shape = YAMD_DIAG_SHAPE_RECT;
    out->group_idx = -1;
    i = skip_hspace_at(s, len, start);
    id_start = i;
    while (i < len && mmd_id_char(s[i])) i++;
    id_end = i;
    if (id_end == id_start) return start;
    out->id = diag_strndup(s + id_start, id_end - id_start);
    out->label = diag_strndup("", 0);
    if (!out->id || !out->label) return start;
    if (i < len && (s[i] == '[' || s[i] == '(' || s[i] == '{')) {
        char open = s[i];
        char close = open == '[' ? ']' : (open == '(' ? ')' : '}');
        if (open == '[') {
            size_t p = skip_hspace_at(s, len, i + 1);
            if (p < len && s[p] == '(') {
                size_t close_paren = find_matching_delim(s, len, p, '(', ')');
                if (close_paren < len) {
                    size_t after = skip_hspace_at(s, len, close_paren + 1);
                    if (after < len && s[after] == ']') {
                        label_start = p + 1;
                        label_end = close_paren;
                        i = after + 1;
                        out->shape = YAMD_DIAG_SHAPE_CYLINDER;
                        out->has_bracket = 1;
                    }
                }
            }
        }
        if (!out->has_bracket) {
            size_t close_pos = find_matching_delim(s, len, i, open, close);
            label_start = i + 1;
            label_end = close_pos;
            i = close_pos < len ? close_pos + 1 : len;
            out->shape = open == '[' ? YAMD_DIAG_SHAPE_RECT
                        : (open == '(' ? YAMD_DIAG_SHAPE_ROUND : YAMD_DIAG_SHAPE_DIAMOND);
            out->has_bracket = 1;
        }
        free(out->label);
        out->label = clean_mmd_label(s, label_start, label_end);
        if (!out->label) out->label = diag_strndup("", 0);
    }
    return i;
}

static void free_mmd_tok(mmd_tok *tok) {
    if (!tok) return;
    free(tok->id);
    free(tok->label);
    tok->id = NULL;
    tok->label = NULL;
}

static int find_subgraph(const yamd_diag *diag, const char *id, size_t id_len) {
    int i;
    if (!diag || !id) return -1;
    for (i = 0; i < diag->sub_count; i++) {
        const char *sid = diag->subgraphs[i].id;
        if (sid && strlen(sid) == id_len && (id_len == 0 || memcmp(sid, id, id_len) == 0))
            return i;
    }
    return -1;
}

static int add_subgraph(yamd_diag *diag, const char *id, size_t id_len, const char *label,
                        size_t label_len) {
    diag_subgraph *sg;
    char *id_copy, *label_copy;
    if (diag->sub_count == diag->sub_cap) {
        int next = diag->sub_cap ? diag->sub_cap * 2 : 8;
        diag_subgraph *grown =
            (diag_subgraph *)realloc(diag->subgraphs, (size_t)next * sizeof *grown);
        if (!grown) return -1;
        diag->subgraphs = grown;
        diag->sub_cap = next;
    }
    id_copy = diag_strndup(id, id_len);
    label_copy = diag_strndup(label ? label : "", label_len);
    if (!id_copy || !label_copy) {
        free(id_copy);
        free(label_copy);
        return -1;
    }
    sg = &diag->subgraphs[diag->sub_count];
    sg->id = id_copy;
    sg->label = label_copy;
    sg->parent = diag->open_count > 0 ? diag->open_subs[diag->open_count - 1] : -1;
    return diag->sub_count++;
}

static int push_open_sub(yamd_diag *diag, int idx) {
    if (diag->open_count == diag->open_cap) {
        int next = diag->open_cap ? diag->open_cap * 2 : 8;
        int *grown = (int *)realloc(diag->open_subs, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        diag->open_subs = grown;
        diag->open_cap = next;
    }
    diag->open_subs[diag->open_count++] = idx;
    return 1;
}

/* Parses `A & B & C` (or a single node token) into a heap token list. */
static int parse_mmd_node_group(yamd_diag *diag, const char *s, size_t len, size_t *pos,
                                mmd_tok **out_toks, int *out_count) {
    mmd_tok *list = NULL;
    int count = 0, cap = 0;
    size_t p = *pos;
    for (;;) {
        mmd_tok tok;
        size_t next = parse_mmd_node_token(s, len, p, &tok);
        if (next == p || !tok.id) {
            free_mmd_tok(&tok);
            break;
        }
        if (count == cap) {
            int next_cap = cap ? cap * 2 : 4;
            mmd_tok *grown = (mmd_tok *)realloc(list, (size_t)next_cap * sizeof *grown);
            if (!grown) {
                free_mmd_tok(&tok);
                break;
            }
            list = grown;
            cap = next_cap;
        }
        list[count++] = tok;
        p = skip_hspace_at(s, len, next);
        if (p < len && s[p] == '&') {
            p = skip_hspace_at(s, len, p + 1);
            diag->enhanced_flow = 1;
            continue;
        }
        break;
    }
    if (count == 0) {
        free(list);
        return 0;
    }
    *pos = p;
    *out_toks = list;
    *out_count = count;
    return 1;
}

/* Matches a link operator at or after `pos` (spaces allowed before it), plus an
 * optional `|label|`. Returns 1 and fills `after`, `style`, `label`. */
static int match_mmd_link(const char *s, size_t len, size_t pos, size_t *after,
                          unsigned *style, char **label) {
    size_t p = skip_hspace_at(s, len, pos);
    size_t q;
    unsigned st = 0u;
    if (p >= len) return 0;
    if (s[p] == '<') {
        /* Bidirectional: `<-->`, `<--->`, or `<-.->`. */
        if (p + 4 < len && s[p + 1] == '-' && s[p + 2] == '.' && s[p + 3] == '-' &&
            s[p + 4] == '>') {
            st = YAMD_DIAG_EDGE_DASHED | YAMD_DIAG_EDGE_BIDIR;
            q = p + 5;
        } else if (p + 2 < len && s[p + 1] == '-' && s[p + 2] == '-') {
            q = p + 2;
            while (q < len && s[q] == '-') q++;
            if (q >= len || s[q] != '>') return 0;
            q++;
            st = YAMD_DIAG_EDGE_BIDIR;
        } else {
            return 0;
        }
    } else if (s[p] == '-') {
        if (p + 1 < len && s[p + 1] == '.') {
            /* Dotted arrow `-.->` (also `-.-->` etc.). */
            q = p + 2;
            while (q < len && s[q] == '-') q++;
            if (q >= len || s[q] != '>') return 0;
            q++;
            st = YAMD_DIAG_EDGE_DASHED;
        } else {
            q = p + 1;
            while (q < len && s[q] == '-') q++;
            if (q >= len || s[q] != '>') return 0;
            q++;
        }
    } else if (s[p] == '=') {
        q = p + 1;
        while (q < len && s[q] == '=') q++;
        if (q >= len || s[q] != '>') return 0;
        q++;
    } else {
        return 0;
    }
    *label = NULL;
    {
        size_t r = skip_hspace_at(s, len, q);
        if (r < len && s[r] == '|') {
            size_t close = r + 1;
            while (close < len && s[close] != '|') close++;
            *label = clean_mmd_label(s, r + 1, close);
            if (!*label) return 0;
            q = close < len ? close + 1 : len;
        }
    }
    *after = q;
    *style = st;
    return 1;
}

static void resolve_mmd_node_token(yamd_diag *diag, mmd_tok *tok) {
    int idx;
    if (!tok->id || !tok->id[0]) return;
    if (tok->group_idx >= 0) return;
    if (!tok->has_bracket) {
        int sg = find_subgraph(diag, tok->id, strlen(tok->id));
        if (sg >= 0 &&
            find_node(diag, tok->id, strlen(tok->id)) < 0) {
            tok->group_idx = sg;
            diag->enhanced_flow = 1;
            return;
        }
    }
    idx = add_node(diag, tok->id, strlen(tok->id), tok->label ? tok->label : "",
                   tok->label ? strlen(tok->label) : 0);
    if (idx < 0) return;
    if (tok->has_bracket) diag->nodes[idx].shape = tok->shape;
    if (diag->open_count > 0 && diag->nodes[idx].owner_sub < 0)
        diag->nodes[idx].owner_sub = diag->open_subs[diag->open_count - 1];
    if (diag->nodes[idx].shape == YAMD_DIAG_SHAPE_CYLINDER ||
        (diag->nodes[idx].label && strchr(diag->nodes[idx].label, '\n') != NULL))
        diag->enhanced_flow = 1;
}

/* Parses a `subgraph ID["Title"]` (or `subgraph ID [Title]` / `subgraph Title`)
 * line, pushing it onto the open subgraph stack. */
static void parse_subgraph_line(yamd_diag *diag, const char *s, size_t len, size_t pos) {
    size_t p = skip_hspace_at(s, len, pos + 8); /* strlen("subgraph") */
    size_t id_start = p, id_end;
    char *id = NULL, *label = NULL;
    if (p >= len) return;
    while (p < len && s[p] != '[' && s[p] != ' ' && s[p] != '\t' && s[p] != '\n') p++;
    id_end = p;
    id = diag_strndup(s + id_start, id_end - id_start);
    if (!id) return;
    p = skip_hspace_at(s, len, p);
    if (p < len && s[p] == '[') {
        size_t close_pos = find_matching_delim(s, len, p, '[', ']');
        label = clean_mmd_label(s, p + 1, close_pos);
    } else {
        trim_span(s, &id_start, &id_end);
        if (id_end - id_start >= 2 && s[id_start] == '"' && s[id_end - 1] == '"') {
            free(label);
            label = clean_mmd_label(s, id_start, id_end);
            free(id);
            id = diag_strndup(s + id_start + 1, id_end - id_start - 2);
        } else {
            label = diag_strndup(id, strlen(id));
        }
    }
    if (!label) label = diag_strndup("", 0);
    if (label) {
        int sg = add_subgraph(diag, id, strlen(id), label, strlen(label));
        free(label);
        if (sg >= 0) (void)push_open_sub(diag, sg);
    }
    free(id);
}

static void parse_flow_line(yamd_diag *diag, const char *s, size_t len) {
    size_t pos = 0;
    mmd_tok *lhs = NULL, *rhs = NULL;
    int lhs_n = 0, rhs_n = 0;
    size_t arrow_after = 0;
    unsigned arrow_style = 0u;
    char *edge_label = NULL;
    trim_span(s, &pos, &len);
    if (pos >= len) return;
    if (s[pos] == '%' && pos + 1 < len && s[pos + 1] == '%') return;
    pos = skip_hspace_at(s, len, pos);
    if (ci_prefix(s + pos, len - pos, "graph ") || ci_prefix(s + pos, len - pos, "flowchart ")) {
        if (mem_contains(s + pos, len - pos, "LR") || mem_contains(s + pos, len - pos, "RL")) {
            diag->left_to_right = 1;
        }
        return;
    }
    if (ci_prefix(s + pos, len - pos, "style ") || ci_prefix(s + pos, len - pos, "classdef ") ||
        ci_prefix(s + pos, len - pos, "class ") || ci_prefix(s + pos, len - pos, "linkstyle ") ||
        ci_prefix(s + pos, len - pos, "click ") || ci_prefix(s + pos, len - pos, "direction ") ||
        ci_prefix(s + pos, len - pos, "acctitle") || ci_prefix(s + pos, len - pos, "accdescr")) {
        return;
    }
    if (ci_prefix(s + pos, len - pos, "subgraph") &&
        (pos + 8 == len || s[pos + 8] == ' ' || s[pos + 8] == '\t')) {
        parse_subgraph_line(diag, s, len, pos);
        return;
    }
    if ((len - pos == 3 && memcmp(s + pos, "end", 3) == 0) ||
        (len - pos == 4 && memcmp(s + pos, "end;", 4) == 0)) {
        if (diag->open_count > 0) diag->open_count--;
        return;
    }
    if (!parse_mmd_node_group(diag, s, len, &pos, &lhs, &lhs_n)) return;
    if (!match_mmd_link(s, len, pos, &arrow_after, &arrow_style, &edge_label)) {
        int i;
        for (i = 0; i < lhs_n; i++) resolve_mmd_node_token(diag, &lhs[i]);
        {
            int k;
            for (k = 0; k < lhs_n; k++) free_mmd_tok(&lhs[k]);
            free(lhs);
        }
        return;
    }
    if (arrow_style != 0u) diag->enhanced_flow = 1;
    for (;;) {
        int i, j;
        size_t rhs_pos = arrow_after;
        if (!parse_mmd_node_group(diag, s, len, &rhs_pos, &rhs, &rhs_n)) break;
        for (i = 0; i < lhs_n; i++) {
            resolve_mmd_node_token(diag, &lhs[i]);
            for (j = 0; j < rhs_n; j++) {
                resolve_mmd_node_token(diag, &rhs[j]);
                if (lhs[i].id && rhs[j].id) {
                    int lf = lhs[i].group_idx;
                    int rf = rhs[j].group_idx;
                    int from = lf >= 0 ? -1 : find_node(diag, lhs[i].id, strlen(lhs[i].id));
                    int to = rf >= 0 ? -1 : find_node(diag, rhs[j].id, strlen(rhs[j].id));
                    add_edge_ex(diag, from, to, lf, rf, arrow_style,
                                edge_label ? edge_label : "",
                                edge_label ? strlen(edge_label) : 0);
                }
            }
        }
        {
            size_t k;
            for (k = 0; k < (size_t)lhs_n; k++) free_mmd_tok(&lhs[k]);
            free(lhs);
            lhs = rhs;
            lhs_n = rhs_n;
            rhs = NULL;
            rhs_n = 0;
        }
        pos = skip_hspace_at(s, len, rhs_pos);
        free(edge_label);
        edge_label = NULL;
        if (!match_mmd_link(s, len, pos, &arrow_after, &arrow_style, &edge_label)) break;
        if (arrow_style != 0u) diag->enhanced_flow = 1;
    }
    {
        int k;
        for (k = 0; k < lhs_n; k++) free_mmd_tok(&lhs[k]);
        free(lhs);
    }
    free(edge_label);
}

/* ---- flowchart.js (`id=>type: label`, `a->b`, `cond(yes)->io`) --------------- */

typedef struct fc_type_entry {
    const char *name;
    size_t len;
    int shape;
} fc_type_entry;

typedef struct fc_def_match {
    size_t id_start;
    size_t id_end;
    size_t label_start;
    size_t label_end;
    int shape;
} fc_def_match;

typedef struct fc_ref_span {
    size_t id_start;
    size_t id_end;
    size_t label_start;
    size_t label_end;
} fc_ref_span;

static int fc_is_ident_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static int fc_is_ident_char(char c) {
    return fc_is_ident_start(c) || (c >= '0' && c <= '9');
}

static void fc_skip_hspace(const char *s, size_t len, size_t *p) {
    while (*p < len && (s[*p] == ' ' || s[*p] == '\t')) (*p)++;
}

static int fc_is_comment_or_blank(const char *s, size_t len) {
    size_t p = 0;
    fc_skip_hspace(s, len, &p);
    if (p == len) return 1;
    if (s[p] == '#') return 1;
    if (s[p] == '%' && p + 1 < len && s[p + 1] == '%') return 1;
    if (s[p] == '/' && p + 1 < len && s[p + 1] == '/') return 1;
    return 0;
}

/* Recognises `id=>type` at the start of a line for one of the seven official
 * flowchart.js types, so Mermaid `A==>B` or labels containing `=>` inside
 * brackets never trigger flowchart.js parsing. */
static int match_flowchart_def(const char *s, size_t len, fc_def_match *out) {
    static const fc_type_entry k_types[] = {
        { "start", sizeof "start" - 1u, YAMD_DIAG_SHAPE_ROUND },
        { "end", sizeof "end" - 1u, YAMD_DIAG_SHAPE_ROUND },
        { "operation", sizeof "operation" - 1u, YAMD_DIAG_SHAPE_RECT },
        { "condition", sizeof "condition" - 1u, YAMD_DIAG_SHAPE_DIAMOND },
        { "inputoutput", sizeof "inputoutput" - 1u, YAMD_DIAG_SHAPE_PARALLELOGRAM },
        { "subroutine", sizeof "subroutine" - 1u, YAMD_DIAG_SHAPE_SUBROUTINE },
        { "parallel", sizeof "parallel" - 1u, YAMD_DIAG_SHAPE_PARALLEL }
    };
    size_t p = 0, id_start, id_end, t, lp, lend;
    if (!s || !out) return 0;
    fc_skip_hspace(s, len, &p);
    if (p >= len || !fc_is_ident_start(s[p])) return 0;
    id_start = p;
    while (p < len && fc_is_ident_char(s[p])) p++;
    id_end = p;
    fc_skip_hspace(s, len, &p);
    if (p + 1 >= len || s[p] != '=' || s[p + 1] != '>') return 0;
    p += 2;
    fc_skip_hspace(s, len, &p);
    for (t = 0; t < sizeof k_types / sizeof k_types[0]; t++) {
        size_t klen = k_types[t].len;
        if (p + klen > len || memcmp(s + p, k_types[t].name, klen) != 0) continue;
        if (p + klen < len && s[p + klen] != ':' && s[p + klen] != ' ' &&
            s[p + klen] != '\t') {
            continue;
        }
        out->id_start = id_start;
        out->id_end = id_end;
        out->shape = k_types[t].shape;
        lp = p + klen;
        fc_skip_hspace(s, len, &lp);
        if (lp < len && s[lp] == ':') {
            lp++;
            fc_skip_hspace(s, len, &lp);
        }
        lend = len;
        while (lend > lp && (s[lend - 1] == ' ' || s[lend - 1] == '\t')) lend--;
        out->label_start = lp;
        out->label_end = lend;
        return 1;
    }
    return 0;
}

static int source_has_flowchart_def(const char *source, size_t len) {
    size_t i = 0;
    int first_content_seen = 0;
    while (i < len) {
        size_t start = i, end;
        fc_def_match m = {0, 0, 0, 0, 0};
        while (i < len && source[i] != '\n' && source[i] != '\r') i++;
        end = i;
        if (i < len) {
            if (source[i] == '\r' && i + 1 < len && source[i + 1] == '\n') i += 2;
            else i++;
        }
        if (fc_is_comment_or_blank(source + start, end - start)) continue;
        /* An explicit Mermaid header keeps Mermaid parsing even if a later
         * line happens to look like a flowchart.js definition. */
        if (!first_content_seen) {
            size_t p = start;
            while (p < end && (source[p] == ' ' || source[p] == '\t')) p++;
            if (ci_prefix(source + p, end - p, "graph ") ||
                ci_prefix(source + p, end - p, "flowchart ")) {
                return 0;
            }
            first_content_seen = 1;
        }
        if (match_flowchart_def(source + start, end - start, &m)) return 1;
    }
    return 0;
}

static int parse_flowchart_def_line(yamd_diag *diag, const char *s, size_t len) {
    fc_def_match m = {0, 0, 0, 0, 0};
    char *id_z;
    int idx;
    if (!match_flowchart_def(s, len, &m)) return 0;
    id_z = diag_strndup(s + m.id_start, m.id_end - m.id_start);
    if (!id_z) return 1; /* a definition line, never an edge line */
    idx = add_node(diag, id_z, m.id_end - m.id_start, s + m.label_start,
                   m.label_end - m.label_start);
    free(id_z);
    if (idx >= 0 && idx < diag->node_count) diag->nodes[idx].shape = m.shape;
    return 1;
}

/* One reference in a connection chain: `id` or `id(branch)`. The `(branch)`
 * label belongs to the OUTGOING edge of `id` (the edge after its `->`), matching
 * flowchart.js `cond(yes)->io` and `cond(no)->sub(right)->op`. Indices are
 * offsets into s[0..len). */
static int parse_fc_ref(const char *s, size_t len, size_t *pos, fc_ref_span *ref) {
    size_t p = *pos, id_end;
    ref->id_start = p;
    ref->id_end = p;
    ref->label_start = p;
    ref->label_end = p;
    fc_skip_hspace(s, len, &p);
    if (p >= len || !fc_is_ident_start(s[p])) return 0;
    ref->id_start = p;
    while (p < len && fc_is_ident_char(s[p])) p++;
    id_end = p;
    ref->id_end = id_end;
    ref->label_start = id_end;
    ref->label_end = id_end;
    if (p < len && s[p] == '(') {
        size_t rp = p + 1, a, b;
        while (rp < len && s[rp] != ')') rp++;
        if (rp >= len) return 0; /* unclosed `(`: malformed reference */
        a = p + 1;
        b = rp;
        trim_span(s, &a, &b);
        ref->label_start = a;
        ref->label_end = b;
        p = rp + 1;
    }
    *pos = p;
    return 1;
}

/* Undefined ids referenced by `->` become placeholder nodes with label "" (so
 * layout displays their id and a later `=>` definition can still supply label
 * and shape). Self-loops are kept as ordinary edges: compute_layers caps passes
 * at node_count, and renderers skip zero-length segments. Malformed hops
 * (trailing `->`, unclosed `(`, non-id tokens) stop the chain without emitting
 * any partial edge. */
static void parse_flowchart_conn_line(yamd_diag *diag, const char *s, size_t len) {
    size_t p = 0;
    fc_ref_span cur, next;
    if (fc_is_comment_or_blank(s, len)) return;
    if (!parse_fc_ref(s, len, &p, &cur)) return;
    for (;;) {
        size_t q = p;
        char *cur_id, *next_id;
        int left, right;
        while (q < len && (s[q] == ' ' || s[q] == '\t')) q++;
        if (q + 1 >= len || s[q] != '-' || s[q + 1] != '>') break;
        p = q + 2;
        if (!parse_fc_ref(s, len, &p, &next)) break;
        cur_id = diag_strndup(s + cur.id_start, cur.id_end - cur.id_start);
        next_id = diag_strndup(s + next.id_start, next.id_end - next.id_start);
        if (cur_id && next_id) {
            left = add_node(diag, cur_id, cur.id_end - cur.id_start, "", 0);
            right = add_node(diag, next_id, next.id_end - next.id_start, "", 0);
            if (left >= 0 && right >= 0 && left < diag->node_count &&
                right < diag->node_count) {
                (void)add_edge(diag, left, right, s + cur.label_start,
                               cur.label_end - cur.label_start);
            }
        }
        free(cur_id);
        free(next_id);
        cur = next;
    }
}

static void parse_sequence_line(yamd_diag *diag, const char *s, size_t len) {
    size_t pos = 0;
    trim_span(s, &pos, &len);
    if (pos >= len) return;
    if (ci_prefix(s + pos, len - pos, "sequencediagram")) return;
    if (ci_prefix(s + pos, len - pos, "participant ")) {
        size_t a = pos + 12;
        size_t b = a;
        size_t label_start = 0, label_end = 0;
        while (b < len && s[b] != ' ' && s[b] != '\t') b++;
        if (b + 4 <= len && ci_prefix(s + b, len - b, " as ")) {
            label_start = b + 4;
            label_end = len;
            trim_span(s, &label_start, &label_end);
        }
        add_actor(diag, s + a, b - a, label_start ? s + label_start : s + a,
                  label_start ? label_end - label_start : b - a);
        return;
    }
    if (ci_prefix(s + pos, len - pos, "autonumber")) {
        size_t rest = pos + 10;
        while (rest < len && (s[rest] == ' ' || s[rest] == '\t')) rest++;
        if (rest == len) {
            diag->autonumber = 1;
            diag->autonumber_next = 1;
            diag->autonumber_step = 1;
        } else if (rest + 3 == len && ci_prefix(s + rest, 3, "off")) {
            diag->autonumber = 0;
        } else {
            char buf[64];
            size_t n = len - rest;
            char *end = NULL, *e2 = NULL;
            long start, step = 1;
            if (n >= sizeof buf) return;
            memcpy(buf, s + rest, n);
            buf[n] = '\0';
            start = strtol(buf, &end, 10);
            if (end == buf) return;
            while (*end == ' ' || *end == '\t') end++;
            if (*end) {
                step = strtol(end, &e2, 10);
                if (e2 == end) return;
                while (*e2 == ' ' || *e2 == '\t') e2++;
                if (*e2) return;
            }
            if (start < -1000000000L || start > 1000000000L || step < -1000000000L ||
                step > 1000000000L || step == 0)
                return;
            diag->autonumber = 1;
            diag->autonumber_next = (int)start;
            diag->autonumber_step = (int)step;
        }
        return;
    }
    if (ci_prefix(s + pos, len - pos, "activate ") ||
        ci_prefix(s + pos, len - pos, "deactivate ")) {
        int activate = ci_prefix(s + pos, len - pos, "activate ");
        size_t a = pos + (activate ? 9u : 11u);
        size_t b = a;
        int actor;
        while (b < len && s[b] != ' ' && s[b] != '\t') b++;
        if (b == a) return;
        actor = add_actor(diag, s + a, b - a, s + a, b - a);
        if (activate)
            (void)push_activation(diag, actor, diag->message_count);
        else
            (void)pop_activation(diag, actor, diag->message_count);
        return;
    }
    {
        static const char *const k_arrows[] = {
            "-->>", "->>", "-->", "--x", "--)", "->", "-x", "-)"
        };
        size_t i, k;
        size_t arrow = 0, arrow_len = 0;
        for (i = pos; i + 1 < len && !arrow_len; i++) {
            if (s[i] != '-' && s[i] != '<') continue;
            for (k = 0; k < sizeof(k_arrows) / sizeof(k_arrows[0]); k++) {
                size_t alen = strlen(k_arrows[k]);
                if (alen <= len - i && memcmp(s + i, k_arrows[k], alen) == 0) {
                    arrow = i;
                    arrow_len = alen;
                    break;
                }
            }
        }
        if (!arrow_len) return;
        {
            size_t left_end = arrow;
            size_t right_start = arrow + arrow_len;
            size_t right_end = right_start;
            size_t text_start = 0;
            int a, b;
            while (left_end > pos && (s[left_end - 1] == ' ' || s[left_end - 1] == '\t')) {
                left_end--;
            }
            while (right_end < len && s[right_end] != ':' && s[right_end] != ' ' &&
                   s[right_end] != '\t') {
                right_end++;
            }
            if (left_end <= pos || right_end == right_start) return;
            if (right_end < len && s[right_end] == ':') {
                text_start = right_end + 1;
                while (text_start < len && s[text_start] == ' ') text_start++;
            }
            a = add_actor(diag, s + pos, left_end - pos, s + pos, left_end - pos);
            b = add_actor(diag, s + right_start, right_end - right_start, s + right_start,
                          right_end - right_start);
            add_message(diag, a, b, text_start ? s + text_start : "", text_start ? len - text_start : 0);
        }
    }
}

/* ---- FR-DIA-004: pie, class, state, gantt and ER diagrams ------------------ */

static int span_eq_ci(const char *s, size_t len, const char *word) {
    size_t i;
    if (!s || !word) return 0;
    for (i = 0; word[i]; i++) {
        char a, b;
        if (i >= len) return 0;
        a = s[i];
        b = word[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return len == i;
}

/* Matches `kw` (lowercase literal) at *p in line span [0, end), requiring a
 * boundary of end-of-line, space, tab or `{`, and advancing *p past `kw`. */
static int kw_at(const char *s, size_t end, size_t *p, const char *kw) {
    size_t q, klen;
    if (!s || !p || !kw || *p > end) return 0;
    q = *p;
    klen = strlen(kw);
    if (klen > end - q || !ci_prefix(s + q, end - q, kw)) return 0;
    q += klen;
    if (q < end && s[q] != ' ' && s[q] != '\t' && s[q] != '{') return 0;
    *p = q;
    return 1;
}

static int diag_line_skippable(const char *s, size_t len) {
    size_t p = 0;
    if (!s) return 1;
    fc_skip_hspace(s, len, &p);
    if (p == len) return 1;
    if (s[p] == '#') return 1;
    if (s[p] == '%' && p + 1 < len && s[p + 1] == '%') return 1;
    if (s[p] == '/' && p + 1 < len && s[p + 1] == '/') return 1;
    if (len - p >= 8 && ci_prefix(s + p, len - p, "acctitle") &&
        (p + 8 == len || s[p + 8] == ':' || s[p + 8] == ' ' || s[p + 8] == '\t')) {
        return 1;
    }
    if (len - p >= 8 && ci_prefix(s + p, len - p, "accdescr") &&
        (p + 8 == len || s[p + 8] == ':' || s[p + 8] == ' ' || s[p + 8] == '\t')) {
        return 1;
    }
    return 0;
}

static void trim_unquote(const char *s, size_t *a, size_t *b) {
    trim_span(s, a, b);
    if (*b - *a >= 2 && s[*a] == '"' && s[*b - 1] == '"') {
        (*a)++;
        (*b)--;
    }
}

static void diag_set_title_span(yamd_diag *diag, const char *s, size_t a, size_t b) {
    char *copy;
    if (!diag || !s) return;
    trim_span(s, &a, &b);
    if (b <= a) return;
    copy = diag_strndup(s + a, b - a);
    if (!copy) return;
    free(diag->title);
    diag->title = copy;
}

static void set_node_label(yamd_diag *diag, int index, const char *label, size_t label_len) {
    char *copy;
    if (!diag || index < 0 || index >= diag->node_count || !label) return;
    copy = diag_strndup(label, label_len);
    if (!copy) return;
    free(diag->nodes[index].label);
    diag->nodes[index].label = copy;
}

static void count_braces(yamd_diag *diag, const char *s, size_t a, size_t b) {
    size_t k;
    if (!diag || !s || b <= a) return;
    for (k = a; k < b; k++) {
        if (s[k] == '{') {
            diag->body_depth++;
        } else if (s[k] == '}' && diag->body_depth > 0) {
            diag->body_depth--;
        }
    }
}

static yamd_diag_subtype detect_sub_kind(const char *source, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        size_t line_start = pos, line_end, p, word_end;
        while (pos < len && source[pos] != '\n' && source[pos] != '\r') pos++;
        line_end = pos;
        if (pos < len) {
            if (source[pos] == '\r' && pos + 1 < len && source[pos + 1] == '\n') pos += 2;
            else pos++;
        }
        if (diag_line_skippable(source + line_start, line_end - line_start)) continue;
        p = line_start;
        while (p < line_end && (source[p] == ' ' || source[p] == '\t')) p++;
        word_end = p;
        while (word_end < line_end && source[word_end] != ' ' &&
               source[word_end] != '\t' && source[word_end] != '{') {
            word_end++;
        }
        if (span_eq_ci(source + p, word_end - p, "pie")) return YAMD_DIAG_SUB_PIE;
        if (span_eq_ci(source + p, word_end - p, "classdiagram")) return YAMD_DIAG_SUB_CLASS;
        if (span_eq_ci(source + p, word_end - p, "statediagram") ||
            span_eq_ci(source + p, word_end - p, "statediagram-v2")) {
            return YAMD_DIAG_SUB_STATE;
        }
        if (span_eq_ci(source + p, word_end - p, "gantt")) return YAMD_DIAG_SUB_GANTT;
        if (span_eq_ci(source + p, word_end - p, "erdiagram")) return YAMD_DIAG_SUB_ER;
        return YAMD_DIAG_SUB_NONE;
    }
    return YAMD_DIAG_SUB_NONE;
}

static yamd_diag_kind kind_for_sub_kind(yamd_diag_subtype sub_kind) {
    switch (sub_kind) {
    case YAMD_DIAG_SUB_PIE: return YAMD_DIAG_PIE;
    case YAMD_DIAG_SUB_CLASS: return YAMD_DIAG_CLASS;
    case YAMD_DIAG_SUB_STATE: return YAMD_DIAG_STATE;
    case YAMD_DIAG_SUB_GANTT: return YAMD_DIAG_GANTT;
    case YAMD_DIAG_SUB_ER: return YAMD_DIAG_ER;
    default: return YAMD_DIAG_FLOW;
    }
}

static void parse_pie_line(yamd_diag *diag, const char *s, size_t len) {
    size_t a = 0, b = len, q, r, la = 0, lb = 0, va = 0, vb = 0, k;
    char *tmp, *endp;
    double val;
    char idbuf[32];
    int idx;
    if (diag_line_skippable(s, len)) return;
    trim_span(s, &a, &b);
    if (a >= b) return;
    q = a;
    while (q < b && s[q] != ' ' && s[q] != '\t') q++;
    if (span_eq_ci(s + a, q - a, "pie")) {
        r = q;
        fc_skip_hspace(s, b, &r);
        if (kw_at(s, b, &r, "title")) diag_set_title_span(diag, s, r, b);
        return; /* header line never creates a slice */
    }
    if (span_eq_ci(s + a, q - a, "title")) {
        diag_set_title_span(diag, s, q, b);
        return;
    }
    if (s[a] == '"') {
        q = a + 1;
        while (q < b && s[q] != '"') q++;
        if (q >= b) return;
        la = a + 1;
        lb = q;
        r = q + 1;
        fc_skip_hspace(s, b, &r);
        if (r >= b || s[r] != ':') return;
        va = r + 1;
    } else {
        q = a;
        while (q < b && s[q] != ':') q++;
        if (q >= b) return;
        la = a;
        lb = q;
        va = q + 1;
    }
    trim_span(s, &la, &lb);
    if (lb <= la) return;
    vb = b;
    for (k = va; k + 1 < vb; k++) {
        if (s[k] == '%' && s[k + 1] == '%') {
            vb = k;
            break;
        }
    }
    trim_span(s, &va, &vb);
    if (vb <= va) return;
    /* strtod needs a NUL-terminated buffer; the source span is not terminated. */
    tmp = diag_strndup(s + va, vb - va);
    if (!tmp) return;
    endp = NULL;
    val = strtod(tmp, &endp);
    if (!endp || endp == tmp) {
        free(tmp);
        return;
    }
    while (*endp == ' ' || *endp == '\t') endp++;
    if (*endp != '\0' || !isfinite(val) || val < 0.0) {
        free(tmp);
        return;
    }
    free(tmp);
    snprintf(idbuf, sizeof idbuf, "item%d", diag->node_count);
    idx = add_node(diag, idbuf, strlen(idbuf), s + la, lb - la);
    if (idx >= 0 && idx < diag->node_count) diag->nodes[idx].value = val;
}

static void parse_class_line(yamd_diag *diag, const char *s, size_t len) {
    static const char *const k_ops[] = {
        "<|--", "..|>", "-->", "*--", "o--", "..>"
    };
    size_t p = 0, end = len, q, r, la, ra, oplen, lal, lbl;
    int left_idx, right_idx, oi;
    if (diag_line_skippable(s, len)) return;
    if (diag->body_depth > 0) {
        count_braces(diag, s, 0, len);
        return;
    }
    trim_span(s, &p, &end);
    if (p >= end) return;
    q = p;
    if (kw_at(s, end, &q, "classdiagram")) return;
    q = p;
    if (kw_at(s, end, &q, "direction")) return;
    q = p;
    if (kw_at(s, end, &q, "style")) return;
    q = p;
    if (kw_at(s, end, &q, "classdef")) return;
    q = p;
    if (kw_at(s, end, &q, "note")) return;
    q = p;
    if (kw_at(s, end, &q, "class")) {
        fc_skip_hspace(s, end, &q);
        la = q;
        while (q < end && s[q] != ' ' && s[q] != '\t' && s[q] != '{' &&
               s[q] != '}' && s[q] != ';') {
            q++;
        }
        if (q > la) (void)add_node(diag, s + la, q - la, s + la, q - la);
        count_braces(diag, s, q, end);
        return;
    }
    /* Relation: left entity token then one of the six operators. */
    la = p;
    while (la < end && s[la] != ' ' && s[la] != '\t' && s[la] != '<' &&
           s[la] != '>' && s[la] != '-' && s[la] != '.' && s[la] != '{' &&
           s[la] != '}' && s[la] != ':') {
        la++;
    }
    if (la == p) return;
    q = la;
    fc_skip_hspace(s, end, &q);
    oplen = 0;
    for (oi = 0; oi < (int)(sizeof k_ops / sizeof k_ops[0]); oi++) {
        size_t cand = strlen(k_ops[oi]);
        if (cand <= end - q && memcmp(s + q, k_ops[oi], cand) == 0) {
            oplen = cand;
            break;
        }
    }
    if (oplen == 0) return;
    r = q + oplen;
    fc_skip_hspace(s, end, &r);
    ra = r;
    while (r < end && s[r] != ' ' && s[r] != '\t' && s[r] != ':' &&
           s[r] != '{' && s[r] != '}' && s[r] != ';') {
        r++;
    }
    if (r == ra) return;
    lal = lbl = end;
    q = r;
    fc_skip_hspace(s, end, &q);
    if (q < end && s[q] == ':') {
        lal = q + 1;
        lbl = end;
        trim_unquote(s, &lal, &lbl);
    }
    /* Both `A<|--B` and `A <|-- B` stop right entity before label colon. */
    left_idx = add_node(diag, s + p, la - p, s + p, la - p);
    right_idx = add_node(diag, s + ra, r - ra, s + ra, r - ra);
    if (left_idx >= 0 && right_idx >= 0) {
        (void)add_edge(diag, left_idx, right_idx, s + lal, lbl - lal);
    }
}

/* State endpoint token at *pos bounded by `limit`; adds (or reuses) its node and
 * returns its index through out_idx. `[*]` maps to `[*]_start` on the left side of
 * `-->` and `[*]_end` on the right side. */
static int state_ref_node(yamd_diag *diag, const char *s, size_t limit, size_t *pos,
                          int is_left, int *out_idx) {
    size_t p, a, b;
    int idx;
    if (!diag || !s || !pos || !out_idx || *pos > limit) return 0;
    p = *pos;
    fc_skip_hspace(s, limit, &p);
    if (p <= limit && limit - p >= 3 && memcmp(s + p, "[*]", 3) == 0) {
        const char *pid = is_left ? "[*]_start" : "[*]_end";
        idx = add_node(diag, pid, strlen(pid), "[*]", 3);
        if (idx < 0 || idx >= diag->node_count) return 0;
        *pos = p + 3;
        *out_idx = idx;
        return 1;
    }
    a = p;
    while (p < limit && s[p] != ' ' && s[p] != '\t' && s[p] != ':' &&
           s[p] != '{' && s[p] != '}' && s[p] != ';' && s[p] != '-') {
        p++;
    }
    b = p;
    if (b == a) return 0;
    idx = add_node(diag, s + a, b - a, s + a, b - a);
    if (idx < 0 || idx >= diag->node_count) return 0;
    *pos = p;
    *out_idx = idx;
    return 1;
}

static void parse_state_line(yamd_diag *diag, const char *s, size_t len) {
    size_t p = 0, end = len, q, r, b, k, la, rt, colon_pos, lal, lbl, arrow_pos = 0;
    size_t lp, rp, right_limit;
    int left_idx = -1, right_idx = -1, found_arrow = 0, idx;
    if (diag_line_skippable(s, len)) return;
    trim_span(s, &p, &end);
    if (p >= end) return;
    q = p;
    if (kw_at(s, end, &q, "statediagram")) return;
    q = p;
    if (kw_at(s, end, &q, "statediagram-v2")) return;
    q = p;
    if (kw_at(s, end, &q, "direction")) return;
    q = p;
    if (kw_at(s, end, &q, "note")) return;
    q = p;
    if (kw_at(s, end, &q, "state")) {
        fc_skip_hspace(s, end, &q);
        if (q < end && s[q] == '"') {
            la = q + 1;
            b = la;
            while (b < end && s[b] != '"') b++;
            if (b >= end) return;
            r = b + 1;
            fc_skip_hspace(s, end, &r);
            if (kw_at(s, end, &r, "as")) {
                fc_skip_hspace(s, end, &r);
                k = r;
                while (r < end && s[r] != ' ' && s[r] != '\t' && s[r] != '{' &&
                       s[r] != '}' && s[r] != ';' && s[r] != ':') {
                    r++;
                }
                if (r > k) {
                    idx = add_node(diag, s + k, r - k, s + la, b - la);
                    if (idx >= 0 && idx < diag->node_count) {
                        set_node_label(diag, idx, s + la, b - la);
                    }
                }
            }
            return;
        }
        la = q;
        while (q < end && s[q] != ' ' && s[q] != '\t' && s[q] != '{' &&
               s[q] != '}' && s[q] != ';' && s[q] != ':') {
            q++;
        }
        if (q > la) (void)add_node(diag, s + la, q - la, s + la, q - la);
        count_braces(diag, s, q, end);
        return;
    }
    /* Transition `a --> b [: label]`; composite bodies are flattened. */
    for (k = p; k + 2 < end; k++) {
        if (s[k] == '-' && s[k + 1] == '-' && s[k + 2] == '>') {
            arrow_pos = k;
            found_arrow = 1;
            break;
        }
    }
    if (!found_arrow) {
        count_braces(diag, s, p, end);
        return;
    }
    lp = p;
    if (!state_ref_node(diag, s, arrow_pos, &lp, 1, &left_idx)) return;
    /* Find right token boundary (stops at space/colon) to locate label colon. */
    rp = arrow_pos + 3;
    fc_skip_hspace(s, end, &rp);
    rt = rp;
    if (rt <= end && end - rt >= 3 && memcmp(s + rt, "[*]", 3) == 0) {
        rt += 3;
    } else {
        while (rt < end && s[rt] != ' ' && s[rt] != '\t' && s[rt] != ':' &&
               s[rt] != '{' && s[rt] != '}' && s[rt] != ';' && s[rt] != '-') {
            rt++;
        }
    }
    colon_pos = rt;
    fc_skip_hspace(s, end, &colon_pos);
    lal = lbl = end;
    if (colon_pos < end && s[colon_pos] == ':') {
        right_limit = colon_pos;
        lal = colon_pos + 1;
        lbl = end;
        trim_unquote(s, &lal, &lbl);
    } else {
        right_limit = rt;
    }
    if (right_limit > end) right_limit = end;
    rp = arrow_pos + 3;
    if (!state_ref_node(diag, s, right_limit, &rp, 0, &right_idx)) return;
    if (left_idx >= 0 && right_idx >= 0) {
        (void)add_edge(diag, left_idx, right_idx, s + lal, lbl - lal);
    }
}

static int next_gantt_seg(const char *s, size_t end, size_t *cursor, size_t *a, size_t *b) {
    size_t p, q;
    if (!s || !cursor || !a || !b || *cursor >= end) return 0;
    p = *cursor;
    q = p;
    while (q < end && s[q] != ',') q++;
    *a = p;
    *b = q;
    trim_span(s, a, b);
    *cursor = (q < end) ? q + 1 : end;
    return 1;
}

static int gantt_is_tag(const char *s, size_t a, size_t b) {
    size_t n;
    if (!s || b <= a) return 0;
    n = b - a;
    return span_eq_ci(s + a, n, "crit") || span_eq_ci(s + a, n, "active") ||
           span_eq_ci(s + a, n, "done") || span_eq_ci(s + a, n, "milestone");
}

static void parse_gantt_line(yamd_diag *diag, const char *s, size_t len) {
    size_t p = 0, end = len, q, la, lb, body_a, body_b, cursor, sa, sb, ap, da, db;
    size_t task_a = 0, task_b = 0;
    int have_id = 0, cur_idx = -1, dep_idx, seq, made_id = 0;
    char idbuf[32];
    if (diag_line_skippable(s, len)) return;
    trim_span(s, &p, &end);
    if (p >= end) return;
    q = p;
    if (kw_at(s, end, &q, "gantt")) return;
    q = p;
    if (kw_at(s, end, &q, "title")) {
        diag_set_title_span(diag, s, q, end);
        return;
    }
    q = p;
    if (kw_at(s, end, &q, "dateformat")) return;
    q = p;
    if (kw_at(s, end, &q, "section")) return;
    q = p;
    while (q < end && s[q] != ':') q++;
    if (q >= end) return;
    la = p;
    lb = q;
    trim_unquote(s, &la, &lb);
    if (lb <= la) return;
    body_a = q + 1;
    body_b = end;
    {
        size_t ck;
        for (ck = body_a; ck + 1 < body_b; ck++) {
            if (s[ck] == '%' && s[ck + 1] == '%') {
                body_b = ck;
                break;
            }
        }
    }
    /* Pass 1: first non-after, non-tag, non-date/duration segment is task id. */
    cursor = body_a;
    while (next_gantt_seg(s, body_b, &cursor, &sa, &sb)) {
        if (sa >= sb) continue;
        ap = sa;
        if (kw_at(s, sb, &ap, "after")) continue;
        if (gantt_is_tag(s, sa, sb)) continue;
        if (s[sa] >= '0' && s[sa] <= '9') continue;
        if (!have_id) {
            task_a = sa;
            task_b = sb;
            have_id = 1;
        }
    }
    if (have_id) {
        cur_idx = add_node(diag, s + task_a, task_b - task_a, s + la, lb - la);
    } else {
        for (seq = diag->node_count; seq < 2147483647; seq++) {
            snprintf(idbuf, sizeof idbuf, "task%d", seq);
            if (find_node(diag, idbuf, strlen(idbuf)) < 0) {
                made_id = 1;
                break;
            }
        }
        if (!made_id) return;
        cur_idx = add_node(diag, idbuf, strlen(idbuf), s + la, lb - la);
    }
    if (cur_idx < 0 || cur_idx >= diag->node_count) return;
    /* Pass 2: `after <id>` edges point from prerequisite task to current task. */
    cursor = body_a;
    while (next_gantt_seg(s, body_b, &cursor, &sa, &sb)) {
        if (sa >= sb) continue;
        ap = sa;
        if (!kw_at(s, sb, &ap, "after")) continue;
        fc_skip_hspace(s, sb, &ap);
        da = ap;
        db = sb;
        trim_span(s, &da, &db);
        if (da >= db) continue;
        dep_idx = find_node(diag, s + da, db - da);
        if (dep_idx >= 0 && dep_idx < diag->node_count && dep_idx != cur_idx) {
            (void)add_edge(diag, dep_idx, cur_idx, "", 0);
        }
    }
}

static int er_conn_char(char c) {
    return c == '|' || c == 'o' || c == '{' || c == '}' || c == '<' ||
           c == '>' || c == '-' || c == '.';
}

static void parse_er_line(yamd_diag *diag, const char *s, size_t len) {
    size_t p = 0, end = len, q, k, conn_mid = 0, ca, lb, tok_a, cb, ra, r, lal, lbl;
    int found = 0, left_idx, right_idx;
    if (diag_line_skippable(s, len)) return;
    trim_span(s, &p, &end);
    if (p >= end) return;
    if (diag->body_depth > 0) {
        count_braces(diag, s, p, end);
        return;
    }
    q = p;
    if (kw_at(s, end, &q, "erdiagram")) return;
    q = p;
    if (kw_at(s, end, &q, "direction")) return;
    for (k = p; k + 1 < end; k++) {
        if (s[k] == ':') break;
        if ((s[k] == '-' && s[k + 1] == '-') || (s[k] == '.' && s[k + 1] == '.')) {
            conn_mid = k;
            found = 1;
            break;
        }
    }
    if (found) {
        ca = conn_mid;
        while (ca > p && er_conn_char(s[ca - 1])) ca--;
        {
            size_t lt = ca;
            while (lt > p && (s[lt - 1] == ' ' || s[lt - 1] == '\t')) lt--;
            lb = lt;
            tok_a = lb;
            while (tok_a > p && s[tok_a - 1] != ' ' && s[tok_a - 1] != '\t') tok_a--;
        }
        if (lb <= tok_a) return;
        cb = conn_mid;
        while (cb < end && er_conn_char(s[cb])) cb++;
        r = cb;
        fc_skip_hspace(s, end, &r);
        ra = r;
        while (r < end && s[r] != ' ' && s[r] != '\t' && s[r] != ':' &&
               s[r] != '{' && s[r] != '}' && s[r] != ';') {
            r++;
        }
        if (r == ra) return;
        lal = lbl = r;
        q = r;
        fc_skip_hspace(s, end, &q);
        if (q < end && s[q] == ':') {
            lal = q + 1;
            lbl = end;
            trim_unquote(s, &lal, &lbl);
        }
        left_idx = add_node(diag, s + tok_a, lb - tok_a, s + tok_a, lb - tok_a);
        right_idx = add_node(diag, s + ra, r - ra, s + ra, r - ra);
        if (left_idx >= 0 && right_idx >= 0) {
            (void)add_edge(diag, left_idx, right_idx, s + lal, lbl - lal);
        }
        return;
    }
    /* Entity block `NAME { ... }` or bare entity declaration `NAME`. */
    q = p;
    while (q < end && s[q] != ' ' && s[q] != '\t' && s[q] != '{' &&
           s[q] != '}' && s[q] != ';' && s[q] != ':') {
        q++;
    }
    if (q == p) return;
    ra = q;
    fc_skip_hspace(s, end, &ra);
    if (ra < end && s[ra] == '{') {
        (void)add_node(diag, s + p, q - p, s + p, q - p);
        count_braces(diag, s, q, end);
    } else if (ra == end) {
        (void)add_node(diag, s + p, q - p, s + p, q - p);
    }
}

static void parse_sub_line(yamd_diag *diag, const char *s, size_t len) {
    switch (diag->sub_kind) {
    case YAMD_DIAG_SUB_PIE: parse_pie_line(diag, s, len); break;
    case YAMD_DIAG_SUB_CLASS: parse_class_line(diag, s, len); break;
    case YAMD_DIAG_SUB_STATE: parse_state_line(diag, s, len); break;
    case YAMD_DIAG_SUB_GANTT: parse_gantt_line(diag, s, len); break;
    case YAMD_DIAG_SUB_ER: parse_er_line(diag, s, len); break;
    default: break;
    }
}

yamd_diag *yamd_diag_parse(const char *source, size_t len, int hint) {
    yamd_diag *diag;
    size_t i = 0;
    int first = 1;
    int flowchart_js = 0, k;
    yamd_diag_subtype sub_kind;
    if (!source && len > 0) return NULL;
    if (!source) source = "";
    sub_kind = (hint == 0 || hint == 2) ? detect_sub_kind(source, len) : YAMD_DIAG_SUB_NONE;
    diag = (yamd_diag *)calloc(1, sizeof *diag);
    if (!diag) return NULL;
    if (sub_kind != YAMD_DIAG_SUB_NONE) {
        diag->kind = kind_for_sub_kind(sub_kind);
        diag->sub_kind = sub_kind;
        diag->flowchart_js = 0;
        while (i < len) {
            size_t start = i;
            size_t end;
            while (i < len && source[i] != '\n' && source[i] != '\r') i++;
            end = i;
            if (i < len) {
                if (source[i] == '\r' && i + 1 < len && source[i + 1] == '\n') i += 2;
                else i++;
            }
            parse_sub_line(diag, source + start, end - start);
        }
        for (k = 0; k < diag->node_count; k++) {
            if (diag->nodes[k].layer < 0) diag->nodes[k].layer = k / 3;
        }
        return diag;
    }
    diag->kind = hint == 2 ? YAMD_DIAG_SEQUENCE : YAMD_DIAG_FLOW;
    if (hint != 2) flowchart_js = source_has_flowchart_def(source, len);
    diag->flowchart_js = flowchart_js;
    while (i < len) {
        size_t start = i;
        size_t end;
        while (i < len && source[i] != '\n' && source[i] != '\r') i++;
        end = i;
        if (i < len) {
            if (source[i] == '\r' && i + 1 < len && source[i + 1] == '\n') i += 2;
            else i++;
        }
        if (flowchart_js) {
            if (!parse_flowchart_def_line(diag, source + start, end - start)) {
                parse_flowchart_conn_line(diag, source + start, end - start);
            }
            continue;
        }
        if (first && end > start) {
            size_t p = start;
            trim_span(source, &p, &end);
            if (hint == 0) {
                if (ci_prefix(source + p, end - p, "sequencediagram")) diag->kind = YAMD_DIAG_SEQUENCE;
                else diag->kind = YAMD_DIAG_FLOW;
            }
            if (diag->kind == YAMD_DIAG_FLOW &&
                (mem_contains(source + p, end - p, "LR") || mem_contains(source + p, end - p, "RL"))) {
                diag->left_to_right = 1;
            }
            first = 0;
        }
        if (diag->kind == YAMD_DIAG_SEQUENCE) parse_sequence_line(diag, source + start, end - start);
        else parse_flow_line(diag, source + start, end - start);
    }
    if (diag->kind == YAMD_DIAG_FLOW) {
        if (diag->enhanced_flow) compute_layers_flow_compact(diag);
        else compute_layers(diag);
    }
    if (diag->kind == YAMD_DIAG_SEQUENCE && diag->active_top) {
        int ai;
        for (ai = 0; ai < diag->actor_count && ai < diag->active_cap; ai++) {
            while (pop_activation(diag, ai, diag->message_count)) {
            }
        }
    }
    return diag;
}

void yamd_diag_free(yamd_diag *diag) {
    int i;
    if (!diag) return;
    for (i = 0; i < diag->node_count; i++) {
        free(diag->nodes[i].id);
        free(diag->nodes[i].label);
    }
    for (i = 0; i < diag->edge_count; i++) free(diag->edges[i].label);
    for (i = 0; i < diag->actor_count; i++) {
        free(diag->actors[i].id);
        free(diag->actors[i].label);
    }
    for (i = 0; i < diag->message_count; i++) free(diag->messages[i].text);
    free(diag->activations);
    for (i = 0; i < diag->sub_count; i++) {
        free(diag->subgraphs[i].id);
        free(diag->subgraphs[i].label);
    }
    free(diag->subgraphs);
    free(diag->open_subs);
    if (diag->active_top) {
        int ai;
        for (ai = 0; ai < diag->active_cap; ai++) {
            diag_active *node = diag->active_top[ai];
            while (node) {
                diag_active *prev = node->prev;
                free(node);
                node = prev;
            }
        }
        free(diag->active_top);
    }
    free(diag->nodes);
    free(diag->edges);
    free(diag->actors);
    free(diag->messages);
    free(diag->title);
    free(diag);
}

yamd_diag_kind yamd_diag_get_kind(const yamd_diag *diag) {
    return diag ? diag->kind : YAMD_DIAG_FLOW;
}

yamd_diag_kind yamd_diag_hint(const yamd_diag *diag) {
    return yamd_diag_get_kind(diag);
}

yamd_diag_subtype yamd_diag_sub_kind(const yamd_diag *diag) {
    return diag ? diag->sub_kind : YAMD_DIAG_SUB_NONE;
}

const char *yamd_diag_title(const yamd_diag *diag) {
    return diag ? diag->title : NULL;
}

double yamd_diag_node_value_at(const yamd_diag *diag, int idx) {
    if (!diag || idx < 0 || idx >= diag->node_count) return 0.0;
    return diag->nodes[idx].value;
}

int yamd_diag_is_flowchart_js(const yamd_diag *diag) {
    return diag ? diag->flowchart_js : 0;
}

int yamd_diag_node_count(const yamd_diag *diag) {
    return diag ? diag->node_count : 0;
}

int yamd_diag_edge_count(const yamd_diag *diag) {
    return diag ? diag->edge_count : 0;
}

int yamd_diag_node_at(const yamd_diag *diag, int idx, const char **id, const char **label) {
    if (!diag || idx < 0 || idx >= diag->node_count) return 0;
    if (id) *id = diag->nodes[idx].id;
    if (label) *label = diag->nodes[idx].label;
    return 1;
}

int yamd_diag_node_shape_at(const yamd_diag *diag, int idx) {
    if (!diag || idx < 0 || idx >= diag->node_count) return -1;
    return diag->nodes[idx].shape;
}

int yamd_diag_edge_at(const yamd_diag *diag, int idx, int *src, int *dst) {
    if (!diag || idx < 0 || idx >= diag->edge_count) return 0;
    if (src) *src = diag->edges[idx].from;
    if (dst) *dst = diag->edges[idx].to;
    return 1;
}

const char *yamd_diag_edge_label_at(const yamd_diag *diag, int idx) {
    if (!diag || idx < 0 || idx >= diag->edge_count) return NULL;
    return diag->edges[idx].label;
}

static int buf_append(diag_buf *buf, const char *text) {
    size_t n = strlen(text);
    if (buf->len + n + 1 > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 256;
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

static int buf_printf(diag_buf *buf, const char *fmt, ...) {
    char line[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    return buf_append(buf, line);
}

static const char *edge_src_id(const yamd_diag *diag, const diag_edge *e) {
    if (e->from_group >= 0 && e->from_group < diag->sub_count)
        return diag->subgraphs[e->from_group].id;
    if (e->from >= 0 && e->from < diag->node_count) return diag->nodes[e->from].id;
    return "";
}

static const char *edge_dst_id(const yamd_diag *diag, const diag_edge *e) {
    if (e->to_group >= 0 && e->to_group < diag->sub_count)
        return diag->subgraphs[e->to_group].id;
    if (e->to >= 0 && e->to < diag->node_count) return diag->nodes[e->to].id;
    return "";
}

/* Appends label text with backslashes/quotes/newlines escaped so dump records
 * stay one per line even when a label contains `<br/>`. */
static void buf_append_quoted(diag_buf *buf, const char *text) {
    const char *p;
    buf_append(buf, "\"");
    for (p = text ? text : ""; *p; p++) {
        char one[2];
        one[1] = '\0';
        if (*p == '\n') buf_append(buf, "\\n");
        else if (*p == '\r') continue;
        else if (*p == '"' || *p == '\\') {
            one[0] = '\\';
            buf_append(buf, one);
            one[0] = *p;
            buf_append(buf, one);
        } else {
            one[0] = *p;
            buf_append(buf, one);
        }
    }
    buf_append(buf, "\"");
}

static const char *diag_shape_name(int shape) {
    switch (shape) {
    case YAMD_DIAG_SHAPE_ROUND: return "round";
    case YAMD_DIAG_SHAPE_DIAMOND: return "diamond";
    case YAMD_DIAG_SHAPE_PARALLELOGRAM: return "parallelogram";
    case YAMD_DIAG_SHAPE_SUBROUTINE: return "subroutine";
    case YAMD_DIAG_SHAPE_PARALLEL: return "parallel";
    case YAMD_DIAG_SHAPE_CYLINDER: return "cylinder";
    default: return "rect";
    }
}

static const char *diag_sub_name(yamd_diag_subtype sub_kind) {
    switch (sub_kind) {
    case YAMD_DIAG_SUB_PIE: return "pie";
    case YAMD_DIAG_SUB_CLASS: return "class";
    case YAMD_DIAG_SUB_STATE: return "state";
    case YAMD_DIAG_SUB_GANTT: return "gantt";
    case YAMD_DIAG_SUB_ER: return "er";
    default: return "none";
    }
}

char *yamd_diag_dump(const yamd_diag *diag) {
    diag_buf buf;
    int i;
    memset(&buf, 0, sizeof buf);
    if (!diag) return NULL;
    if (diag->sub_kind != YAMD_DIAG_SUB_NONE) {
        buf_printf(&buf, "diagram=%s\n", diag_sub_name(diag->sub_kind));
        if (diag->title && diag->title[0]) {
            buf_printf(&buf, "title \"%s\"\n", diag->title);
        }
        for (i = 0; i < diag->node_count; i++) {
            if (diag->sub_kind == YAMD_DIAG_SUB_PIE) {
                buf_printf(&buf, "node %s \"%s\" layer=%d value=%.15g\n",
                           diag->nodes[i].id, diag->nodes[i].label,
                           diag->nodes[i].layer, diag->nodes[i].value);
            } else {
                buf_printf(&buf, "node %s \"%s\" layer=%d\n", diag->nodes[i].id,
                           diag->nodes[i].label, diag->nodes[i].layer);
            }
        }
        for (i = 0; i < diag->edge_count; i++) {
            int from = diag->edges[i].from;
            int to = diag->edges[i].to;
            if (from < 0 || from >= diag->node_count || to < 0 || to >= diag->node_count) continue;
            buf_printf(&buf, "edge %s->%s", diag->nodes[from].id, diag->nodes[to].id);
            if (diag->edges[i].label && diag->edges[i].label[0]) {
                buf_printf(&buf, " \"%s\"", diag->edges[i].label);
            }
            buf_append(&buf, "\n");
        }
        return buf.data;
    }
    buf_printf(&buf, diag->kind == YAMD_DIAG_SEQUENCE ? "sequence\n" : "flow %s\n",
               diag->left_to_right ? "LR" : "TD");
    for (i = 0; i < diag->node_count; i++) {
        if (diag->flowchart_js) {
            buf_printf(&buf, "node %s \"%s\" layer=%d shape=%s\n", diag->nodes[i].id,
                       diag->nodes[i].label, diag->nodes[i].layer,
                       diag_shape_name(diag->nodes[i].shape));
        } else {
            buf_printf(&buf, "node %s ", diag->nodes[i].id);
            buf_append_quoted(&buf, diag->nodes[i].label);
            buf_printf(&buf, " layer=%d\n", diag->nodes[i].layer);
        }
    }
    for (i = 0; i < diag->edge_count; i++) {
        const diag_edge *e = &diag->edges[i];
        if (!edge_src_id(diag, e)[0] || !edge_dst_id(diag, e)[0]) continue;
        buf_printf(&buf, "edge %s->%s", edge_src_id(diag, e), edge_dst_id(diag, e));
        if (e->label && e->label[0]) {
            buf_append(&buf, " ");
            buf_append_quoted(&buf, e->label);
        }
        buf_append(&buf, "\n");
    }
    for (i = 0; i < diag->actor_count; i++) {
        buf_printf(&buf, "actor %s \"%s\"\n", diag->actors[i].id, diag->actors[i].label);
    }
    for (i = 0; i < diag->message_count; i++) {
        buf_printf(&buf, "message %s->%s \"%s\"", diag->actors[diag->messages[i].from].id,
                   diag->actors[diag->messages[i].to].id, diag->messages[i].text);
        if (diag->messages[i].number > 0)
            buf_printf(&buf, " number=%d", diag->messages[i].number);
        buf_append(&buf, "\n");
    }
    for (i = 0; i < diag->activation_count; i++) {
        buf_printf(&buf, "activation %s %d %d %d\n",
                   diag->actors[diag->activations[i].actor].id,
                   diag->activations[i].start, diag->activations[i].end,
                   diag->activations[i].level);
    }
    return buf.data;
}

static yamd_box *diagram_box(yamd_box_type type, const char *text, double w, double h) {
    yamd_box *box = yamd_box_new(type);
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
    box->w = w;
    box->h = h;
    box->baseline = h * 0.75;
    box->size = 14.0;
    return box;
}

static void diagram_set_alt(yamd_box *box, const char *text) {
    size_t len;
    if (!box || !text) return;
    len = strlen(text);
    free(box->alt);
    box->alt = (char *)malloc(len + 1);
    if (!box->alt) return;
    memcpy(box->alt, text, len + 1);
}

/* Longest-path layering, relaxed edge by edge. The pass count is capped at the
 * node count so a cycle (`A-->B`, `B-->A`) terminates: it layers one node per
 * pass and the diagram ends up as tall as it has nodes, which is ugly but
 * bounded and stable. A real cycle report belongs to the syntax diagnostics,
 * not here. */
static void compute_layers(yamd_diag *diag) {
    int i, changed, pass;
    for (i = 0; i < diag->node_count; i++) diag->nodes[i].layer = 0;
    for (pass = 0; pass < diag->node_count; pass++) {
        changed = 0;
        for (i = 0; i < diag->edge_count; i++) {
            int from = diag->edges[i].from;
            int to = diag->edges[i].to;
            if (diag->nodes[to].layer < diag->nodes[from].layer + 1) {
                diag->nodes[to].layer = diag->nodes[from].layer + 1;
                changed = 1;
            }
        }
        if (!changed) break;
    }
}

/* ---- Cycle-safe compact layering and subgraph-aware enhanced flow layout --- */

typedef struct compact_dfs_ctx {
    yamd_diag *diag;
    const int *edges;
    int edge_count;
    unsigned char *in_set;
    unsigned char *state; /* 0 white, 1 on DFS stack, 2 finished */
    int *dag_from;
    int *dag_to;
    int dag_count;
} compact_dfs_ctx;

static void compact_dfs_visit(compact_dfs_ctx *ctx, int u) {
    int k;
    ctx->state[u] = 1;
    for (k = 0; k < ctx->edge_count; k++) {
        const diag_edge *e = &ctx->diag->edges[ctx->edges[k]];
        int v = e->to;
        if (e->from != u || e->from_group >= 0 || e->to_group >= 0 || v == u) continue;
        if (!ctx->in_set[v]) continue;
        if (ctx->state[v] == 1) continue; /* back edge: excluded from layer DAG */
        ctx->dag_from[ctx->dag_count] = u;
        ctx->dag_to[ctx->dag_count] = v;
        ctx->dag_count++;
        if (ctx->state[v] == 0) compact_dfs_visit(ctx, v);
    }
    ctx->state[u] = 2;
}

/* Longest-path layering on a cycle-broken edge subset: back edges (relative to
 * a deterministic DFS from the member nodes in declaration order) are left out
 * of the layer constraints so cycles never inflate layers by O(node_count)
 * passes. Writes 0-based layers into `layer_out[global_node_idx]` for members. */
static void compute_compact_layers(yamd_diag *diag, const int *members, int m,
                                   const int *edges, int edge_count, int *layer_out) {
    unsigned char *in_set = NULL, *state = NULL;
    int *dag_from = NULL, *dag_to = NULL, *indeg = NULL, *topo = NULL;
    int i, k, dag_count = 0, topo_count = 0;
    compact_dfs_ctx ctx;

    for (i = 0; i < m; i++) layer_out[members[i]] = 0;
    if (m <= 0) return;
    in_set = (unsigned char *)calloc((size_t)diag->node_count, 1);
    state = (unsigned char *)calloc((size_t)diag->node_count, 1);
    dag_from = (int *)calloc((size_t)edge_count ? (size_t)edge_count : 1u, sizeof(int));
    dag_to = (int *)calloc((size_t)edge_count ? (size_t)edge_count : 1u, sizeof(int));
    indeg = (int *)calloc((size_t)diag->node_count, sizeof(int));
    topo = (int *)calloc((size_t)m, sizeof(int));
    if (!in_set || !state || !dag_from || !dag_to || !indeg || !topo) goto done;

    for (i = 0; i < m; i++) in_set[members[i]] = 1;
    memset(&ctx, 0, sizeof ctx);
    ctx.diag = diag;
    ctx.edges = edges;
    ctx.edge_count = edge_count;
    ctx.in_set = in_set;
    ctx.state = state;
    ctx.dag_from = dag_from;
    ctx.dag_to = dag_to;
    for (i = 0; i < m; i++) {
        if (ctx.state[members[i]] == 0) compact_dfs_visit(&ctx, members[i]);
    }
    dag_count = ctx.dag_count;

    for (k = 0; k < dag_count; k++) indeg[dag_to[k]]++;
    memset(state, 0, (size_t)diag->node_count * sizeof(unsigned char));
    for (i = 0; i < m; i++) {
        int u = -1;
        for (k = 0; k < m; k++) {
            int cand = members[k];
            if (!state[cand] && indeg[cand] == 0) {
                u = cand;
                break;
            }
        }
        if (u < 0) break;
        state[u] = 1;
        topo[topo_count++] = u;
        for (k = 0; k < dag_count; k++) {
            if (dag_from[k] == u) indeg[dag_to[k]]--;
        }
    }
    for (i = 0; i < m; i++) {
        if (!state[members[i]]) topo[topo_count++] = members[i];
    }
    for (i = 0; i < topo_count; i++) {
        int u = topo[i];
        for (k = 0; k < dag_count; k++) {
            int v = dag_to[k];
            if (dag_from[k] == u && layer_out[v] < layer_out[u] + 1)
                layer_out[v] = layer_out[u] + 1;
        }
    }

done:
    free(in_set);
    free(state);
    free(dag_from);
    free(dag_to);
    free(indeg);
    free(topo);
}

static void compute_layers_flow_compact(yamd_diag *diag) {
    int *members = NULL, *edges = NULL, *layers = NULL;
    int m = 0, ec = 0, i;
    if (!diag || diag->node_count <= 0) return;
    members = (int *)malloc((size_t)diag->node_count * sizeof(int));
    edges = (int *)malloc((size_t)(diag->edge_count ? diag->edge_count : 1) * sizeof(int));
    layers = (int *)calloc((size_t)diag->node_count, sizeof(int));
    if (!members || !edges || !layers) {
        free(members);
        free(edges);
        free(layers);
        return;
    }
    for (i = 0; i < diag->node_count; i++) members[m++] = i;
    for (i = 0; i < diag->edge_count; i++) {
        if (diag->edges[i].from_group < 0 && diag->edges[i].to_group < 0 &&
            diag->edges[i].from >= 0 && diag->edges[i].to >= 0)
            edges[ec++] = i;
    }
    compute_compact_layers(diag, members, m, edges, ec, layers);
    for (i = 0; i < diag->node_count; i++) diag->nodes[i].layer = layers[i];
    free(members);
    free(edges);
    free(layers);
}

static int root_subgraph(const yamd_diag *diag, int s) {
    int guard = 0;
    while (s >= 0 && s < diag->sub_count && diag->subgraphs[s].parent >= 0 &&
           guard++ < diag->sub_count + 1) {
        s = diag->subgraphs[s].parent;
    }
    return s >= 0 && s < diag->sub_count ? s : -1;
}

static int sub_is_descendant_of(const yamd_diag *diag, int sub, int anc) {
    int guard = 0;
    while (sub >= 0 && sub < diag->sub_count && guard++ < diag->sub_count + 1) {
        if (sub == anc) return 1;
        sub = diag->subgraphs[sub].parent;
    }
    return 0;
}

static double label_span_width_pt(const char *s, size_t a, size_t b, double size) {
    size_t i = a;
    double w = 0.0;
    double scale = size / 16.0;
    while (i < b) {
        unsigned char c = (unsigned char)s[i];
        size_t step = 1;
        if (c >= 0xF0) step = 4;
        else if (c >= 0xE0) step = 3;
        else if (c >= 0xC0) step = 2;
        if (i + step > b) step = 1;
        if (c == ' ') w += 4.5 * scale;
        else if (c < 0x80) w += 8.0 * scale;
        else w += 16.0 * scale;
        i += step;
    }
    return w;
}

static void label_metrics(const char *text, double size, double *max_w, int *lines) {
    const char *p = text ? text : "";
    size_t start = 0, len = strlen(p), i;
    double mw = 0.0;
    int n = 0;
    for (i = 0; i <= len; i++) {
        if (i == len || p[i] == '\n') {
            size_t end = i;
            double w;
            if (end > start && p[end - 1] == '\r') end--;
            w = label_span_width_pt(p, start, end, size);
            if (w > mw) mw = w;
            n++;
            start = i + 1;
        }
    }
    *max_w = mw;
    *lines = n > 0 ? n : 1;
}

typedef struct flow_band {
    int sub_idx; /* -1 for the loose-nodes pseudo band */
    int *nodes;
    int count;
    double x, y, w, h;
} flow_band;

void yamd_diag_flow_palette_for(const yamd_theme *theme, yamd_diag_flow_palette *out) {
    yamd_rgba bg;
    if (!out) return;
    if (theme) {
        bg = yamd_theme_color(theme, YAMD_THEME_BACKGROUND);
    } else {
        yamd_rgba w = {255, 255, 255, 255};
        bg = w;
    }
    if ((int)bg.r * 299 + (int)bg.g * 587 + (int)bg.b * 114 >= 128000) {
        out->node_fill.r = 236; out->node_fill.g = 236; out->node_fill.b = 255; out->node_fill.a = 255;
        out->node_stroke.r = 147; out->node_stroke.g = 112; out->node_stroke.b = 219; out->node_stroke.a = 255;
        out->group_fill.r = 255; out->group_fill.g = 255; out->group_fill.b = 222; out->group_fill.a = 255;
        out->group_stroke.r = 172; out->group_stroke.g = 172; out->group_stroke.b = 96; out->group_stroke.a = 255;
        out->edge.r = 72; out->edge.g = 72; out->edge.b = 84; out->edge.a = 255;
        out->label_fill.r = 232; out->label_fill.g = 232; out->label_fill.b = 232; out->label_fill.a = 255;
    } else {
        out->node_fill.r = 44; out->node_fill.g = 48; out->node_fill.b = 68; out->node_fill.a = 255;
        out->node_stroke.r = 132; out->node_stroke.g = 138; out->node_stroke.b = 206; out->node_stroke.a = 255;
        out->group_fill.r = 48; out->group_fill.g = 48; out->group_fill.b = 38; out->group_fill.a = 255;
        out->group_stroke.r = 132; out->group_stroke.g = 132; out->group_stroke.b = 88; out->group_stroke.a = 255;
        out->edge.r = 188; out->edge.g = 192; out->edge.b = 206; out->edge.a = 255;
        out->label_fill.r = 56; out->label_fill.g = 60; out->label_fill.b = 76; out->label_fill.a = 255;
    }
}

static int enhanced_utf8_len(const char *p, size_t avail) {
    unsigned char c = (unsigned char)p[0];
    int nb, k;
    if (c == 0) return 0;
    if (c < 0x80) return 1;
    if (c >= 0xC2 && c <= 0xDF) nb = 2;
    else if (c >= 0xE0 && c <= 0xEF) nb = 3;
    else if (c >= 0xF0 && c <= 0xF4) nb = 4;
    else return 1; /* stray continuation or invalid lead byte */
    if ((size_t)nb > avail) return 1;
    for (k = 1; k < nb; k++) {
        unsigned char ck = (unsigned char)p[k];
        if (ck < 0x80 || ck > 0xBF) return 1;
    }
    return nb;
}

static double enhanced_cp_adv(const char *cp, int bytes) {
    char tmp[8];
    double mw = 0.0;
    int ln = 1;
    if (bytes < 1 || bytes > 4) return 8.0;
    memcpy(tmp, cp, (size_t)bytes);
    tmp[bytes] = '\0';
    label_metrics(tmp, 14.0, &mw, &ln);
    return mw > 1.0 ? mw : 7.5;
}

static void wrap_enhanced_label(const char *src, double max_w, char *dst, size_t cap) {
    size_t out = 0;
    const char *p = src;
    while (*p && out + 8 < cap) {
        double line_w = 0.0;
        const char *seg_start = p;
        size_t seg_chars = 0;
        /* Measure full current source line to decide if wrapping is needed. */
        double full_w = 0.0;
        const char *q = p;
        while (*q && *q != '\n') {
            int nb = enhanced_utf8_len(q, strlen(q));
            if (nb <= 0) break;
            full_w += enhanced_cp_adv(q, nb);
            q += nb;
        }
        if (full_w <= max_w) {
            while (p < q && out + 2 < cap) dst[out++] = *p++;
            if (*p == '\n' && out + 2 < cap) dst[out++] = *p++;
            continue;
        }
        /* Wrap long line at spaces / slash / punctuation when convenient. */
        while (*p && *p != '\n' && out + 8 < cap) {
            const char *line_begin = p;
            double cur_w = 0.0;
            size_t chars_now = 0;
            double last_break_w = -1.0;
            const char *last_break_ptr = NULL;
            while (*p && *p != '\n') {
                unsigned char c = (unsigned char)*p;
                int nb = enhanced_utf8_len(p, strlen(p));
                double adv;
                if (nb <= 0) break;
                adv = enhanced_cp_adv(p, nb);
                if (cur_w + adv > max_w && chars_now > 0) break;
                cur_w += adv;
                p += nb;
                chars_now++;
                if (*p == ' ' || (*p && *(p - 1) == '/')) {
                    last_break_w = cur_w;
                    last_break_ptr = p;
                } else if (c == ' ' || (nb >= 3 && c == 0xEF)) {
                    /* CJK fullwidth punctuation allowed break after */
                    last_break_w = cur_w;
                    last_break_ptr = p;
                }
            }
            /* Prefer break near last space/slash if remaining line still long and break is past 55% width. */
            if (*p && *p != '\n' && last_break_ptr && last_break_w > max_w * 0.5 &&
                (last_break_ptr - line_begin) > 2) {
                p = (char *)last_break_ptr;
                while (*p == ' ') p++;
            } else if (*p && *p != '\n') {
                /* Avoid breaking inside an ASCII word/identifier: backtrack to its start. */
                const char *tok_start = p;
                while (tok_start > line_begin) {
                    unsigned char pc = (unsigned char)tok_start[-1];
                    if (!((pc >= 'A' && pc <= 'Z') || (pc >= 'a' && pc <= 'z') ||
                          (pc >= '0' && pc <= '9') || pc == '_' || pc == '.')) break;
                    tok_start--;
                }
                if (tok_start > line_begin && (p - tok_start) < 28) {
                    p = tok_start;
                    while (p > line_begin && p[-1] == ' ') p--;
                }
            }
            if (p == line_begin) {
                /* Safety progress */
                int nb = enhanced_utf8_len(p, strlen(p));
                p += nb > 0 ? nb : 1;
                cur_w = 1.0;
            }
            {
                const char *emit_end = p;
                while (emit_end > line_begin && emit_end[-1] == ' ') emit_end--;
                {
                    const char *r = line_begin;
                    while (r < emit_end && out + 1 < cap) dst[out++] = *r++;
                }
            }
            if (*p == '\n') {
                p++;
                if (out + 1 < cap) dst[out++] = '\n';
            } else if (*p) {
                if (out + 1 < cap) dst[out++] = '\n';
            }
            (void)seg_start; (void)seg_chars; (void)line_w;
        }
        if (*p == '\n') {
            if (out + 1 < cap) dst[out++] = '\n';
            p++;
        }
    }
    dst[out] = '\0';
}

static yamd_box *make_enhanced_node_box(const yamd_diag *diag, int i) {
    char wrapped[1024];
    const char *orig = diag->nodes[i].label[0] ? diag->nodes[i].label : diag->nodes[i].id;
    wrap_enhanced_label(orig, 275.0, wrapped, sizeof(wrapped));
    const char *text = wrapped;
    double mw = 0.0, min_w = 110.0, w, h;
    int lines = 1;
    yamd_box *box;
    int shape = diag->nodes[i].shape;
    label_metrics(text, 14.0, &mw, &lines);
    if (shape == YAMD_DIAG_SHAPE_CYLINDER) min_w = 130.0;
    else if (shape == YAMD_DIAG_SHAPE_ROUND) min_w = 100.0;
    w = mw + 26.0 > min_w ? mw + 26.0 : min_w;
    h = (double)lines * 20.0 + 22.0;
    if (h < 42.0) h = 42.0;
    if (shape == YAMD_DIAG_SHAPE_CYLINDER) h += 8.0;
    if (shape == YAMD_DIAG_SHAPE_DIAMOND) {
        w = mw * 1.42 + 24.0;
        if (w < 168.0) w = 168.0;
        h = (double)lines * 22.0 + 36.0;
        if (h < mw * 0.58 + 26.0) h = mw * 0.58 + 26.0;
    }
    {
        size_t tl = strlen(wrapped);
        while (tl > 0 && wrapped[tl - 1] == '\n') wrapped[--tl] = '\0';
        label_metrics(text, 14.0, &mw, &lines);
    }
    w = mw + 26.0 > min_w ? mw + 26.0 : min_w;
    h = (double)lines * 20.0 + 22.0;
    if (h < 42.0) h = 42.0;
    if (shape == YAMD_DIAG_SHAPE_CYLINDER) h += 8.0;
    if (shape == YAMD_DIAG_SHAPE_DIAMOND) {
        w = mw * 1.42 + 24.0;
        if (w < 168.0) w = 168.0;
        h = (double)lines * 22.0 + 36.0;
        if (h < mw * 0.58 + 26.0) h = mw * 0.58 + 26.0;
    }
    box = diagram_box(YAMD_BOX_DIAGRAM_NODE, text, w, h);
    if (!box) return NULL;
    box->shape = shape;
    box->size = 14.0;
    diagram_set_alt(box, diag->nodes[i].id);
    return box;
}

static yamd_box *enhanced_box_by_alt(yamd_box *canvas, yamd_box_type type,
                                     const char *id) {
    yamd_box *c;
    for (c = canvas ? canvas->first_child : NULL; c; c = c->next) {
        if (c->type != type || !c->alt || !id) continue;
        if (strcmp(c->alt, id) == 0) return c;
    }
    return NULL;
}

/* --- Obstacle-avoiding orthogonal router for enhanced flowcharts --------- */

#define ROUTE_CELL 18.0
#define ROUTE_BEND 28.0

typedef struct route_heap_item {
    double f;
    int state;
} route_heap_item;

typedef struct route_grid {
    int cols, rows;
    unsigned char *blocked;
    double *usage;
    double *g;
    int *parent;
    unsigned char *closed;
    route_heap_item *heap;
    int heap_n, heap_cap;
} route_grid;

typedef struct route_point {
    double x, y;
} route_point;

static double route_hypot(double x, double y) { return sqrt(x * x + y * y); }

static void route_heap_swap(route_heap_item *a, route_heap_item *b) {
    route_heap_item t = *a; *a = *b; *b = t;
}

static int route_heap_push(route_grid *g, double f, int state) {
    int i;
    if (g->heap_n == g->heap_cap) {
        int nc = g->heap_cap ? g->heap_cap * 2 : 1024;
        route_heap_item *nh = (route_heap_item *)realloc(g->heap, (size_t)nc * sizeof(*nh));
        if (!nh) return 0;
        g->heap = nh;
        g->heap_cap = nc;
    }
    i = g->heap_n++;
    g->heap[i].f = f;
    g->heap[i].state = state;
    while (i > 0) {
        int p = (i - 1) / 2;
        if (g->heap[p].f <= g->heap[i].f) break;
        route_heap_swap(&g->heap[p], &g->heap[i]);
        i = p;
    }
    return 1;
}

static int route_heap_pop(route_grid *g, route_heap_item *out) {
    int i = 0;
    if (g->heap_n <= 0) return 0;
    *out = g->heap[0];
    g->heap_n--;
    if (g->heap_n > 0) {
        g->heap[0] = g->heap[g->heap_n];
        for (;;) {
            int l = i * 2 + 1, r = l + 1, m = i;
            if (l < g->heap_n && g->heap[l].f < g->heap[m].f) m = l;
            if (r < g->heap_n && g->heap[r].f < g->heap[m].f) m = r;
            if (m == i) break;
            route_heap_swap(&g->heap[m], &g->heap[i]);
            i = m;
        }
    }
    return 1;
}

static void route_grid_mark_rect(route_grid *g, double x0, double y0, double x1, double y1) {
    int cx0 = (int)floor(x0 / ROUTE_CELL), cx1 = (int)floor(x1 / ROUTE_CELL);
    int cy0 = (int)floor(y0 / ROUTE_CELL), cy1 = (int)floor(y1 / ROUTE_CELL);
    int x, y;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 >= g->cols) cx1 = g->cols - 1;
    if (cy1 >= g->rows) cy1 = g->rows - 1;
    for (y = cy0; y <= cy1; y++) {
        for (x = cx0; x <= cx1; x++) g->blocked[y * g->cols + x] = 1;
    }
}

static int route_astar(route_grid *g, int sx, int sy, int sdir, int tx, int ty,
                       route_point *out_pts, int max_pts) {
    static const int dx[4] = {1, 0, -1, 0};
    static const int dy[4] = {0, 1, 0, -1};
    long long total_states = (long long)g->cols * g->rows * 4LL;
    long long start_state = (long long)(sy * g->cols + sx) * 4 + sdir;
    int goal_state = -1, found = 0;
    route_point *tmp = NULL;
    int rev_n = 0, k, out_n = 0, cap, guard = 0, st;

    if (sx < 0 || sy < 0 || tx < 0 || ty < 0 || sx >= g->cols || sy >= g->rows ||
        tx >= g->cols || ty >= g->rows) return 0;
    if (total_states <= 0 || total_states > 20000000LL) return 0;
    memset(g->g, 0, (size_t)total_states * sizeof(double));
    memset(g->closed, 0, (size_t)total_states * sizeof(unsigned char));
    for (k = 0; k < (int)total_states; k++) g->parent[k] = -1;
    g->heap_n = 0;
    g->g[start_state] = 0.0;
    if (!route_heap_push(g, route_hypot((double)(tx - sx), (double)(ty - sy)) * ROUTE_CELL,
                         (int)start_state))
        return 0;

    {
        route_heap_item cur;
        while (route_heap_pop(g, &cur)) {
            long long state_ll = (long long)cur.state;
            int ci, cx, cy, d;
            if (g->closed[state_ll]) continue;
            g->closed[state_ll] = 1;
            if (++guard > (int)(total_states * 4LL)) return 0;
            ci = (int)(state_ll / 4);
            d = (int)(state_ll % 4);
            cx = ci % g->cols;
            cy = ci / g->cols;
            if (cx == tx && cy == ty) { goal_state = cur.state; found = 1; break; }
            for (k = 0; k < 4; k++) {
                int nx, ny, nci;
                long long nst;
                double step, cost, hdx, hdy;
                if (k == (d + 2) % 4) continue;
                nx = cx + dx[k];
                ny = cy + dy[k];
                if (nx < 0 || ny < 0 || nx >= g->cols || ny >= g->rows) continue;
                nci = ny * g->cols + nx;
                if (g->blocked[nci]) continue;
                step = ROUTE_CELL * (k == d ? 1.0 : 1.0 + ROUTE_BEND / ROUTE_CELL) + g->usage[nci];
                cost = g->g[state_ll] + step;
                nst = (long long)nci * 4 + k;
                if (g->closed[nst]) continue;
                if (g->parent[nst] >= 0 && cost >= g->g[nst] - 1e-9) continue;
                g->g[nst] = cost;
                g->parent[nst] = cur.state;
                hdx = (double)(tx - nx); hdy = (double)(ty - ny);
                if (hdx < 0) hdx = -hdx;
                if (hdy < 0) hdy = -hdy;
                if (!route_heap_push(g, cost + (hdx + hdy) * ROUTE_CELL * 1.06, (int)nst))
                    return 0;
            }
        }
    }
    if (!found) return 0;
    cap = (int)(g->cols + g->rows) * 4 + 64;
    tmp = (route_point *)malloc((size_t)cap * sizeof(route_point));
    if (!tmp) return 0;
    st = goal_state;
    guard = 0;
    while (st >= 0 && guard++ < cap * 4 && rev_n < cap) {
        int ci = st / 4;
        tmp[rev_n].x = ((double)(ci % g->cols) + 0.5) * ROUTE_CELL;
        tmp[rev_n].y = ((double)(ci / g->cols) + 0.5) * ROUTE_CELL;
        rev_n++;
        st = g->parent[st];
    }
    for (k = rev_n - 1; k >= 0 && out_n < max_pts; k--) out_pts[out_n++] = tmp[k];
    free(tmp);
    return out_n;
}

static void route_side_vec(int side, double *nx, double *ny, int *dir) {
    if (side == 1) { *nx = 0; *ny = 1; *dir = 1; }
    else if (side == 2) { *nx = -1; *ny = 0; *dir = 2; }
    else if (side == 3) { *nx = 1; *ny = 0; *dir = 0; }
    else { *nx = 0; *ny = -1; *dir = 3; }
}

static route_point route_side_point(const yamd_box *b, int side, double frac) {
    route_point p;
    double x0 = b->x, y0 = b->y, w = b->w, h = b->h;
    if (b->shape == 2 && b->type == YAMD_BOX_DIAGRAM_NODE) {
        double cx = x0 + w * 0.5, cy = y0 + h * 0.5;
        double ox, oy, t;
        if (side == 1) { ox = (frac - 0.5) * 2.0 * (w * 0.5); oy = h; }
        else if (side == 0) { ox = (frac - 0.5) * 2.0 * (w * 0.5); oy = -h; }
        else if (side == 2) { ox = -w; oy = (frac - 0.5) * 2.0 * (h * 0.5); }
        else { ox = w; oy = (frac - 0.5) * 2.0 * (h * 0.5); }
        t = 1.0 / (fabs(ox) / (w * 0.5) + fabs(oy) / (h * 0.5) + 1e-12);
        p.x = cx + ox * t;
        p.y = cy + oy * t;
        return p;
    }
    if (side == 1) { p.x = x0 + w * frac; p.y = y0 + h; }
    else if (side == 0) { p.x = x0 + w * frac; p.y = y0; }
    else if (side == 2) { p.x = x0; p.y = y0 + h * frac; }
    else { p.x = x0 + w; p.y = y0 + h * frac; }
    return p;
}

static int route_seg_clear_of_nodes(route_point a, route_point b, yamd_box **nb, int n,
                                    int skip_a, int skip_b) {
    int i, s;
    for (s = 0; s <= 10; s++) {
        double t = (double)s / 10.0;
        double x = a.x + (b.x - a.x) * t, y = a.y + (b.y - a.y) * t;
        for (i = 0; i < n; i++) {
            if (i == skip_a || i == skip_b || !nb[i]) continue;
            if (x >= nb[i]->x - 8.0 && x <= nb[i]->x + nb[i]->w + 8.0 &&
                y >= nb[i]->y - 8.0 && y <= nb[i]->y + nb[i]->h + 8.0)
                return 0;
        }
    }
    return 1;
}

static int route_poly_clear_of_nodes(const double *rp, int rn, yamd_box **nb, int n,
                                     int skip_a, int skip_b) {
    int i, k;
    for (k = 0; k < rn; k++) {
        double x = rp[k * 2], y = rp[k * 2 + 1];
        for (i = 0; i < n; i++) {
            if (i == skip_a || i == skip_b || !nb[i]) continue;
            if (x > nb[i]->x - 1.5 && x < nb[i]->x + nb[i]->w + 1.5 &&
                y > nb[i]->y - 1.5 && y < nb[i]->y + nb[i]->h + 1.5)
                return 0;
        }
    }
    for (k = 1; k < rn; k++) {
        /* Also sample midpoints of long segments. */
        double x0 = rp[(k - 1) * 2], y0 = rp[(k - 1) * 2 + 1];
        double x1 = rp[k * 2], y1 = rp[k * 2 + 1];
        double mx = (x0 + x1) * 0.5, my = (y0 + y1) * 0.5;
        if (route_hypot(x1 - x0, y1 - y0) > 4.0) {
            for (i = 0; i < n; i++) {
                if (i == skip_a || i == skip_b || !nb[i]) continue;
                if (mx > nb[i]->x - 1.5 && mx < nb[i]->x + nb[i]->w + 1.5 &&
                    my > nb[i]->y - 1.5 && my < nb[i]->y + nb[i]->h + 1.5)
                    return 0;
            }
        }
    }
    return 1;
}

static int route_build_polyline(const route_point *wp_in, int n_in, double **out_route,
                                int *out_count) {
    route_point *wp = NULL;
    double *rp = NULL;
    int cap, i, wn = 0, rn = 0;
    if (n_in < 2) return 0;
    wp = (route_point *)malloc((size_t)(n_in + 4) * sizeof(route_point));
    if (!wp) return 0;
    for (i = 0; i < n_in; i++) {
        if (wn > 0 && route_hypot(wp[wn - 1].x - wp_in[i].x, wp[wn - 1].y - wp_in[i].y) < 0.4)
            continue;
        wp[wn++] = wp_in[i];
    }
    for (i = 1; i < wn - 1;) {
        double ax = wp[i].x - wp[i - 1].x, ay = wp[i].y - wp[i - 1].y;
        double bx = wp[i + 1].x - wp[i].x, by = wp[i + 1].y - wp[i].y;
        if (fabs(ax * by - ay * bx) < 1e-2) {
            int j;
            for (j = i; j < wn - 1; j++) wp[j] = wp[j + 1];
            wn--;
        } else {
            i++;
        }
    }
    if (wn < 2) { free(wp); return 0; }
    cap = (wn * 10 + 32) * 2;
    rp = (double *)malloc((size_t)cap * sizeof(double));
    if (!rp) { free(wp); return 0; }
#define ROUTE_EMIT(px, py) do { \
        if (rn > 0 && fabs(rp[(rn - 1) * 2] - (px)) < 0.05 && \
            fabs(rp[(rn - 1) * 2 + 1] - (py)) < 0.05) break; \
        if (rn * 2 + 2 <= cap) { rp[rn * 2] = (px); rp[rn * 2 + 1] = (py); rn++; } \
    } while (0)

    ROUTE_EMIT(wp[0].x, wp[0].y);
    for (i = 1; i < wn - 1; i++) {
        double ax = wp[i].x - wp[i - 1].x, ay = wp[i].y - wp[i - 1].y;
        double bx = wp[i + 1].x - wp[i].x, by = wp[i + 1].y - wp[i].y;
        double l1 = route_hypot(ax, ay), l2 = route_hypot(bx, by);
        double r = 22.0, minl = l1 < l2 ? l1 : l2;
        int k;
        if (minl < 1.0) { ROUTE_EMIT(wp[i].x, wp[i].y); continue; }
        if (i == 1 && l1 - 11.0 < r) r = l1 - 11.0;
        if (i == wn - 2 && l2 - 15.0 < r) r = l2 - 15.0;
        if (l1 * 0.42 < r) r = l1 * 0.42;
        if (l2 * 0.42 < r) r = l2 * 0.42;
        if (r < 0.8) { ROUTE_EMIT(wp[i].x, wp[i].y); continue; }
        {
            double ux1 = ax / l1, uy1 = ay / l1, ux2 = bx / l2, uy2 = by / l2;
            double sx = wp[i].x - ux1 * r, sy = wp[i].y - uy1 * r;
            double ex = wp[i].x + ux2 * r, ey = wp[i].y + uy2 * r;
            for (k = 0; k <= 7; k++) {
                double t = (double)k / 8.0, u = 1.0 - t;
                double px = u * u * sx + 2.0 * u * t * wp[i].x + t * t * ex;
                double py = u * u * sy + 2.0 * u * t * wp[i].y + t * t * ey;
                ROUTE_EMIT(px, py);
            }
        }
    }
    ROUTE_EMIT(wp[wn - 1].x, wp[wn - 1].y);
#undef ROUTE_EMIT
    free(wp);
    if (rn < 2) { free(rp); return 0; }
    *out_route = rp;
    *out_count = rn;
    return 1;
}

static double route_rect_overlap(double ax0, double ay0, double ax1, double ay1,
                                 double bx0, double by0, double bx1, double by1) {
    double w = (ax1 < bx1 ? ax1 : bx1) - (ax0 > bx0 ? ax0 : bx0);
    double h = (ay1 < by1 ? ay1 : by1) - (ay0 > by0 ? ay0 : by0);
    return (w > 0.0 && h > 0.0) ? w * h : 0.0;
}

static route_point route_poly_at(const double *rp, int rn, double t, double *tx, double *ty) {
    double total = 0.0, acc = 0.0, target;
    int i;
    route_point p = {0, 0};
    *tx = 1.0; *ty = 0.0;
    if (rn < 2) return p;
    for (i = 1; i < rn; i++)
        total += route_hypot(rp[i * 2] - rp[(i - 1) * 2], rp[i * 2 + 1] - rp[(i - 1) * 2 + 1]);
    target = total * t;
    for (i = 1; i < rn; i++) {
        double x0 = rp[(i - 1) * 2], y0 = rp[(i - 1) * 2 + 1];
        double x1 = rp[i * 2], y1 = rp[i * 2 + 1];
        double seg = route_hypot(x1 - x0, y1 - y0);
        if (acc + seg >= target || i == rn - 1) {
            double f = seg > 1e-6 ? (target - acc) / seg : 0.0;
            if (f < 0.0) f = 0.0;
            if (f > 1.0) f = 1.0;
            if (seg > 1e-6) { *tx = (x1 - x0) / seg; *ty = (y1 - y0) / seg; }
            p.x = x0 + (x1 - x0) * f;
            p.y = y0 + (y1 - y0) * f;
            return p;
        }
        acc += seg;
    }
    return p;
}

static double route_port_frac(int k) {
    static const double fracs[5] = {0.5, 0.28, 0.72, 0.38, 0.62};
    return fracs[k % 5];
}

static int band_index_of_group(const flow_band *bands, int band_count, int sub_root) {
    int b;
    for (b = 0; b < band_count; b++) if (bands[b].sub_idx == sub_root) return b;
    return -1;
}

static void band_topo_dfs(int u, int nb, unsigned char *adj, unsigned char *state,
                          int *post, int *pn) {
    int v;
    state[u] = 1;
    for (v = 0; v < nb; v++) {
        if (!adj[u * nb + v]) continue;
        if (state[v] == 0) band_topo_dfs(v, nb, adj, state, post, pn);
        else if (state[v] == 1) adj[u * nb + v] = 0;
    }
    state[u] = 2;
    post[(*pn)++] = u;
}

/* Connects anchor A to B with first segment parallel to normal axis (nsx,nsy):
 * appends intermediate corner M then B into out. */
static void route_connect_ortho(route_point a, route_point b, double nsx, double nsy,
                                route_point *out, int *on) {
    route_point m;
    if (fabs(nsy) >= fabs(nsx)) { m.x = a.x; m.y = b.y; }
    else { m.x = b.x; m.y = a.y; }
    if (route_hypot(m.x - a.x, m.y - a.y) > 0.4) out[(*on)++] = m;
    out[(*on)++] = b;
}

static void route_enhanced_edges(yamd_diag *diag, yamd_box *canvas,
                                 yamd_box **node_boxes, int n,
                                 yamd_box **group_boxes, int group_count,
                                 yamd_box **edge_boxes, int edge_count) {
    route_grid rg;
    double max_right = 0.0, max_bottom = 0.0;
    double *placed = NULL;
    int *src_use = NULL, *dst_use = NULL;
    int placed_n = 0, box_keys = n + group_count, i, j;

    memset(&rg, 0, sizeof rg);
    for (i = 0; i < n; i++) {
        if (!node_boxes[i]) continue;
        if (node_boxes[i]->x + node_boxes[i]->w > max_right) max_right = node_boxes[i]->x + node_boxes[i]->w;
        if (node_boxes[i]->y + node_boxes[i]->h > max_bottom) max_bottom = node_boxes[i]->y + node_boxes[i]->h;
    }
    for (j = 0; j < group_count; j++) {
        yamd_box *gb = group_boxes[j];
        if (!gb) continue;
        if (gb->x + gb->w > max_right) max_right = gb->x + gb->w;
        if (gb->y + gb->h > max_bottom) max_bottom = gb->y + gb->h;
    }
    rg.cols = (int)ceil((max_right + 260.0) / ROUTE_CELL);
    rg.rows = (int)ceil((max_bottom + 260.0) / ROUTE_CELL);
    if (rg.cols < 8 || rg.rows < 8 || rg.cols > 800 || rg.rows > 800) return;
    {
        long long cells = (long long)rg.cols * rg.rows;
        long long states = cells * 4LL;
        rg.blocked = (unsigned char *)calloc((size_t)cells, 1);
        rg.usage = (double *)calloc((size_t)cells, sizeof(double));
        rg.g = (double *)malloc((size_t)states * sizeof(double));
        rg.parent = (int *)malloc((size_t)states * sizeof(int));
        rg.closed = (unsigned char *)malloc((size_t)states);
        placed = (double *)calloc((size_t)edge_count * 4, sizeof(double));
        src_use = (int *)calloc((size_t)box_keys * 4, sizeof(int));
        dst_use = (int *)calloc((size_t)box_keys * 4, sizeof(int));
        if (!rg.blocked || !rg.usage || !rg.g || !rg.parent || !rg.closed ||
            !placed || !src_use || !dst_use) goto done;
    }

    {
        route_point *best_route = NULL;
        route_point *astar_pts = NULL;
        int astar_cap = rg.cols * rg.rows;
        astar_pts = (route_point *)malloc((size_t)astar_cap * sizeof(route_point));
        best_route = (route_point *)malloc((size_t)(astar_cap + 16) * sizeof(route_point));
        if (!astar_pts || !best_route) { free(astar_pts); free(best_route); goto done; }

        for (i = 0; i < edge_count && i < diag->edge_count; i++) {
            const diag_edge *e = &diag->edges[i];
            yamd_box *fb = e->from_group >= 0 ? enhanced_box_by_alt(canvas, YAMD_BOX_DIAGRAM_GROUP, edge_src_id(diag, e))
                                               : (e->from >= 0 ? node_boxes[e->from] : NULL);
            yamd_box *tb = e->to_group >= 0 ? enhanced_box_by_alt(canvas, YAMD_BOX_DIAGRAM_GROUP, edge_dst_id(diag, e))
                                             : (e->to >= 0 ? node_boxes[e->to] : NULL);
            yamd_box *eb = edge_boxes[i];
            int fb_key = -1, tb_key = -1, src_node_idx = e->from, dst_node_idx = e->to;
            int pairs[12][2], pair_pref[12], pair_n = 0, p;
            double best_cost = 1e30;
            double best_rp[2 * 4096];
            int best_rn = 0, best_ss = 1, best_ts = 0;

            if (!fb || !tb || fb == tb) continue;
            for (j = 0; j < n; j++) if (node_boxes[j] == fb) fb_key = j;
            if (fb_key < 0) {
                int g;
                for (g = 0; g < group_count; g++) if (group_boxes[g] == fb) fb_key = n + g;
            }
            for (j = 0; j < n; j++) if (node_boxes[j] == tb) tb_key = j;
            if (tb_key < 0) {
                int g;
                for (g = 0; g < group_count; g++) if (group_boxes[g] == tb) tb_key = n + g;
            }
            if (fb_key < 0 || tb_key < 0) continue;

            {
                double scx = fb->x + fb->w * 0.5, scy = fb->y + fb->h * 0.5;
                double tcx = tb->x + tb->w * 0.5, tcy = tb->y + tb->h * 0.5;
                double dx = tcx - scx, dy = tcy - scy;
                int pref_s = 2;
                if (fabs(dy) >= fabs(dx) * 0.85) {
                    if (dy >= 0.0) {
                        pairs[0][0] = 1; pairs[0][1] = 0; pair_pref[0] = 1;
                        pairs[1][0] = dx >= 0 ? 3 : 2; pairs[1][1] = 0; pair_pref[1] = 0;
                        pairs[2][0] = 1; pairs[2][1] = dx >= 0 ? 2 : 3; pair_pref[2] = 0;
                        pairs[3][0] = dx >= 0 ? 3 : 2; pairs[3][1] = dx >= 0 ? 2 : 3; pair_pref[3] = 0;
                        pair_n = 4;
                        pairs[4][0] = 0; pairs[4][1] = 0; pair_pref[4] = 0;
                        pairs[5][0] = 1; pairs[5][1] = 1; pair_pref[5] = 0;
                        pairs[6][0] = 3; pairs[6][1] = 3; pair_pref[6] = 0;
                        pairs[7][0] = 2; pairs[7][1] = 2; pair_pref[7] = 0;
                        pair_n = 8;
                    } else {
                        double midx = max_right * 0.5;
                        pref_s = scx < midx ? 2 : 3;
                        pairs[0][0] = pref_s; pairs[0][1] = pref_s; pair_pref[0] = 1;
                        pairs[1][0] = 2; pairs[1][1] = 2; pair_pref[1] = 0;
                        pairs[2][0] = 3; pairs[2][1] = 3; pair_pref[2] = 0;
                        pairs[3][0] = 0; pairs[3][1] = 0; pair_pref[3] = 0;
                        pair_n = 4;
                        pairs[4][0] = 0; pairs[4][1] = 0; pair_pref[4] = 0;
                        pairs[5][0] = 1; pairs[5][1] = 1; pair_pref[5] = 0;
                        pairs[6][0] = 3; pairs[6][1] = 3; pair_pref[6] = 0;
                        pairs[7][0] = 2; pairs[7][1] = 2; pair_pref[7] = 0;
                        pair_n = 8;
                    }
                } else {
                    int hs = dx >= 0 ? 3 : 2, ht = dx >= 0 ? 2 : 3;
                    pairs[0][0] = hs; pairs[0][1] = ht; pair_pref[0] = 1;
                    pairs[1][0] = 1; pairs[1][1] = 0; pair_pref[1] = 0;
                    pairs[2][0] = 1; pairs[2][1] = ht; pair_pref[2] = 0;
                    pairs[3][0] = hs; pairs[3][1] = 0; pair_pref[3] = 0;
                    pair_n = 4;
                }
            }

            /* Build obstacle map: node interiors inflated, plus group title strips. */
            memset(rg.blocked, 0, (size_t)rg.cols * rg.rows);
            for (j = 0; j < n; j++) {
                double inf = (j == src_node_idx || j == dst_node_idx) ? 4.0 : 10.0;
                if (!node_boxes[j]) continue;
                route_grid_mark_rect(&rg, node_boxes[j]->x - inf, node_boxes[j]->y - inf,
                                     node_boxes[j]->x + node_boxes[j]->w + inf,
                                     node_boxes[j]->y + node_boxes[j]->h + inf);
            }
            for (j = 0; j < group_count; j++) {
                yamd_box *gb = group_boxes[j];
                if (!gb) continue;
                route_grid_mark_rect(&rg, gb->x + 4.0, gb->y + 4.0, gb->x + gb->w - 4.0, gb->y + 32.0);
            }

            best_rn = 0;
            for (p = 0; p < pair_n; p++) {
                int ss = pairs[p][0], ts = pairs[p][1];
                double nsx, nsy, ntx, nty;
                int sdir, tdir = 0;
                route_point ps, pt, ss_pt, st_pt;
                int sx, sy, tx, ty, pn_cells = 0;
                route_point cand[8200];
                int cn = 0, k;
                double cost_pen = pair_pref[p] ? 0.0 : 180.0;
                double *croute = NULL;
                int crn = 0;
                int clr_cells[8], clr_old[8], clr_n = 0, ci;
                double fx, fy;

                route_side_vec(ss, &nsx, &nsy, &sdir);
                route_side_vec(ts, &ntx, &nty, &tdir);
                ps = route_side_point(fb, ss, route_port_frac(src_use[fb_key * 4 + ss] + p));
                pt = route_side_point(tb, ts, route_port_frac(dst_use[tb_key * 4 + ts] + p));
                ss_pt.x = ps.x + nsx * 22.0; ss_pt.y = ps.y + nsy * 22.0;
                st_pt.x = pt.x + ntx * 22.0; st_pt.y = pt.y + nty * 22.0;
                if (!route_seg_clear_of_nodes(ps, ss_pt, node_boxes, n, src_node_idx, dst_node_idx) ||
                    !route_seg_clear_of_nodes(pt, st_pt, node_boxes, n, src_node_idx, dst_node_idx))
                    continue;
                sx = (int)floor(ss_pt.x / ROUTE_CELL); sy = (int)floor(ss_pt.y / ROUTE_CELL);
                tx = (int)floor(st_pt.x / ROUTE_CELL); ty = (int)floor(st_pt.y / ROUTE_CELL);
                if (sx < 1 || sy < 1 || tx < 1 || ty < 1 ||
                    sx >= rg.cols - 1 || sy >= rg.rows - 1 || tx >= rg.cols - 1 || ty >= rg.rows - 1)
                    continue;

                /* Temporarily unblock start cell + exit cell and goal cell + entry cell
                 * (stub segments already verified clear of non-endpoint nodes). */
                clr_cells[clr_n] = sy * rg.cols + sx; clr_old[clr_n++] = rg.blocked[sy * rg.cols + sx];
                fx = ss_pt.x + nsx * ROUTE_CELL; fy = ss_pt.y + nsy * ROUTE_CELL;
                {
                    int nx = (int)floor(fx / ROUTE_CELL), ny = (int)floor(fy / ROUTE_CELL);
                    if (nx >= 0 && ny >= 0 && nx < rg.cols && ny < rg.rows && clr_n < 8) {
                        clr_cells[clr_n] = ny * rg.cols + nx; clr_old[clr_n++] = rg.blocked[ny * rg.cols + nx];
                    }
                }
                clr_cells[clr_n] = ty * rg.cols + tx; clr_old[clr_n++] = rg.blocked[ty * rg.cols + tx];
                fx = st_pt.x + ntx * ROUTE_CELL; fy = st_pt.y + nty * ROUTE_CELL;
                {
                    int nx = (int)floor(fx / ROUTE_CELL), ny = (int)floor(fy / ROUTE_CELL);
                    if (nx >= 0 && ny >= 0 && nx < rg.cols && ny < rg.rows && clr_n < 8) {
                        clr_cells[clr_n] = ny * rg.cols + nx; clr_old[clr_n++] = rg.blocked[ny * rg.cols + nx];
                    }
                }
                for (ci = 0; ci < clr_n; ci++) {
                    int ccx = clr_cells[ci] % rg.cols, ccy = clr_cells[ci] / rg.cols;
                    double gx = (ccx + 0.5) * ROUTE_CELL, gy = (ccy + 0.5) * ROUTE_CELL;
                    int in_title = 0, gj;
                    for (gj = 0; gj < group_count; gj++) {
                        yamd_box *gb = group_boxes[gj];
                        if (!gb) continue;
                        if (gx > gb->x + 4.0 && gx < gb->x + gb->w - 4.0 &&
                            gy > gb->y + 2.0 && gy < gb->y + 34.0) { in_title = 1; break; }
                    }
                    if (!in_title) rg.blocked[clr_cells[ci]] = 0;
                }
                pn_cells = route_astar(&rg, sx, sy, sdir, tx, ty, astar_pts, astar_cap);
                for (ci = 0; ci < clr_n; ci++) rg.blocked[clr_cells[ci]] = (unsigned char)clr_old[ci];
                if (pn_cells < 1 || pn_cells + 16 >= 8000) continue;

                cn = 0;
                cand[cn++] = ps;
                cand[cn++] = ss_pt;
                if (pn_cells >= 2) {
                    route_connect_ortho(ss_pt, astar_pts[1], nsx, nsy, cand, &cn);
                    for (k = 1; k < pn_cells - 1; k++) cand[cn++] = astar_pts[k];
                    route_connect_ortho(astar_pts[pn_cells - 2], st_pt, ntx, nty, cand, &cn);
                } else {
                    route_connect_ortho(ss_pt, st_pt, nsx, nsy, cand, &cn);
                }
                cand[cn++] = st_pt;
                cand[cn++] = pt;
                if (cn > 8000) continue;
                if (!route_build_polyline(cand, cn, &croute, &crn)) continue;
                if (!route_poly_clear_of_nodes(croute, crn, node_boxes, n, src_node_idx, dst_node_idx)) {
                    free(croute);
                    continue;
                }

                /* Cost proxy: polyline length + turn count penalty. */
                {
                    double plen = 0.0, turns = 0.0;
                    for (k = 1; k < crn; k++) {
                        double ddx = croute[k * 2] - croute[(k - 1) * 2];
                        double ddy = croute[k * 2 + 1] - croute[(k - 1) * 2 + 1];
                        plen += route_hypot(ddx, ddy);
                    }
                    for (k = 2; k < crn; k++) {
                        double d1x = croute[(k - 1) * 2] - croute[(k - 2) * 2];
                        double d1y = croute[(k - 1) * 2 + 1] - croute[(k - 2) * 2 + 1];
                        double d2x = croute[k * 2] - croute[(k - 1) * 2];
                        double d2y = croute[k * 2 + 1] - croute[(k - 1) * 2 + 1];
                        if (fabs(d1x * d2y - d1y * d2x) > 4.0) turns += 1.0;
                    }
                    cost_pen += plen + turns * 36.0;
                }
                if (cost_pen < best_cost && crn <= 4096) {
                    memcpy(best_rp, croute, (size_t)crn * 2 * sizeof(double));
                    best_rn = crn;
                    best_cost = cost_pen;
                    best_ss = ss;
                    best_ts = ts;
                }
                free(croute);
            }
            if (best_rn < 2) continue;

            /* Update congestion map along chosen path so parallel routes fan out. */
            for (p = 1; p < best_rn; p++) {
                double x0 = best_rp[(p - 1) * 2], y0 = best_rp[(p - 1) * 2 + 1];
                double x1 = best_rp[p * 2], y1 = best_rp[p * 2 + 1];
                double seg = route_hypot(x1 - x0, y1 - y0);
                int steps = (int)ceil(seg / (ROUTE_CELL * 0.5)), s;
                for (s = 0; s <= steps; s++) {
                    double t = steps > 0 ? (double)s / steps : 0.0;
                    int cx = (int)floor((x0 + (x1 - x0) * t) / ROUTE_CELL);
                    int cy = (int)floor((y0 + (y1 - y0) * t) / ROUTE_CELL);
                    if (cx >= 0 && cy >= 0 && cx < rg.cols && cy < rg.rows)
                        rg.usage[cy * rg.cols + cx] += 11.0;
                }
            }
            src_use[fb_key * 4 + best_ss]++;
            dst_use[tb_key * 4 + best_ts]++;

            if (eb) {
                eb->route = (double *)malloc((size_t)best_rn * 2 * sizeof(double));
                if (eb->route) {
                    memcpy(eb->route, best_rp, (size_t)best_rn * 2 * sizeof(double));
                    eb->route_count = best_rn;
                    eb->x = best_rp[(best_rn / 2) * 2];
                    eb->y = best_rp[(best_rn / 2) * 2 + 1];
                }
            }
        }
        free(astar_pts);
        free(best_route);

        /* Place labels beside their own routed polyline. Labels must never cover
         * node text or title strips; among valid candidates prefer nearby, uncrowded ones. */
        {
            int ei;
            double cw = canvas->w, ch = canvas->h;
            for (ei = 0; ei < edge_count && ei < diag->edge_count; ei++) {
                yamd_box *it = edge_boxes[ei];
                if (!it) continue;
                if (it->route_count >= 2 && it->text && it->text[0]) {
                    double mw = 0.0, lw, lh;
                    int lines = 1, nl, li;
                    static const double tfracs[13] = {0.5, 0.38, 0.62, 0.28, 0.72, 0.2, 0.8, 0.14, 0.86, 0.44, 0.56, 0.08, 0.92};
                    static const double side_signs[2] = {1.0, -1.0};
                    static const double extra_off[3] = {0.0, 18.0, 38.0};
                    double best_score = 1e30, bx = 0.0, by = 0.0;
                    double best_node_ov = 1e30;
                    double mid_x = 0.0, mid_y = 0.0;
                    {
                        const diag_edge *ed = &diag->edges[ei];
                        yamd_box *sb = ed->from >= 0 && ed->from < n ? node_boxes[ed->from] : NULL;
                        yamd_box *tb = ed->to >= 0 && ed->to < n ? node_boxes[ed->to] : NULL;
                        double sx0 = sb ? sb->x + sb->w * 0.5 : it->route[0];
                        double sy0 = sb ? sb->y + sb->h * 0.5 : it->route[1];
                        double tx0 = tb ? tb->x + tb->w * 0.5 : it->route[(it->route_count - 1) * 2];
                        double ty0 = tb ? tb->y + tb->h * 0.5 : it->route[(it->route_count - 1) * 2 + 1];
                        mid_x = (sx0 + tx0) * 0.5;
                        mid_y = (sy0 + ty0) * 0.5;
                    }
                    label_metrics(it->text, 12.0, &mw, &lines);
                    nl = 1;
                    for (li = 0; it->text[li]; li++) if (it->text[li] == '\n') nl++;
                    if (nl > lines) lines = nl;
                    lw = mw + 12.0;
                    if (lw < 28.0) lw = 28.0;
                    lh = (double)lines * 16.8 + 6.0;

                    {
                        int cand_idx, total_c = 13 * 2 * 3;
                        for (cand_idx = 0; cand_idx < total_c; cand_idx++) {
                            int ti = cand_idx / 6, combo = cand_idx % 6;
                            int eo = combo / 2;
                            double sgn = side_signs[combo % 2];
                            double tx, ty, nx, ny, cx, cy, score, seg_off;
                            double node_ov = 0.0;
                            route_point cp = route_poly_at(it->route, it->route_count, tfracs[ti], &tx, &ty);
                            /* Smoothed tangent over +/-14pt arc window to avoid fillet diagonal normals. */
                            {
                                double x1, y1, x2, y2;
                                route_point cp0 = route_poly_at(it->route, it->route_count, tfracs[ti], &tx, &ty);
                                double t0 = tfracs[ti] - 0.025, t1 = tfracs[ti] + 0.025;
                                route_point qa = route_poly_at(it->route, it->route_count, t0 < 0.0 ? 0.0 : t0, &x1, &y1);
                                route_point qb = route_poly_at(it->route, it->route_count, t1 > 1.0 ? 1.0 : t1, &x2, &y2);
                                double ddx = qb.x - qa.x, ddy = qb.y - qa.y;
                                double dl = route_hypot(ddx, ddy);
                                cp = cp0;
                                if (dl > 6.0) { tx = ddx / dl; ty = ddy / dl; }
                            }
                            if (fabs(tx) < 0.7 && fabs(ty) < 0.7) continue; /* skip sharp bend apexes */
                            nx = -ty; ny = tx;
                            seg_off = (fabs(nx) * lw + fabs(ny) * lh) * 0.5 + 8.0 + extra_off[eo];
                            cx = cp.x + nx * seg_off * sgn;
                            cy = cp.y + ny * seg_off * sgn;
                            {
                                double over = 0.0;
                                if (cx - lw * 0.5 < 6.0) over += (6.0 - (cx - lw * 0.5));
                                if (cx + lw * 0.5 > cw - 6.0) over += ((cx + lw * 0.5) - (cw - 6.0));
                                if (cy - lh * 0.5 < 6.0) over += (6.0 - (cy - lh * 0.5));
                                if (cy + lh * 0.5 > ch - 6.0) over += ((cy + lh * 0.5) - (ch - 6.0));
                                score = over * 5000.0;
                                node_ov += over;
                            }
                            for (j = 0; j < n; j++) {
                                if (!node_boxes[j]) continue;
                                double ov = route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               node_boxes[j]->x - 3.0, node_boxes[j]->y - 3.0,
                                                               node_boxes[j]->x + node_boxes[j]->w + 3.0,
                                                               node_boxes[j]->y + node_boxes[j]->h + 3.0);
                                node_ov += ov;
                                score += ov * 500.0;
                            }
                            for (j = 0; j < group_count; j++) {
                                yamd_box *gb = group_boxes[j];
                                double tov;
                                if (!gb) continue;
                                tov = route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                         cx + lw * 0.5, cy + lh * 0.5,
                                                         gb->x, gb->y + 3.0, gb->x + gb->w, gb->y + 33.0);
                                node_ov += tov;
                                score += tov * 500.0;
                            }
                            for (j = 0; j < placed_n; j++) {
                                double *r = placed + j * 4;
                                double ov = route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               r[0] - 3.0, r[1] - 3.0,
                                                               r[0] + r[2] + 3.0, r[1] + r[3] + 3.0);
                                score += ov * 25.0;
                            }
                            /* Penalize covering OTHER edges' routed lines and group borders. */
                            {
                                int oe, sp;
                                for (oe = 0; oe < edge_count && oe < diag->edge_count; oe++) {
                                    yamd_box *oth = edge_boxes[oe];
                                    int step_s, hits = 0;
                                    if (!oth || oth == it || oth->route_count < 2 || !oth->route) continue;
                                    step_s = oth->route_count > 120 ? 3 : 2;
                                    for (sp = 0; sp < oth->route_count; sp += step_s) {
                                        double ox = oth->route[sp * 2], oy = oth->route[sp * 2 + 1];
                                        if (ox > cx - lw * 0.5 - 1.0 && ox < cx + lw * 0.5 + 1.0 &&
                                            oy > cy - lh * 0.5 - 1.0 && oy < cy + lh * 0.5 + 1.0) hits++;
                                    }
                                    if (hits > 0) score += 600.0 + hits * 40.0; /* per-line overlap penalty */
                                }
                                for (j = 0; j < group_count; j++) {
                                    yamd_box *gb = group_boxes[j];
                                    if (!gb) continue;
                                    score += route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               gb->x, gb->y - 2.0, gb->x + gb->w, gb->y + 2.5) * 20.0;
                                    score += route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               gb->x, gb->y + gb->h - 2.5, gb->x + gb->w, gb->y + gb->h + 2.0) * 20.0;
                                    score += route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               gb->x - 2.0, gb->y, gb->x + 2.5, gb->y + gb->h) * 20.0;
                                    score += route_rect_overlap(cx - lw * 0.5, cy - lh * 0.5,
                                                               cx + lw * 0.5, cy + lh * 0.5,
                                                               gb->x + gb->w - 2.5, gb->y, gb->x + gb->w + 2.0, gb->y + gb->h) * 20.0;
                                }
                            }
                            score += fabs(tfracs[ti] - 0.5) * 240.0;
                            score += route_hypot(cx - mid_x, cy - mid_y) * 0.25;
                            score += extra_off[eo] * 2.0;
                            if (node_ov < best_node_ov - 0.5 ||
                                (node_ov < best_node_ov + 0.5 && score < best_score)) {
                                if (node_ov < 1.0 || best_node_ov >= 1.0) {
                                    best_score = score;
                                    best_node_ov = node_ov;
                                    bx = cx; by = cy;
                                }
                            }
                        }
                    }
                    if (bx - lw * 0.5 < 6.0) bx = lw * 0.5 + 6.0;
                    if (bx + lw * 0.5 > cw - 6.0) bx = cw - lw * 0.5 - 6.0;
                    if (by - lh * 0.5 < 6.0) by = lh * 0.5 + 6.0;
                    if (by + lh * 0.5 > ch - 6.0) by = ch - lh * 0.5 - 6.0;
                    it->label_x = bx;
                    it->label_y = by;
                    it->has_label_pos = 1;
                    if (placed_n < edge_count) {
                        double *r = placed + placed_n * 4;
                        r[0] = bx - lw * 0.5; r[1] = by - lh * 0.5; r[2] = lw; r[3] = lh;
                        placed_n++;
                    }
                }
            }
        }
    }

done:
    free(rg.blocked);
    free(rg.usage);
    free(rg.g);
    free(rg.parent);
    free(rg.closed);
    free(rg.heap);
    free(placed);
    free(src_use);
    free(dst_use);
}

static yamd_box *layout_flow_enhanced(yamd_diag *diag) {
    yamd_box *canvas = yamd_box_new(YAMD_BOX_CANVAS);
    int n = diag->node_count, ns = diag->sub_count;
    int *band_of_node = NULL, *band_order = NULL;
    flow_band *bands = NULL;
    int band_count = 0;
    yamd_box **node_boxes = NULL, **sub_group_boxes = NULL, **all_group_boxes = NULL;
    int group_box_count = 0;
    double *band_bx = NULL, *band_by = NULL;
    int *row_of_band = NULL, *row_start = NULL, *row_count = NULL;
    int row_total = 0;
    int i, j, b;
    yamd_box **edge_boxes = NULL;

    if (!canvas) return NULL;
    compute_layers_flow_compact(diag);

    band_of_node = (int *)malloc((size_t)(n ? n : 1) * sizeof(int));
    bands = (flow_band *)calloc((size_t)(ns + n + 1), sizeof(flow_band));
    band_order = (int *)calloc((size_t)(ns + n + 1), sizeof(int));
    node_boxes = (yamd_box **)calloc((size_t)(n ? n : 1), sizeof(yamd_box *));
    sub_group_boxes = (yamd_box **)calloc((size_t)(ns ? ns : 1), sizeof(yamd_box *));
    all_group_boxes = (yamd_box **)calloc((size_t)(ns ? ns : 1), sizeof(yamd_box *));
    if (!band_of_node || !bands || !band_order || !node_boxes || !sub_group_boxes || !all_group_boxes)
        goto oom;

    for (i = 0; i < n; i++) {
        band_of_node[i] = diag->nodes[i].owner_sub >= 0
                              ? root_subgraph(diag, diag->nodes[i].owner_sub) : -1;
    }
    for (i = 0; i < ns; i++) {
        int j2, cnt = 0;
        if (diag->subgraphs[i].parent >= 0) continue;
        for (j2 = 0; j2 < n; j2++) if (band_of_node[j2] == i) cnt++;
        if (cnt > 0) {
            int k = 0;
            bands[band_count].sub_idx = i;
            bands[band_count].count = cnt;
            bands[band_count].nodes = (int *)malloc((size_t)cnt * sizeof(int));
            if (!bands[band_count].nodes) goto oom;
            for (j2 = 0; j2 < n; j2++) {
                if (band_of_node[j2] == i) {
                    bands[band_count].nodes[k++] = j2;
                    band_of_node[j2] = band_count;
                }
            }
            band_count++;
        }
    }
    {
        int loose_cnt = 0, j2, k = 0;
        for (j2 = 0; j2 < n; j2++) if (band_of_node[j2] < 0) loose_cnt++;
        if (loose_cnt > 0) {
            int bidx = band_count;
            bands[bidx].sub_idx = -1;
            bands[bidx].count = loose_cnt;
            bands[bidx].nodes = (int *)malloc((size_t)loose_cnt * sizeof(int));
            if (!bands[bidx].nodes) goto oom;
            for (j2 = 0; j2 < n; j2++) {
                if (band_of_node[j2] < 0) {
                    bands[bidx].nodes[k++] = j2;
                    band_of_node[j2] = bidx;
                }
            }
            band_count++;
        }
    }

    /* Topological band order with DFS cycle breaking, remapping band indices. */
    {
        unsigned char *adj = (unsigned char *)calloc((size_t)(band_count * band_count + 1), 1);
        unsigned char *state = (unsigned char *)calloc((size_t)(band_count + 1), 1);
        int *post = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        int *order = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        int *old_to_new = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        flow_band *reordered = (flow_band *)calloc((size_t)(band_count + 1), sizeof(flow_band));
        int pn = 0, k;
        if (!adj || !state || !post || !order || !old_to_new || !reordered) {
            free(adj); free(state); free(post); free(order);
            free(old_to_new); free(reordered);
            goto oom;
        }
        for (i = 0; i < diag->edge_count; i++) {
            const diag_edge *e = &diag->edges[i];
            int ub = -1, vb = -1;
            if (e->from_group >= 0)
                ub = band_index_of_group(bands, band_count,
                                         root_subgraph(diag, e->from_group));
            else if (e->from >= 0 && e->from < n) ub = band_of_node[e->from];
            if (e->to_group >= 0)
                vb = band_index_of_group(bands, band_count,
                                         root_subgraph(diag, e->to_group));
            else if (e->to >= 0 && e->to < n) vb = band_of_node[e->to];
            if (ub >= 0 && vb >= 0 && ub != vb) adj[ub * band_count + vb] = 1;
        }
        for (k = 0; k < band_count; k++)
            if (state[k] == 0) band_topo_dfs(k, band_count, adj, state, post, &pn);
        for (k = 0; k < band_count; k++) order[k] = k < pn ? post[pn - 1 - k] : k;
        for (k = 0; k < band_count; k++) {
            reordered[k] = bands[order[k]];
            old_to_new[order[k]] = k;
            band_order[k] = k;
        }
        memcpy(bands, reordered, (size_t)band_count * sizeof(flow_band));
        for (i = 0; i < n; i++) band_of_node[i] = old_to_new[band_of_node[i]];
        free(adj); free(state); free(post); free(order);
        free(old_to_new); free(reordered);
    }

    band_bx = (double *)calloc((size_t)(band_count ? band_count : 1), sizeof(double));
    band_by = (double *)calloc((size_t)(band_count ? band_count : 1), sizeof(double));
    row_of_band = (int *)calloc((size_t)(band_count ? band_count : 1), sizeof(int));
    row_start = (int *)calloc((size_t)(band_count ? band_count : 1), sizeof(int));
    row_count = (int *)calloc((size_t)(band_count ? band_count : 1), sizeof(int));
    if (!band_bx || !band_by || !row_of_band || !row_start || !row_count) goto oom;
    for (i = 0; i < band_count; i++) row_of_band[i] = -1;

    /* Internal band layout: nodes positioned relative to band top-left. */
    for (b = 0; b < band_count; b++) {
        flow_band *band = &bands[b];
        int m = band->count;
        int *inner_layer = (int *)calloc((size_t)(n ? n : 1), sizeof(int));
        int *local_edges = (int *)calloc((size_t)(diag->edge_count + 1), sizeof(int));
        unsigned char *in_band = (unsigned char *)calloc((size_t)(n ? n : 1), 1);
        double *layer_rh = NULL, *layer_ly = NULL;
        int *layer_cnt = NULL, *order = NULL, *lstart = NULL;
        double *layer_w = NULL;
        double content_w = 0.0;
        int le = 0, ec = 0, l;
        const double cross_gap = 36.0, inner_gap = 74.0;

        if (!inner_layer || !local_edges || !in_band) {
            free(inner_layer); free(local_edges); free(in_band);
            goto oom;
        }
        for (i = 0; i < m; i++) {
            in_band[band->nodes[i]] = 1;
            node_boxes[band->nodes[i]] = make_enhanced_node_box(diag, band->nodes[i]);
            if (!node_boxes[band->nodes[i]]) {
                free(inner_layer); free(local_edges); free(in_band);
                goto oom;
            }
        }
        for (i = 0; i < diag->edge_count; i++) {
            const diag_edge *e = &diag->edges[i];
            if (e->from_group < 0 && e->to_group < 0 && e->from >= 0 && e->to >= 0 &&
                in_band[e->from] && in_band[e->to] && !(e->style & YAMD_DIAG_EDGE_BIDIR))
                local_edges[ec++] = i;
        }
        compute_compact_layers(diag, band->nodes, m, local_edges, ec, inner_layer);
        for (i = 0; i < diag->edge_count; i++) {
            const diag_edge *e = &diag->edges[i];
            if ((e->style & YAMD_DIAG_EDGE_BIDIR) && e->from >= 0 && e->to >= 0 &&
                in_band[e->from] && in_band[e->to] && inner_layer[e->to] < inner_layer[e->from])
                inner_layer[e->to] = inner_layer[e->from];
        }
        {
            int sorted[512], uniq = 0, q;
            for (i = 0; i < m && uniq < 512; i++) {
                int v = inner_layer[band->nodes[i]], found = 0;
                for (q = 0; q < uniq; q++) if (sorted[q] == v) found = 1;
                if (!found) sorted[uniq++] = v;
            }
            for (q = 1; q < uniq; q++) {
                int key = sorted[q], r = q - 1;
                while (r >= 0 && sorted[r] > key) { sorted[r + 1] = sorted[r]; r--; }
                sorted[r + 1] = key;
            }
            le = uniq;
            for (i = 0; i < m; i++) {
                int v = inner_layer[band->nodes[i]], idx = 0;
                for (q = 0; q < uniq; q++) if (sorted[q] == v) idx = q;
                inner_layer[band->nodes[i]] = idx;
            }
        }
        if (le <= 0) le = 1;
        /* Wrap overly wide inner layers inside subgraph bands into two sub-rows so
         * source bands with several independent sources stay compact horizontally. */
        if (band->sub_idx >= 0 && le + 1 <= 512) {
            int orig_le = le;
            for (l = 0; l < orig_le; l++) {
                int members_idx[512], cnt = 0, sj = 0;
                double row_w = 0.0;
                for (i = 0; i < m; i++) {
                    if (inner_layer[band->nodes[i]] == l && cnt < 512) {
                        members_idx[cnt++] = i;
                        row_w += node_boxes[band->nodes[i]]->w;
                    }
                }
                if (cnt >= 4 || (cnt == 3 && row_w > 470.0)) {
                    int half = (cnt + 1) / 2;
                    for (i = 0; i < m; i++) {
                        if (inner_layer[band->nodes[i]] > l) inner_layer[band->nodes[i]]++;
                    }
                    for (sj = half; sj < cnt; sj++) {
                        inner_layer[band->nodes[members_idx[sj]]] = l + 1;
                    }
                    le++;
                    l++; /* skip newly formed row */
                    orig_le = le;
                }
            }
            /* Remap layer indices to contiguous 0..le-1. */
            {
                int uniq_l[512], un = 0, q;
                for (i = 0; i < m; i++) {
                    int v = inner_layer[band->nodes[i]], found = 0;
                    for (q = 0; q < un; q++) if (uniq_l[q] == v) found = 1;
                    if (!found) uniq_l[un++] = v;
                }
                for (q = 1; q < un; q++) {
                    int key = uniq_l[q], r = q - 1;
                    while (r >= 0 && uniq_l[r] > key) { uniq_l[r + 1] = uniq_l[r]; r--; }
                    uniq_l[r + 1] = key;
                }
                le = un;
                for (i = 0; i < m; i++) {
                    int v = inner_layer[band->nodes[i]], idx = 0;
                    for (q = 0; q < un; q++) if (uniq_l[q] == v) idx = q;
                    inner_layer[band->nodes[i]] = idx;
                }
            }
        }
        layer_rh = (double *)calloc((size_t)le, sizeof(double));
        layer_ly = (double *)calloc((size_t)le, sizeof(double));
        layer_w = (double *)calloc((size_t)le, sizeof(double));
        layer_cnt = (int *)calloc((size_t)le, sizeof(int));
        order = (int *)calloc((size_t)m, sizeof(int));
        lstart = (int *)calloc((size_t)le + 1, sizeof(int));
        if (!layer_rh || !layer_ly || !layer_w || !layer_cnt || !order || !lstart) {
            free(inner_layer); free(local_edges); free(in_band);
            free(layer_rh); free(layer_ly); free(layer_w);
            free(layer_cnt); free(order); free(lstart);
            goto oom;
        }
        {
            int idx = 0;
            for (l = 0; l < le; l++) {
                double cur;
                lstart[l] = idx;
                cur = 0.0;
                for (i = 0; i < m; i++) {
                    int gi = band->nodes[i];
                    if (inner_layer[gi] == l) {
                        order[idx++] = gi;
                        layer_cnt[l]++;
                        layer_w[l] += node_boxes[gi]->w;
                        if (node_boxes[gi]->h > layer_rh[l]) layer_rh[l] = node_boxes[gi]->h;
                        node_boxes[gi]->x = cur;
                        cur += node_boxes[gi]->w + cross_gap;
                    }
                }
                if (layer_cnt[l] > 0) layer_w[l] += (layer_cnt[l] - 1) * cross_gap;
                if (layer_w[l] > content_w) content_w = layer_w[l];
            }
            lstart[le] = idx;
            /* Three barycenter sweeps within the band. */
            {
                int sweep;
                for (sweep = 0; sweep < 3; sweep++) {
                    for (l = 0; l < le; l++) {
                        int cnt = lstart[l + 1] - lstart[l], a, b2;
                        double pos_est[512], lefts[512];
                        for (a = 0; a < cnt; a++) {
                            int gi = order[lstart[l] + a];
                            double sum = 0.0, wsum = 0.0;
                            for (j = 0; j < diag->edge_count; j++) {
                                const diag_edge *e = &diag->edges[j];
                                int nb = -1;
                                if (e->from == gi && e->to >= 0 && in_band[e->to]) nb = e->to;
                                else if (e->to == gi && e->from >= 0 && in_band[e->from]) nb = e->from;
                                if (nb >= 0 && inner_layer[nb] != l) {
                                    sum += node_boxes[nb]->x + node_boxes[nb]->w * 0.5;
                                    wsum += 1.0;
                                }
                            }
                            pos_est[a] = wsum > 0.0 ? sum / wsum
                                                   : node_boxes[gi]->x + node_boxes[gi]->w * 0.5;
                        }
                        for (a = 1; a < cnt; a++) {
                            int key = order[lstart[l] + a];
                            double kc = pos_est[a];
                            b2 = a - 1;
                            while (b2 >= 0 && pos_est[b2] > kc + 1e-6) {
                                order[lstart[l] + b2 + 1] = order[lstart[l] + b2];
                                pos_est[b2 + 1] = pos_est[b2];
                                b2--;
                            }
                            order[lstart[l] + b2 + 1] = key;
                            pos_est[b2 + 1] = kc;
                        }
                        if (cnt > 0) {
                            double maxend = 0.0;
                            lefts[0] = pos_est[0] - node_boxes[order[lstart[l]]]->w * 0.5;
                            if (lefts[0] < 0.0) lefts[0] = 0.0;
                            for (a = 1; a < cnt; a++) {
                                int prev = order[lstart[l] + a - 1], cur = order[lstart[l] + a];
                                double min_l = lefts[a - 1] + node_boxes[prev]->w + cross_gap;
                                double want = pos_est[a] - node_boxes[cur]->w * 0.5;
                                lefts[a] = want > min_l ? want : min_l;
                            }
                            for (a = cnt - 2; a >= 0; a--) {
                                int prev = order[lstart[l] + a], nxt = order[lstart[l] + a + 1];
                                double lim = lefts[a + 1] - node_boxes[nxt]->w - cross_gap;
                                double want = pos_est[a] - node_boxes[prev]->w * 0.5;
                                double nl = want < lim ? want : lim;
                                if (nl < lefts[a]) lefts[a] = nl;
                                if (lefts[a] < 0.0) lefts[a] = 0.0;
                            }
                            lefts[0] = lefts[0] < 0.0 ? 0.0 : lefts[0];
                            for (a = 1; a < cnt; a++) {
                                int prev = order[lstart[l] + a - 1];
                                double min_l = lefts[a - 1] + node_boxes[prev]->w + cross_gap;
                                if (lefts[a] < min_l) lefts[a] = min_l;
                            }
                            for (a = 0; a < cnt; a++) {
                                node_boxes[order[lstart[l] + a]]->x = lefts[a];
                                if (lefts[a] + node_boxes[order[lstart[l] + a]]->w > maxend)
                                    maxend = lefts[a] + node_boxes[order[lstart[l] + a]]->w;
                            }
                            if (maxend > content_w) content_w = maxend;
                        }
                    }
                }
            }
        }
        layer_ly[0] = band->sub_idx >= 0 ? 76.0 : 10.0;
        for (l = 1; l < le; l++) layer_ly[l] = layer_ly[l - 1] + layer_rh[l - 1] + inner_gap;
        for (i = 0; i < m; i++) {
            int gi = band->nodes[i];
            node_boxes[gi]->y = layer_ly[inner_layer[gi]] + (layer_rh[inner_layer[gi]] - node_boxes[gi]->h) * 0.5;
        }
        {
            double minx = 1e30, maxx = -1e30, maxy = -1e30;
            double padx = band->sub_idx >= 0 ? 22.0 : 4.0;
            for (i = 0; i < m; i++) {
                yamd_box *nb = node_boxes[band->nodes[i]];
                if (nb->x < minx) minx = nb->x;
                if (nb->x + nb->w > maxx) maxx = nb->x + nb->w;
                if (nb->y + nb->h > maxy) maxy = nb->y + nb->h;
            }
            {
                double bx0 = minx - padx;
                double by0 = band->sub_idx >= 0 ? layer_ly[0] - 76.0 : 0.0;
                band->w = (maxx - minx) + 2.0 * padx;
                band->h = (maxy - by0) + (band->sub_idx >= 0 ? 22.0 : 10.0);
                if (band->sub_idx >= 0) {
                    const char *title = diag->subgraphs[band->sub_idx].label[0]
                                            ? diag->subgraphs[band->sub_idx].label
                                            : diag->subgraphs[band->sub_idx].id;
                    double tw = 0.0;
                    int tl = 1;
                    label_metrics(title, 13.0, &tw, &tl);
                    if (tw + 40.0 > band->w) {
                        double extra = (tw + 40.0 - band->w) * 0.5;
                        band->w = tw + 40.0;
                        bx0 -= extra;
                    }
                }
                for (i = 0; i < m; i++) {
                    node_boxes[band->nodes[i]]->x -= bx0;
                    node_boxes[band->nodes[i]]->y -= by0;
                }
            }
        }
        free(inner_layer); free(local_edges); free(in_band);
        free(layer_rh); free(layer_ly); free(layer_w);
        free(layer_cnt); free(order); free(lstart);
    }

    /* Stable-sort band_order by flow depth (longest path along forward band edges). */
    {
        int *bdepth = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        int *bpos = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        int *sorted_bo = (int *)calloc((size_t)(band_count + 1), sizeof(int));
        int k;
        if (!bdepth || !bpos || !sorted_bo) {
            free(bdepth); free(bpos); free(sorted_bo);
            goto oom;
        }
        for (k = 0; k < band_count; k++) {
            band_order[k] = k;
            bpos[k] = k;
        }
        for (k = 0; k < band_count; k++) {
            int u = band_order[k];
            for (i = 0; i < diag->edge_count; i++) {
                const diag_edge *e = &diag->edges[i];
                int ub = e->from_group >= 0 ? band_index_of_group(bands, band_count, root_subgraph(diag, e->from_group))
                                             : (e->from >= 0 && e->from < n ? band_of_node[e->from] : -1);
                int vb = e->to_group >= 0 ? band_index_of_group(bands, band_count, root_subgraph(diag, e->to_group))
                                           : (e->to >= 0 && e->to < n ? band_of_node[e->to] : -1);
                if (ub == u && vb >= 0 && ub != vb && bpos[vb] > bpos[u] && bdepth[vb] < bdepth[u] + 1)
                    bdepth[vb] = bdepth[u] + 1;
            }
        }
        for (k = 0; k < band_count; k++) sorted_bo[k] = k;
        for (k = 1; k < band_count; k++) {
            int key = sorted_bo[k], bj = k - 1;
            while (bj >= 0) {
                int a = sorted_bo[bj];
                int sa = bands[a].sub_idx < 0 ? 100000 : bands[a].sub_idx;
                int sk = bands[key].sub_idx < 0 ? 100000 : bands[key].sub_idx;
                if (bdepth[a] < bdepth[key]) break;
                if (bdepth[a] == bdepth[key] && sa <= sk) break;
                sorted_bo[bj + 1] = a;
                bj--;
            }
            sorted_bo[bj + 1] = key;
        }
        for (k = 0; k < band_count; k++) band_order[k] = sorted_bo[k];
        free(bdepth); free(bpos); free(sorted_bo);
    }

    /* Pack at most two bands per horizontal row by topological band order. */
    {
        const double row_budget = 1200.0, row_h_gap = 44.0;
        int cur_r = -1, idx;
        for (idx = 0; idx < band_count; idx++) {
            int bidx = band_order[idx];
            double cur_w = 0.0;
            int start_new = 0;
            if (cur_r < 0 || row_count[cur_r] >= 2) start_new = 1;
            if (!start_new) {
                cur_w = row_count[cur_r] * row_h_gap;
                for (j = 0; j < band_count; j++) {
                    if (row_of_band[j] == cur_r) cur_w += bands[j].w;
                }
                if (cur_w + row_h_gap + bands[bidx].w > row_budget) start_new = 1;
            }
            if (start_new) {
                cur_r = row_total++;
                row_start[cur_r] = idx;
                row_count[cur_r] = 1;
                row_of_band[bidx] = cur_r;
            } else {
                row_count[cur_r]++;
                row_of_band[bidx] = cur_r;
            }
        }
        {
            double *row_w = (double *)calloc((size_t)(row_total ? row_total : 1), sizeof(double));
            double *row_h = (double *)calloc((size_t)(row_total ? row_total : 1), sizeof(double));
            double max_row_w = 0.0, top = 20.0;
            int r;
            if (!row_w || !row_h) { free(row_w); free(row_h); goto oom; }
            for (r = 0; r < row_total; r++) {
                int cnt = row_count[r];
                for (j = 0; j < band_count; j++) {
                    int bj = band_order[j];
                    if (row_of_band[bj] != r) continue;
                    row_w[r] += bands[bj].w;
                    if (bands[bj].h > row_h[r]) row_h[r] = bands[bj].h;
                }
                if (cnt > 1) row_w[r] += (cnt - 1) * row_h_gap;
                if (row_w[r] > max_row_w) max_row_w = row_w[r];
            }
            for (r = 0; r < row_total; r++) {
                double x = (max_row_w - row_w[r]) * 0.5;
                for (j = 0; j < band_count; j++) {
                    int bj = band_order[j];
                    if (row_of_band[bj] != r) continue;
                    band_bx[bj] = x;
                    band_by[bj] = top;
                    x += bands[bj].w + row_h_gap;
                }
                top += row_h[r] + 108.0;
            }
            free(row_w); free(row_h);
        }
    }

    /* Cross-axis barycenter alignment of whole bands + horizontal non-overlap. */
    {
        int pass, p;
        for (pass = 0; pass < 22; pass++) {
            double *shift = (double *)calloc((size_t)band_count, sizeof(double));
            if (!shift) break;
            for (b = 0; b < band_count; b++) {
                double sum = 0.0, wsum = 0.0;
                for (i = 0; i < diag->edge_count; i++) {
                    const diag_edge *e = &diag->edges[i];
                    int ub = e->from_group >= 0 ? band_index_of_group(bands, band_count, root_subgraph(diag, e->from_group))
                                                : (e->from >= 0 ? band_of_node[e->from] : -1);
                    int vb = e->to_group >= 0 ? band_index_of_group(bands, band_count, root_subgraph(diag, e->to_group))
                                              : (e->to >= 0 ? band_of_node[e->to] : -1);
                    if (ub == b && vb != b && vb >= 0) {
                        double vc = 0.0;
                        if (e->to_group >= 0) {
                            vc = band_bx[vb] + bands[vb].w * 0.5;
                        } else {
                            vc = band_bx[vb] + node_boxes[e->to]->x + node_boxes[e->to]->w * 0.5;
                        }
                        sum += vc; wsum += 1.0;
                    } else if (vb == b && ub != b && ub >= 0) {
                        double uc = 0.0;
                        if (e->from_group >= 0) uc = band_bx[ub] + bands[ub].w * 0.5;
                        else uc = band_bx[ub] + node_boxes[e->from]->x + node_boxes[e->from]->w * 0.5;
                        sum += uc; wsum += 1.0;
                    }
                }
                if (wsum > 0.0) {
                    double target = sum / wsum;
                    double bc = band_bx[b] + bands[b].w * 0.5;
                    double dx = (target - bc) * 0.16;
                    if (dx > 28.0) dx = 28.0;
                    if (dx < -28.0) dx = -28.0;
                    shift[b] = dx;
                }
            }
            for (b = 0; b < band_count; b++) band_bx[b] += shift[b];
            free(shift);
            /* Resolve horizontal overlaps of bands with overlapping flow spans. */
            for (p = 0; p < 4; p++) {
                int a1, a2;
                for (a1 = 0; a1 < band_count; a1++) {
                    for (a2 = a1 + 1; a2 < band_count; a2++) {
                        double min_gap = 46.0;
                        if (band_by[a1] < band_by[a2] + bands[a2].h - 6.0 &&
                            band_by[a2] < band_by[a1] + bands[a1].h - 6.0) {
                            double r1 = band_bx[a1] + bands[a1].w, r2 = band_bx[a2] + bands[a2].w;
                            double l1 = band_bx[a1], l2 = band_bx[a2];
                            if (r1 + min_gap > l2 && r2 + min_gap > l1) {
                                double overlap;
                                if (l1 + bands[a1].w * 0.5 <= l2 + bands[a2].w * 0.5) {
                                    overlap = (r1 + min_gap) - l2;
                                    band_bx[a1] -= overlap * 0.5;
                                    band_bx[a2] += overlap * 0.5;
                                } else {
                                    overlap = (r2 + min_gap) - l1;
                                    band_bx[a2] -= overlap * 0.5;
                                    band_bx[a1] += overlap * 0.5;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    /* Materialize group boxes (frames under everything), then node boxes. */
    for (b = 0; b < band_count; b++) {
        if (bands[b].sub_idx >= 0) {
            int sg = bands[b].sub_idx;
            const char *title = diag->subgraphs[sg].label[0] ? diag->subgraphs[sg].label
                                                            : diag->subgraphs[sg].id;
            yamd_box *gb = diagram_box(YAMD_BOX_DIAGRAM_GROUP, title, bands[b].w, bands[b].h);
            if (!gb) goto oom;
            gb->x = band_bx[b];
            gb->y = band_by[b];
            gb->size = 13.0;
            diagram_set_alt(gb, diag->subgraphs[sg].id);
            yamd_box_append(canvas, gb);
            sub_group_boxes[sg] = gb;
            if (group_box_count < ns) all_group_boxes[group_box_count++] = gb;
        }
    }
    /* Nested subgraph frames (inside their root band). */
    for (i = 0; i < ns; i++) {
        double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30;
        int cnt = 0, j2;
        const char *title;
        yamd_box *gb;
        if (diag->subgraphs[i].parent < 0) continue;
        for (j2 = 0; j2 < n; j2++) {
            if (node_boxes[j2] && diag->nodes[j2].owner_sub >= 0 &&
                sub_is_descendant_of(diag, diag->nodes[j2].owner_sub, i)) {
                yamd_box *nb = node_boxes[j2];
                double rx = nb->x + band_bx[band_of_node[j2]], ry = nb->y + band_by[band_of_node[j2]];
                if (rx < minx) minx = rx;
                if (ry < miny) miny = ry;
                if (rx + nb->w > maxx) maxx = rx + nb->w;
                if (ry + nb->h > maxy) maxy = ry + nb->h;
                cnt++;
            }
        }
        if (cnt <= 0) continue;
        title = diag->subgraphs[i].label[0] ? diag->subgraphs[i].label : diag->subgraphs[i].id;
        gb = diagram_box(YAMD_BOX_DIAGRAM_GROUP, title, (maxx - minx) + 28.0, (maxy - miny) + 44.0);
        if (!gb) goto oom;
        gb->x = minx - 14.0;
        gb->y = miny - 28.0;
        gb->size = 13.0;
        diagram_set_alt(gb, diag->subgraphs[i].id);
        yamd_box_append(canvas, gb);
        sub_group_boxes[i] = gb;
        if (group_box_count < ns) all_group_boxes[group_box_count++] = gb;
    }
    for (i = 0; i < n; i++) {
        yamd_box *nb = node_boxes[i];
        nb->x += band_bx[band_of_node[i]];
        nb->y += band_by[band_of_node[i]];
        yamd_box_append(canvas, nb);
    }

    /* Normalize origin so outer routing corridors fit around all frames. */
    {
        double minx = 1e30, miny = 1e30, maxx = -1e30, maxy = -1e30;
        yamd_box *it;
        double sx, sy;
        int any_frame = 0;
        for (it = canvas->first_child; it; it = it->next) {
            if (it->type != YAMD_BOX_DIAGRAM_NODE && it->type != YAMD_BOX_DIAGRAM_GROUP) continue;
            any_frame = 1;
            if (it->x < minx) minx = it->x;
            if (it->y < miny) miny = it->y;
        }
        sx = 56.0 - minx;
        sy = 56.0 - miny;
        for (it = canvas->first_child; any_frame && it; it = it->next) {
            if (it->type != YAMD_BOX_DIAGRAM_NODE && it->type != YAMD_BOX_DIAGRAM_GROUP) continue;
            it->x += sx;
            it->y += sy;
            if (it->x + it->w > maxx) maxx = it->x + it->w;
            if (it->y + it->h > maxy) maxy = it->y + it->h;
        }
        /* Malformed flowchart sources can parse with no laid-out node/group
         * boxes at all; never let the empty-extrema sentinel reach canvas w/h. */
        canvas->w = any_frame ? maxx + 56.0 : 112.0;
        canvas->h = any_frame ? maxy + 56.0 : 112.0;
        if (!isfinite(canvas->w) || canvas->w < 1.0) canvas->w = 112.0;
        if (!isfinite(canvas->h) || canvas->h < 1.0) canvas->h = 112.0;
    }

    /* Create edge boxes and run obstacle-free routing + label anchors. */
    edge_boxes = (yamd_box **)calloc((size_t)(diag->edge_count ? diag->edge_count : 1), sizeof(yamd_box *));
    if (!edge_boxes) goto oom;
    for (i = 0; i < diag->edge_count; i++) {
        const diag_edge *e = &diag->edges[i];
        const char *sid = edge_src_id(diag, e);
        const char *did = edge_dst_id(diag, e);
        size_t sl = strlen(sid), dl = strlen(did);
        char *ids = (char *)malloc(sl + dl + 3u);
        yamd_box *edge;
        if (!ids || !sid[0] || !did[0]) { free(ids); continue; }
        memcpy(ids, sid, sl);
        ids[sl] = '-';
        ids[sl + 1] = '>';
        memcpy(ids + sl + 2, did, dl + 1);
        edge = diagram_box(YAMD_BOX_DIAGRAM_EDGE, e->label ? e->label : "", 0.0, 0.0);
        if (edge) {
            edge->size = 12.0;
            edge->style = e->style | YAMD_DIAG_EDGE_ENHANCED;
            diagram_set_alt(edge, ids);
            yamd_box_append(canvas, edge);
            edge_boxes[i] = edge;
        }
        free(ids);
    }
    route_enhanced_edges(diag, canvas, node_boxes, n, all_group_boxes, group_box_count,
                         edge_boxes, diag->edge_count);
    free(edge_boxes);
    edge_boxes = NULL;
    /* Update canvas extents if outer routes extend beyond box extents. */
    {
        yamd_box *it;
        double maxx = canvas->w > 56.0 ? canvas->w - 56.0 : 0.0;
        double maxy = canvas->h > 56.0 ? canvas->h - 56.0 : 0.0;
        for (it = canvas->first_child; it; it = it->next) {
            int k;
            if (it->route_count < 2 || !it->route) continue;
            for (k = 0; k < it->route_count; k++) {
                double rx = it->route[k * 2], ry = it->route[k * 2 + 1];
                if (rx > maxx) maxx = rx;
                if (ry > maxy) maxy = ry;
            }
        }
        for (it = canvas->first_child; it; it = it->next) {
            if (it->type == YAMD_BOX_DIAGRAM_EDGE && it->has_label_pos) {
                double mw = 0.0, lh = 16.8; int lns = 1, l2;
                if (it->text && it->text[0]) {
                    label_metrics(it->text, 12.0, &mw, &lns);
                    lh = (double)lns * 16.8 + 6.0;
                    for (l2 = 0; it->text[l2]; l2++) if (it->text[l2] == '\n') lh += 16.8;
                    if (it->label_x + mw * 0.5 + 20.0 > maxx) maxx = it->label_x + mw * 0.5 + 20.0;
                    if (it->label_y + lh * 0.5 + 20.0 > maxy) maxy = it->label_y + lh * 0.5 + 20.0;
                }
            }
        }
        canvas->w = maxx + 36.0;
        canvas->h = maxy + 36.0;
    }
    (void)sub_group_boxes;

    for (b = 0; b < band_count; b++) free(bands[b].nodes);
    free(band_of_node); free(band_order); free(bands);
    free(node_boxes); free(sub_group_boxes); free(all_group_boxes);
    free(band_bx); free(band_by);
    free(row_of_band); free(row_start); free(row_count);
    free(edge_boxes);
    return canvas;

oom:
    if (bands) {
        for (b = 0; b < band_count; b++) free(bands[b].nodes);
    }
    if (node_boxes) {
        for (i = 0; i < n; i++) {
            /* node_boxes[i] are owned by canvas once appended. */
            if (node_boxes[i]) {
                int on_canvas = 0;
                yamd_box *it;
                for (it = canvas->first_child; it; it = it->next) if (it == node_boxes[i]) on_canvas = 1;
                if (!on_canvas) yamd_box_free(node_boxes[i]);
            }
        }
    }
    free(band_of_node); free(band_order); free(bands);
    free(node_boxes); free(sub_group_boxes); free(all_group_boxes);
    free(band_bx); free(band_by);
    free(row_of_band); free(row_start); free(row_count);
    free(edge_boxes);
    yamd_box_free(canvas);
    return NULL;
}

static yamd_box *layout_flow(yamd_diag *diag) {
    yamd_box *canvas = yamd_box_new(YAMD_BOX_CANVAS);
    if (diag->enhanced_flow) {
        yamd_box_free(canvas);
        return layout_flow_enhanced(diag);
    }
    int *layer_count = NULL;
    int *layer_index = NULL;
    int max_layer = 0;
    int i;
    double width = 0.0, height = 0.0;
    if (!canvas) return NULL;
    compute_layers(diag);
    for (i = 0; i < diag->node_count; i++) {
        if (diag->nodes[i].layer > max_layer) max_layer = diag->nodes[i].layer;
    }
    if (diag->node_count < 0) {
        yamd_box_free(canvas);
        return NULL;
    }
    {
        size_t node_count = (size_t)diag->node_count;
        layer_count = (int *)calloc((size_t)max_layer + 1u, sizeof *layer_count);
        layer_index = (int *)calloc(node_count ? node_count : 1u, sizeof *layer_index);
    }
    if (!layer_count || !layer_index) {
        free(layer_count);
        free(layer_index);
        yamd_box_free(canvas);
        return NULL;
    }
    for (i = 0; i < diag->node_count; i++) {
        int layer = diag->nodes[i].layer;
        layer_index[i] = layer_count[layer]++;
    }
    for (i = 0; i < diag->node_count; i++) {
        yamd_box *node;
        double x, y;
        node = diagram_box(YAMD_BOX_DIAGRAM_NODE,
                           diag->nodes[i].label[0] ? diag->nodes[i].label : diag->nodes[i].id,
                           100.0, 36.0);
        if (!node) continue;
        diagram_set_alt(node, diag->nodes[i].id);
        node->shape = diag->nodes[i].shape;
        if (diag->left_to_right) {
            x = diag->nodes[i].layer * 180.0;
            y = layer_index[i] * 80.0;
        } else {
            x = layer_index[i] * 140.0;
            y = diag->nodes[i].layer * 90.0;
        }
        node->x = x;
        node->y = y;
        yamd_box_append(canvas, node);
        if (x + node->w > width) width = x + node->w;
        if (y + node->h > height) height = y + node->h;
    }
    for (i = 0; i < diag->edge_count; i++) {
        char ids[256];
        yamd_box *edge;
        int from = diag->edges[i].from;
        int to = diag->edges[i].to;
        if (from < 0 || from >= diag->node_count || to < 0 || to >= diag->node_count) continue;
        snprintf(ids, sizeof ids, "%s->%s", diag->nodes[from].id, diag->nodes[to].id);
        edge = diagram_box(YAMD_BOX_DIAGRAM_EDGE,
                           diag->edges[i].label ? diag->edges[i].label : "", 0.0, 0.0);
        if (!edge) continue;
        diagram_set_alt(edge, ids);
        edge->size = 12.0;
        edge->x = (diag->nodes[from].layer * 180.0 + diag->nodes[to].layer * 180.0) / 2.0;
        edge->y = (diag->nodes[from].layer * 90.0 + diag->nodes[to].layer * 90.0) / 2.0;
        yamd_box_append(canvas, edge);
    }
    canvas->w = width + 20.0;
    canvas->h = height + 20.0;
    free(layer_count);
    free(layer_index);
    return canvas;
}

static yamd_box *layout_sequence(yamd_diag *diag) {
    yamd_box *canvas = yamd_box_new(YAMD_BOX_CANVAS);
    int i;
    double width = 0.0, height = 0.0;
    if (!canvas) return NULL;
    for (i = 0; i < diag->actor_count; i++) {
        yamd_box *actor = diagram_box(YAMD_BOX_DIAGRAM_ACTOR,
                                      diag->actors[i].label[0] ? diag->actors[i].label
                                                               : diag->actors[i].id,
                                      120.0, 28.0);
        if (!actor) continue;
        diagram_set_alt(actor, diag->actors[i].id);
        actor->x = i * 160.0;
        actor->y = 0.0;
        yamd_box_append(canvas, actor);
        if (actor->x + actor->w > width) width = actor->x + actor->w;
    }
    for (i = 0; i < diag->message_count; i++) {
        char label[512];
        yamd_box *msg;
        int from = diag->messages[i].from;
        int to = diag->messages[i].to;
        double x = (from < to ? from : to) * 160.0 + 40.0;
        double w = (from > to ? from - to : to - from) * 160.0;
        if (from == to) {
            /* A self message loops to the right of its actor; the label sits
             * beside the loop so the canvas reserves that width. */
            x = (double)from * 160.0 + 120.0 + 28.0;
            w = 120.0;
        }
        snprintf(label, sizeof label, "%s->%s", diag->actors[from].id, diag->actors[to].id);
        if (diag->messages[i].number > 0) {
            char numbered[512];
            if (diag->messages[i].text && diag->messages[i].text[0])
                snprintf(numbered, sizeof numbered, "%d. %s", diag->messages[i].number,
                         diag->messages[i].text);
            else
                snprintf(numbered, sizeof numbered, "%d.", diag->messages[i].number);
            msg = diagram_box(YAMD_BOX_DIAGRAM_MESSAGE, numbered, w, 24.0);
        } else {
            msg = diagram_box(YAMD_BOX_DIAGRAM_MESSAGE, diag->messages[i].text, w, 24.0);
        }
        if (!msg) continue;
        diagram_set_alt(msg, label);
        msg->x = x;
        msg->y = 50.0 + i * 40.0;
        yamd_box_append(canvas, msg);
        if (msg->y + msg->h > height) height = msg->y + msg->h;
        if (msg->x + msg->w > width) width = msg->x + msg->w;
    }
    for (i = 0; i < diag->activation_count; i++) {
        int actor = diag->activations[i].actor;
        int start = diag->activations[i].start;
        int end = diag->activations[i].end;
        double top, bottom;
        yamd_box *bar;
        if (actor < 0 || actor >= diag->actor_count) continue;
        if (start < 0) start = 0;
        if (end < start) end = start;
        if (end > start) {
            top = 50.0 + start * 40.0 - 8.0;
            bottom = 50.0 + (end - 1) * 40.0 + 32.0;
        } else {
            top = 50.0 + start * 40.0;
            bottom = top + 24.0;
        }
        bar = diagram_box(YAMD_BOX_DIAGRAM_ACTIVATION, "", 8.0, bottom - top);
        if (!bar) continue;
        diagram_set_alt(bar, diag->actors[actor].id);
        bar->x = (double)actor * 160.0 + 60.0 - 4.0 + (double)diag->activations[i].level * 8.0;
        bar->y = top;
        yamd_box_append(canvas, bar);
        if (bottom > height) height = bottom;
    }
    canvas->w = width + 20.0;
    canvas->h = height + 20.0;
    return canvas;
}

/* FR-DIA-004 shared layout: deterministic grid in declaration order (up to 3
 * columns). Every node box uses the same width/height and the column pitch
 * exceeds node_w by 80pt (pitch_x >= 200) and row pitch is 90pt, so boxes never
 * overlap. Edge boxes carry `text` = edge label and `alt` = "src_id->dst_id",
 * matching what render.c, visual_svg.c and pdf.c expect. */
static int format_node_value(double value, char *buf, size_t cap) {
    int n;
    if (!buf || cap == 0) return 0;
    n = snprintf(buf, cap, "%.15g", value);
    if (n < 0) {
        buf[0] = '\0';
        return 0;
    }
    if ((size_t)n >= cap) n = (int)cap - 1;
    return n;
}

static char *pie_layout_text(const char *base, double value) {
    char valbuf[64];
    int vn;
    size_t blen, len;
    char *out;
    if (!base) base = "";
    vn = format_node_value(value, valbuf, sizeof valbuf);
    blen = strlen(base);
    len = blen + (size_t)vn + 4u; /* space + '(' + digits + ')' + NUL */
    out = (char *)malloc(len);
    if (!out) return NULL;
    if (blen) memcpy(out, base, blen);
    out[blen] = ' ';
    out[blen + 1u] = '(';
    if (vn > 0) memcpy(out + blen + 2u, valbuf, (size_t)vn);
    out[blen + 2u + (size_t)vn] = ')';
    out[len - 1u] = '\0';
    return out;
}

static yamd_box *layout_grid(const yamd_diag *diag) {
    yamd_box *canvas;
    int i, cols;
    double node_w = 120.0, max_text_w = 0.0, pitch_x, pitch_y = 90.0, node_h = 40.0;
    double max_right = 0.0, max_bottom = 0.0;
    canvas = yamd_box_new(YAMD_BOX_CANVAS);
    if (!canvas) return NULL;
    cols = diag->node_count < 3 ? diag->node_count : 3;
    if (cols < 1) cols = 1;
    for (i = 0; i < diag->node_count; i++) {
        const char *id = diag->nodes[i].id ? diag->nodes[i].id : "";
        const char *label = diag->nodes[i].label;
        const char *base = (label && label[0]) ? label : id;
        double tw;
        if (diag->sub_kind == YAMD_DIAG_SUB_PIE) {
            char valbuf[64];
            (void)format_node_value(diag->nodes[i].value, valbuf, sizeof valbuf);
            tw = yamd_box_text_width(base) + yamd_box_text_width(" (") +
                 yamd_box_text_width(valbuf) + yamd_box_text_width(")");
        } else {
            tw = yamd_box_text_width(base);
        }
        if (tw > max_text_w) max_text_w = tw;
    }
    if (max_text_w + 32.0 > node_w) node_w = max_text_w + 32.0;
    pitch_x = node_w + 80.0;
    for (i = 0; i < diag->node_count; i++) {
        const char *id = diag->nodes[i].id ? diag->nodes[i].id : "";
        const char *label = diag->nodes[i].label;
        const char *base = (label && label[0]) ? label : id;
        char *pie_text = NULL;
        const char *text = base;
        yamd_box *node;
        double x = 20.0 + (double)(i % cols) * pitch_x;
        double y = 20.0 + (double)(i / cols) * pitch_y;
        if (diag->sub_kind == YAMD_DIAG_SUB_PIE) {
            pie_text = pie_layout_text(base, diag->nodes[i].value);
            if (!pie_text) {
                yamd_box_free(canvas);
                return NULL;
            }
            text = pie_text;
        }
        node = diagram_box(YAMD_BOX_DIAGRAM_NODE, text, node_w, node_h);
        free(pie_text);
        if (!node) {
            yamd_box_free(canvas);
            return NULL;
        }
        diagram_set_alt(node, id);
        if (!node->alt) {
            yamd_box_free(node);
            yamd_box_free(canvas);
            return NULL;
        }
        node->x = x;
        node->y = y;
        yamd_box_append(canvas, node);
        if (x + node->w > max_right) max_right = x + node->w;
        if (y + node->h > max_bottom) max_bottom = y + node->h;
    }
    for (i = 0; i < diag->edge_count; i++) {
        int from = diag->edges[i].from;
        int to = diag->edges[i].to;
        size_t flen, tlen, total;
        const char *label;
        yamd_box *edge;
        double fx, fy, tx, ty;
        if (from < 0 || from >= diag->node_count || to < 0 || to >= diag->node_count) continue;
        label = diag->edges[i].label ? diag->edges[i].label : "";
        edge = diagram_box(YAMD_BOX_DIAGRAM_EDGE, label, 0.0, 0.0);
        if (!edge) {
            yamd_box_free(canvas);
            return NULL;
        }
        flen = strlen(diag->nodes[from].id);
        tlen = strlen(diag->nodes[to].id);
        total = flen + tlen + 3u;
        edge->alt = (char *)malloc(total);
        if (!edge->alt) {
            yamd_box_free(edge);
            yamd_box_free(canvas);
            return NULL;
        }
        if (flen) memcpy(edge->alt, diag->nodes[from].id, flen);
        edge->alt[flen] = '-';
        edge->alt[flen + 1u] = '>';
        if (tlen) memcpy(edge->alt + flen + 2u, diag->nodes[to].id, tlen);
        edge->alt[total - 1u] = '\0';
        edge->size = 12.0;
        fx = 20.0 + (double)(from % cols) * pitch_x + node_w * 0.5;
        fy = 20.0 + (double)(from / cols) * pitch_y + node_h * 0.5;
        tx = 20.0 + (double)(to % cols) * pitch_x + node_w * 0.5;
        ty = 20.0 + (double)(to / cols) * pitch_y + node_h * 0.5;
        edge->x = (fx + tx) * 0.5;
        edge->y = (fy + ty) * 0.5;
        yamd_box_append(canvas, edge);
    }
    canvas->w = diag->node_count > 0 ? max_right + 20.0 : 160.0;
    canvas->h = diag->node_count > 0 ? max_bottom + 20.0 : 80.0;
    return canvas;
}

yamd_box *yamd_diag_layout(const yamd_diag *diag) {
    if (!diag) return NULL;
    if (diag->sub_kind != YAMD_DIAG_SUB_NONE) return layout_grid(diag);
    if (diag->kind == YAMD_DIAG_SEQUENCE) return layout_sequence((yamd_diag *)diag);
    return layout_flow((yamd_diag *)diag);
}
