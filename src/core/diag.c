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
} diag_node;

typedef struct diag_edge {
    int from;
    int to;
    char *label;
} diag_edge;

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
    yamd_diag_subtype sub_kind; /* FR-DIA-004; SUB_NONE for flow and sequence */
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
    return diag->node_count++;
}

/* Only valid node indices in [0, node_count) are accepted and label is always
 * duplicated (never NULL) before the edge is committed. */
static int add_edge(yamd_diag *diag, int from, int to, const char *label, size_t label_len) {
    char *label_copy;
    if (!diag || from < 0 || to < 0 || from >= diag->node_count || to >= diag->node_count)
        return 0;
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
    diag->edges[diag->edge_count].from = from;
    diag->edges[diag->edge_count].to = to;
    diag->edges[diag->edge_count].label = label_copy;
    diag->edge_count++;
    return 1;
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

/* Reads `ID[Label]`, `ID(Label)`, `ID{Label}` or a bare ID. */
static size_t parse_node_token(const char *s, size_t len, size_t start, char **id,
                               char **label) {
    size_t i = start;
    size_t id_start, id_end;
    size_t label_start = 0, label_end = 0;
    char close = 0;
    while (i < len && s[i] == ' ') i++;
    id_start = i;
    while (i < len && s[i] != '[' && s[i] != '(' && s[i] != '{' && s[i] != ' ' &&
           s[i] != '\t' && s[i] != '-' && s[i] != ':') {
        i++;
    }
    id_end = i;
    if (id_end == id_start) return start;
    if (i < len && (s[i] == '[' || s[i] == '(' || s[i] == '{')) {
        close = s[i] == '[' ? ']' : (s[i] == '(' ? ')' : '}');
        i++;
        label_start = i;
        while (i < len && s[i] != close) i++;
        label_end = i;
        if (i < len) i++;
    }
    *id = diag_strndup(s + id_start, id_end - id_start);
    *label = diag_strndup(s + label_start, label_end > label_start ? label_end - label_start : 0);
    return i;
}

static int find_arrow(const char *s, size_t len, size_t start, size_t *pos, size_t *width) {
    size_t i;
    for (i = start; i + 1 < len; i++) {
        if (s[i] == '-' && s[i + 1] == '>') {
            *pos = i;
            *width = 2;
            return 1;
        }
        if (s[i] == '-' && s[i + 1] == '-' && i + 2 < len && s[i + 2] == '>') {
            *pos = i;
            *width = 3;
            return 1;
        }
    }
    return 0;
}

static void parse_flow_line(yamd_diag *diag, const char *s, size_t len) {
    size_t pos = 0;
    size_t arrow_pos, arrow_width;
    char *left_id = NULL, *left_label = NULL;
    size_t used;
    trim_span(s, &pos, &len);
    if (pos >= len) return;
    if (s[pos] == '%' && pos + 1 < len && s[pos + 1] == '%') return;
    while (pos < len && s[pos] == ' ') pos++;
    if (ci_prefix(s + pos, len - pos, "graph ") || ci_prefix(s + pos, len - pos, "flowchart ")) {
        if (mem_contains(s + pos, len - pos, "LR") || mem_contains(s + pos, len - pos, "RL")) {
            diag->left_to_right = 1;
        }
        return;
    }
    if (ci_prefix(s + pos, len - pos, "style ") || ci_prefix(s + pos, len - pos, "classdef ") ||
        ci_prefix(s + pos, len - pos, "class ") || ci_prefix(s + pos, len - pos, "linkstyle ") ||
        ci_prefix(s + pos, len - pos, "subgraph") || ci_prefix(s + pos, len - pos, "end") ||
        ci_prefix(s + pos, len - pos, "click ")) {
        return;
    }
    used = parse_node_token(s, len, pos, &left_id, &left_label);
    if (!left_id) return;
    pos = used;
    if (!find_arrow(s, len, pos, &arrow_pos, &arrow_width)) {
        add_node(diag, left_id, strlen(left_id), left_label ? left_label : "",
                 left_label ? strlen(left_label) : 0);
        free(left_id);
        free(left_label);
        return;
    }
    for (;;) {
        char *right_id = NULL, *right_label = NULL;
        size_t edge_label_start = 0, edge_label_len = 0;
        int left, right;
        pos = arrow_pos + arrow_width;
        if (pos < len && s[pos] == '|') {
            size_t end = pos + 1;
            while (end < len && s[end] != '|') end++;
            edge_label_start = pos + 1;
            edge_label_len = end > pos + 1 ? end - pos - 1 : 0;
            pos = end < len ? end + 1 : end;
        }
        used = parse_node_token(s, len, pos, &right_id, &right_label);
        if (!right_id) break;
        pos = used;
        left = add_node(diag, left_id, strlen(left_id), left_label ? left_label : "",
                        left_label ? strlen(left_label) : 0);
        right = add_node(diag, right_id, strlen(right_id), right_label ? right_label : "",
                         right_label ? strlen(right_label) : 0);
        add_edge(diag, left, right,
                 edge_label_len ? s + edge_label_start : "", edge_label_len);
        free(left_id);
        free(left_label);
        left_id = right_id;
        left_label = right_label;
        right_id = NULL;
        right_label = NULL;
        if (!find_arrow(s, len, pos, &arrow_pos, &arrow_width)) break;
    }
    free(left_id);
    free(left_label);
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
        size_t i;
        size_t arrow = 0, arrow_len = 0;
        for (i = pos; i + 1 < len; i++) {
            if (s[i] == '-' && s[i + 1] == '>') {
                arrow = i;
                arrow_len = 2;
                if (i + 2 < len && s[i + 2] == '>') arrow_len = 3;
                break;
            }
        }
        if (!arrow) return;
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
    if (diag->kind == YAMD_DIAG_FLOW) compute_layers(diag);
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

static const char *diag_shape_name(int shape) {
    switch (shape) {
    case YAMD_DIAG_SHAPE_ROUND: return "round";
    case YAMD_DIAG_SHAPE_DIAMOND: return "diamond";
    case YAMD_DIAG_SHAPE_PARALLELOGRAM: return "parallelogram";
    case YAMD_DIAG_SHAPE_SUBROUTINE: return "subroutine";
    case YAMD_DIAG_SHAPE_PARALLEL: return "parallel";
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

static yamd_box *layout_flow(yamd_diag *diag) {
    yamd_box *canvas = yamd_box_new(YAMD_BOX_CANVAS);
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
