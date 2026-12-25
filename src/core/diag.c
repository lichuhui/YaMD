#include "core/diag.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct diag_node {
    char *id;
    char *label;
    int layer;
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

static int find_node(const yamd_diag *diag, const char *id) {
    int i;
    for (i = 0; i < diag->node_count; i++) {
        if (strcmp(diag->nodes[i].id, id) == 0) return i;
    }
    return -1;
}

static int add_node(yamd_diag *diag, const char *id, size_t id_len, const char *label,
                    size_t label_len) {
    int index = find_node(diag, id);
    if (index >= 0) {
        if (label_len > 0 && diag->nodes[index].label[0] == '\0') {
            free(diag->nodes[index].label);
            diag->nodes[index].label = diag_strndup(label, label_len);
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
    diag->nodes[diag->node_count].id = diag_strndup(id, id_len);
    diag->nodes[diag->node_count].label = diag_strndup(label, label_len);
    diag->nodes[diag->node_count].layer = -1;
    return diag->node_count++;
}

static int add_edge(yamd_diag *diag, int from, int to, const char *label, size_t label_len) {
    if (diag->edge_count == diag->edge_cap) {
        int next = diag->edge_cap ? diag->edge_cap * 2 : 8;
        diag_edge *grown = (diag_edge *)realloc(diag->edges, (size_t)next * sizeof *grown);
        if (!grown) return 0;
        diag->edges = grown;
        diag->edge_cap = next;
    }
    diag->edges[diag->edge_count].from = from;
    diag->edges[diag->edge_count].to = to;
    diag->edges[diag->edge_count].label = diag_strndup(label, label_len);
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

yamd_diag *yamd_diag_parse(const char *source, size_t len, int hint) {
    yamd_diag *diag = (yamd_diag *)calloc(1, sizeof *diag);
    size_t i = 0;
    int first = 1;
    if (!diag) return NULL;
    diag->kind = hint == 2 ? YAMD_DIAG_SEQUENCE : YAMD_DIAG_FLOW;
    while (i < len) {
        size_t start = i;
        size_t end;
        while (i < len && source[i] != '\n' && source[i] != '\r') i++;
        end = i;
        if (i < len) {
            if (source[i] == '\r' && i + 1 < len && source[i + 1] == '\n') i += 2;
            else i++;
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
    free(diag);
}

yamd_diag_kind yamd_diag_get_kind(const yamd_diag *diag) {
    return diag ? diag->kind : YAMD_DIAG_FLOW;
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

char *yamd_diag_dump(const yamd_diag *diag) {
    diag_buf buf;
    int i;
    memset(&buf, 0, sizeof buf);
    if (!diag) return NULL;
    buf_printf(&buf, diag->kind == YAMD_DIAG_SEQUENCE ? "sequence\n" : "flow %s\n",
               diag->left_to_right ? "LR" : "TD");
    for (i = 0; i < diag->node_count; i++) {
        buf_printf(&buf, "node %s \"%s\" layer=%d\n", diag->nodes[i].id,
                   diag->nodes[i].label, diag->nodes[i].layer);
    }
    for (i = 0; i < diag->edge_count; i++) {
        buf_printf(&buf, "edge %s->%s", diag->nodes[diag->edges[i].from].id,
                   diag->nodes[diag->edges[i].to].id);
        if (diag->edges[i].label[0]) buf_printf(&buf, " \"%s\"", diag->edges[i].label);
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
        layer_index = (int *)calloc(node_count, sizeof *layer_index);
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
        snprintf(ids, sizeof ids, "%s->%s", diag->nodes[from].id, diag->nodes[to].id);
        edge = diagram_box(YAMD_BOX_DIAGRAM_EDGE, diag->edges[i].label, 0.0, 0.0);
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

yamd_box *yamd_diag_layout(const yamd_diag *diag) {
    if (!diag) return NULL;
    if (diag->kind == YAMD_DIAG_SEQUENCE) return layout_sequence((yamd_diag *)diag);
    return layout_flow((yamd_diag *)diag);
}
