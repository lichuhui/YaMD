#include "core/md_link.h"
#include "service/workspace.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ml_buf {
    char *p;
    size_t len;
    size_t cap;
} ml_buf;

static int ml_reserve(ml_buf *b, size_t extra) {
    size_t need = b->len + extra + 1;
    size_t cap;
    char *p;
    if (need <= b->cap) return 1;
    cap = b->cap ? b->cap : 32;
    while (cap < need) cap *= 2;
    p = (char *)realloc(b->p, cap);
    if (!p) return 0;
    b->p = p;
    b->cap = cap;
    return 1;
}

static int ml_putn(ml_buf *b, const char *s, size_t n) {
    if (!ml_reserve(b, n)) return 0;
    if (n) memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = '\0';
    return 1;
}

static int ml_puts(ml_buf *b, const char *s) { return ml_putn(b, s, strlen(s)); }

static int ml_putc(ml_buf *b, char c) { return ml_putn(b, &c, 1); }

static char *ml_done(ml_buf *b) {
    if (!b->p) {
        b->p = (char *)malloc(1);
        if (!b->p) return NULL;
        b->p[0] = '\0';
    }
    return b->p;
}

static void ml_free(ml_buf *b) {
    free(b->p);
    b->p = NULL;
    b->len = b->cap = 0;
}

static char *ml_strdup(const char *s) {
    size_t n = s ? strlen(s) : 0;
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

/* ---- heading plain text and shared slug rule ---- */

static void ml_heading_text(const yamd_md_node *node, ml_buf *out) {
    const yamd_md_node *child;
    if (!node) return;
    if (node->type == YAMD_MD_TEXT || node->type == YAMD_MD_CODE) {
        if (node->literal) (void)ml_putn(out, node->literal, node->literal_len);
        return;
    }
    if (node->type == YAMD_MD_SOFTBREAK || node->type == YAMD_MD_LINEBREAK) {
        (void)ml_putc(out, ' ');
        return;
    }
    if (node->type == YAMD_MD_FOOTNOTE_REF) return;
    for (child = node->first_child; child; child = child->next) ml_heading_text(child, out);
}

/* ASCII letters lowercased, space/tab/hyphen runs folded to one hyphen and
 * trimmed at both ends, bytes >= 0x80 kept verbatim (Chinese), everything else
 * dropped; an empty result becomes "section". Identical to the reference HTML
 * heading id rule. */
char *yamd_md_slug_from_text(const char *text) {
    ml_buf slug = { 0 };
    const unsigned char *p = (const unsigned char *)(text ? text : "");
    for (; *p; p++) {
        unsigned char c = *p;
        if (c >= 0x80) {
            (void)ml_putc(&slug, (char)c);
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            (void)ml_putc(&slug, (char)c);
        } else if (c >= 'A' && c <= 'Z') {
            (void)ml_putc(&slug, (char)(c + ('a' - 'A')));
        } else if (c == ' ' || c == '\t' || c == '-') {
            if (slug.len > 0 && slug.p[slug.len - 1] != '-') (void)ml_putc(&slug, '-');
        }
    }
    while (slug.len > 0 && slug.p[slug.len - 1] == '-') slug.len--;
    if (slug.len == 0) {
        (void)ml_puts(&slug, "section");
    }
    if (slug.p) slug.p[slug.len] = '\0';
    return ml_done(&slug);
}

/* ---- local duplicate-id hash set (strings owned by caller) ---- */

typedef struct ml_id_set {
    const char **slots;
    size_t cap;
    size_t count;
} ml_id_set;

static size_t ml_fnv(const char *s) {
    size_t h = 2166136261u;
    while (*s) {
        h ^= (size_t)(unsigned char)*s++;
        h *= 16777619u;
    }
    return h;
}

static void ml_id_set_free(ml_id_set *set) {
    free(set->slots);
    set->slots = NULL;
    set->cap = set->count = 0;
}

static int ml_id_set_has(const ml_id_set *set, const char *id) {
    size_t mask, at;
    if (!set->cap) return 0;
    mask = set->cap - 1;
    at = ml_fnv(id) & mask;
    while (set->slots[at]) {
        if (strcmp(set->slots[at], id) == 0) return 1;
        at = (at + 1) & mask;
    }
    return 0;
}

static int ml_id_set_add(ml_id_set *set, const char *id) {
    size_t mask, at;
    if (set->count + 1 > set->cap / 2) {
        size_t ncap = set->cap ? set->cap * 2 : 64;
        const char **ns = (const char **)calloc(ncap, sizeof *ns);
        size_t i;
        if (!ns) return 0;
        for (i = 0; i < set->cap; i++) {
            if (!set->slots[i]) continue;
            at = ml_fnv(set->slots[i]) & (ncap - 1);
            while (ns[at]) at = (at + 1) & (ncap - 1);
            ns[at] = set->slots[i];
        }
        free(set->slots);
        set->slots = ns;
        set->cap = ncap;
    }
    mask = set->cap - 1;
    at = ml_fnv(id) & mask;
    while (set->slots[at]) {
        if (strcmp(set->slots[at], id) == 0) return 0;
        at = (at + 1) & mask;
    }
    set->slots[at] = id;
    set->count++;
    return 1;
}

/* ---- heading anchor collection ---- */

typedef struct ml_heads {
    const yamd_md_node **items;
    size_t count;
    size_t cap;
} ml_heads;

static int ml_collect_heads(const yamd_md_node *node, ml_heads *out) {
    const yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_HEADING) {
            if (out->count == out->cap) {
                size_t ncap = out->cap ? out->cap * 2 : 16;
                const yamd_md_node **p =
                    (const yamd_md_node **)realloc((void *)out->items, ncap * sizeof *p);
                if (!p) return 0;
                out->items = p;
                out->cap = ncap;
            }
            out->items[out->count++] = child;
        } else if (child->type == YAMD_MD_BLOCK_QUOTE || child->type == YAMD_MD_LIST ||
                   child->type == YAMD_MD_ITEM) {
            if (!ml_collect_heads(child, out)) return 0;
        }
    }
    return 1;
}

void yamd_md_anchor_list_free(yamd_md_anchor_list *list) {
    size_t i;
    if (!list) return;
    for (i = 0; i < list->count; i++) {
        free(list->items[i].title);
        free(list->items[i].anchor_id);
    }
    free(list->items);
    memset(list, 0, sizeof *list);
}

int yamd_md_heading_anchors_build(yamd_md_document *md, const char *src, size_t src_len,
                                  yamd_md_anchor_list *out) {
    ml_heads heads = { 0 };
    ml_id_set used = { 0 };
    size_t i;
    const char *text = src;
    size_t text_len = src_len;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!md || !yamd_md_root(md)) return 1;
    yamd_md_settle(md);
    if (!text || !text_len) text = yamd_md_source(md, &text_len);
    if (!ml_collect_heads(yamd_md_root(md), &heads)) {
        free((void *)heads.items);
        return 0;
    }
    if (heads.count) {
        out->items = (yamd_md_anchor_entry *)calloc(heads.count, sizeof *out->items);
        if (!out->items) {
            free((void *)heads.items);
            return 0;
        }
    }
    out->cap = out->count = heads.count;
    for (i = 0; i < heads.count; i++) {
        const yamd_md_node *node = heads.items[i];
        yamd_md_anchor_entry *e = &out->items[i];
        ml_buf plain = { 0 };
        char *base;
        char *id = NULL;
        int suffix = 0;
        (void)yamd_md_ensure_inlines(md, (yamd_md_node *)node);
        ml_heading_text(node, &plain);
        e->title = plain.p ? plain.p : ml_strdup("");
        plain.p = NULL;
        if (!e->title) goto oom;
        base = yamd_md_slug_from_text(e->title);
        if (!base) goto oom;
        for (suffix = 0;; suffix++) {
            ml_buf cand = { 0 };
            int ok = ml_puts(&cand, base);
            if (ok && suffix > 0) {
                char num[32];
                int n = snprintf(num, sizeof num, "-%d", suffix);
                ok = n > 0 && ml_putn(&cand, num, (size_t)n);
            }
            if (!ok) {
                ml_free(&cand);
                free(base);
                goto oom;
            }
            if (!ml_id_set_has(&used, cand.p)) {
                id = ml_done(&cand);
                if (!id || !ml_id_set_add(&used, id)) {
                    free(id);
                    id = NULL;
                    free(base);
                    goto oom;
                }
                break;
            }
            ml_free(&cand);
        }
        free(base);
        e->anchor_id = id;
        e->level = node->level;
        {
            size_t line = node->start;
            if (line > text_len) line = text_len;
            while (line > 0 && text && text[line - 1] != '\n') line--;
            e->start = line;
            e->content_offset = line;
        }
    }
    free((void *)heads.items);
    ml_id_set_free(&used);
    return 1;
oom:
    free((void *)heads.items);
    ml_id_set_free(&used);
    yamd_md_anchor_list_free(out);
    return 0;
}

/* ---- percent and link helpers ---- */

static int ml_hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int yamd_md_percent_decode(const char *in, size_t len, char **out) {
    char *res;
    size_t i, n = 0;
    if (!out) return 0;
    *out = NULL;
    if (!in) len = 0;
    res = (char *)malloc(len + 1);
    if (!res) return 0;
    for (i = 0; i < len; i++) {
        if (in[i] == '%' && i + 2 < len) {
            int hi = ml_hexval((unsigned char)in[i + 1]);
            int lo = ml_hexval((unsigned char)in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                res[n++] = (char)((hi << 4) | lo);
                i += 2;
                continue;
            }
        }
        res[n++] = in[i];
    }
    res[n] = '\0';
    *out = res;
    return 1;
}

char *yamd_md_link_escape_label(const char *label) {
    ml_buf b = { 0 };
    const char *p = label ? label : "";
    for (; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\\') {
            if (!ml_puts(&b, "\\\\")) goto fail;
        } else if (c == '[' || c == ']') {
            if (!ml_putc(&b, '\\') || !ml_putc(&b, (char)c)) goto fail;
        } else if (c == '\r' || c == '\n' || c < 0x20) {
            if (!ml_putc(&b, ' ')) goto fail;
        } else if (!ml_putc(&b, (char)c)) {
            goto fail;
        }
    }
    return ml_done(&b);
fail:
    ml_free(&b);
    return NULL;
}

static int ml_dest_keep(unsigned char c) {
    if (c >= 0x80) return 1;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return 1;
    return c == '/' || c == '-' || c == '.' || c == '_' || c == '~';
}

char *yamd_md_link_encode_dest_path(const char *path_utf8) {
    static const char hex[] = "0123456789ABCDEF";
    ml_buf b = { 0 };
    const unsigned char *p = (const unsigned char *)(path_utf8 ? path_utf8 : "");
    for (; *p; p++) {
        unsigned char c = *p;
        if (ml_dest_keep(c)) {
            if (!ml_putc(&b, (char)c)) goto fail;
        } else {
            char enc[3];
            enc[0] = '%';
            enc[1] = hex[c >> 4];
            enc[2] = hex[c & 15];
            if (!ml_putn(&b, enc, 3)) goto fail;
        }
    }
    return ml_done(&b);
fail:
    ml_free(&b);
    return NULL;
}

char *yamd_md_link_format(const char *label, const char *encoded_dest_or_null,
                          const char *raw_anchor_or_null) {
    ml_buf b = { 0 };
    char *esc = yamd_md_link_escape_label(label);
    char *enc_anchor = NULL;
    const char *dest = encoded_dest_or_null ? encoded_dest_or_null : "";
    int ok = 1;
    if (!esc) return NULL;
    if (raw_anchor_or_null && raw_anchor_or_null[0]) {
        enc_anchor = yamd_md_link_encode_dest_path(raw_anchor_or_null);
        if (!enc_anchor) {
            free(esc);
            return NULL;
        }
    }
    ok = ok && ml_putc(&b, '[') && ml_puts(&b, esc) && ml_puts(&b, "](") &&
         ml_puts(&b, dest);
    if (ok && enc_anchor) {
        if (dest[0] && !ml_putc(&b, '#')) ok = 0;
        if (ok && !dest[0] && !ml_putc(&b, '#')) ok = 0;
        if (ok && !ml_puts(&b, enc_anchor)) ok = 0;
    }
    ok = ok && ml_putc(&b, ')');
    free(esc);
    free(enc_anchor);
    if (!ok) {
        ml_free(&b);
        return NULL;
    }
    return ml_done(&b);
}

int yamd_md_link_is_external(const char *url) {
    const char *p;
    if (!url || !isalpha((unsigned char)url[0])) return 0;
    if (url[1] == ':' && (url[2] == '\\' || url[2] == '/' || url[2] == '\0')) return 0;
    for (p = url + 1; *p; p++) {
        if (*p == ':') return 1;
        if (!(isalnum((unsigned char)*p) || *p == '+' || *p == '-' || *p == '.')) return 0;
    }
    return 0;
}

/* ---- link reference extraction ---- */

static void ml_ref_text(const yamd_md_node *node, ml_buf *out) {
    const yamd_md_node *child;
    if (!node || out->len >= 256) return;
    if (node->type == YAMD_MD_TEXT || node->type == YAMD_MD_CODE) {
        size_t take = node->literal ? node->literal_len : 0;
        if (take > 256 - out->len) take = 256 - out->len;
        if (take) (void)ml_putn(out, node->literal, take);
        return;
    }
    if (node->type == YAMD_MD_SOFTBREAK || node->type == YAMD_MD_LINEBREAK) {
        if (out->len < 256) (void)ml_putc(out, ' ');
        return;
    }
    if (node->type == YAMD_MD_IMAGE) return;
    for (child = node->first_child; child; child = child->next) ml_ref_text(child, out);
}

static void ml_utf8_trim(ml_buf *b) {
    size_t n = 256, start;
    unsigned char lead;
    size_t need;
    if (b->len < 256) return;
    /* Fold the cut back to a full UTF-8 sequence: walk over any trailing
     * continuation bytes to the lead byte, then drop the lead too when the
     * limit landed inside its sequence. */
    start = n;
    while (start > 0 && ((unsigned char)b->p[start - 1] & 0xC0) == 0x80) start--;
    if (start > 0) {
        lead = (unsigned char)b->p[start - 1];
        need = lead >= 0xF0 ? 4 : (lead >= 0xE0 ? 3 : (lead >= 0xC0 ? 2 : 1));
        if (n - (start - 1) < need) n = start - 1;
    }
    b->len = n;
    if (b->p) b->p[n] = '\0';
}

static int ml_refs_walk(yamd_md_document *md, yamd_md_node *node, int skip_external,
                        yamd_md_link_ref_list *out) {
    yamd_md_node *child;
    if (!node) return 1;
    if (node->type == YAMD_MD_CODE_BLOCK || node->type == YAMD_MD_MATH_BLOCK ||
        node->type == YAMD_MD_HTML_BLOCK || node->type == YAMD_MD_FRONT_MATTER) {
        return 1;
    }
    if (node->inlines_pending) (void)yamd_md_ensure_inlines(md, node);
    if (node->type == YAMD_MD_LINK) {
        if (node->url && node->url[0] &&
            !(skip_external && yamd_md_link_is_external(node->url))) {
            yamd_md_link_ref *r;
            ml_buf text = { 0 };
            if (out->count == out->cap) {
                size_t ncap = out->cap ? out->cap * 2 : 16;
                yamd_md_link_ref *p =
                    (yamd_md_link_ref *)realloc(out->items, ncap * sizeof *p);
                if (!p) return 0;
                out->items = p;
                out->cap = ncap;
            }
            r = &out->items[out->count];
            memset(r, 0, sizeof *r);
            r->start = node->start;
            r->end = node->end;
            r->url = ml_strdup(node->url);
            ml_ref_text(node, &text);
            ml_utf8_trim(&text);
            r->text = text.p ? text.p : ml_strdup("");
            if (!r->url || !r->text) {
                free(r->url);
                free(r->text);
                memset(r, 0, sizeof *r);
                return 0;
            }
            out->count++;
        }
        return 1;
    }
    if (node->type == YAMD_MD_IMAGE) return 1;
    for (child = node->first_child; child; child = child->next) {
        if (!ml_refs_walk(md, child, skip_external, out)) return 0;
    }
    return 1;
}

void yamd_md_link_ref_list_free(yamd_md_link_ref_list *list) {
    size_t i;
    if (!list) return;
    for (i = 0; i < list->count; i++) {
        free(list->items[i].url);
        free(list->items[i].text);
    }
    free(list->items);
    memset(list, 0, sizeof *list);
}

int yamd_md_link_refs_extract(yamd_md_document *md, const char *src, size_t src_len,
                              int skip_external, yamd_md_link_ref_list *out) {
    yamd_md_node *root;
    (void)src;
    (void)src_len;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!md || !yamd_md_root(md)) return 1;
    yamd_md_settle(md);
    root = yamd_md_root(md);
    if (!ml_refs_walk(md, root, skip_external, out)) {
        yamd_md_link_ref_list_free(out);
        return 0;
    }
    return 1;
}

/* ---- wiki picker ranking (FR-MD-026, Step 04) ---- */

static int wiki_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

long yamd_wiki_find_ci(const char *query, const char *text) {
    size_t ql, i, j;
    if (!query || !text) return -1;
    ql = strlen(query);
    if (ql == 0) return 0;
    for (i = 0; text[i]; i++) {
        for (j = 0; j < ql; j++) {
            unsigned char tc = (unsigned char)text[i + j];
            unsigned char qc = (unsigned char)query[j];
            if (tc == 0) break;
            if (tc < 0x80 && qc < 0x80) {
                if (wiki_lower(tc) != wiki_lower(qc)) break;
            } else if (tc != qc) {
                break;
            }
        }
        if (j == ql) return (long)i;
    }
    return -1;
}

int yamd_wiki_score(const char *query, const char *primary, const char *secondary) {
    long pos;
    int fuzzy;
    if (!query || !query[0]) return 0;
    primary = primary ? primary : "";
    secondary = secondary ? secondary : "";
    {
        size_t ql = strlen(query), pl = strlen(primary);
        int eq = ql == pl && yamd_wiki_find_ci(query, primary) == 0;
        if (eq) return 1000;
        if (ql <= pl && yamd_wiki_find_ci(query, primary) == 0) return 800;
    }
    pos = yamd_wiki_find_ci(query, primary);
    if (pos >= 0) return 700 - (pos > 200 ? 200 : (int)pos);
    pos = yamd_wiki_find_ci(query, secondary);
    if (pos >= 0) return 500 - (pos > 200 ? 200 : (int)pos);
    fuzzy = yamd_workspace_fuzzy_score(query, primary);
    if (fuzzy >= 0) {
        if (fuzzy > 199) fuzzy = 199;
        return fuzzy;
    }
    return -1;
}
