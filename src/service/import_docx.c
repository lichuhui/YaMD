#include "service/import_docx.h"
#include "service/i18n.h"

#include "core/md.h"
#include "core/zip.h"
#include "service/export_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOCX_MAX_DEPTH 512
#define DOCX_MAX_NODES 500000

typedef struct dxattr {
    char *name;
    char *value;
} dxattr;

typedef struct dxnode {
    struct dxnode *parent;
    struct dxnode *first;
    struct dxnode *last;
    struct dxnode *next;
    int is_text;
    char *name;
    char *text;
    size_t text_len;
    dxattr *attrs;
    int attr_count;
    int attr_cap;
} dxnode;

typedef struct dxctx {
    dxnode *root;
    dxnode *stack[DOCX_MAX_DEPTH];
    int depth;
    int nodes;
} dxctx;

typedef struct dxrel {
    char *id;
    char *target;
} dxrel;

typedef struct dxabs_level {
    int abs_id;
    int ilvl;
    int ordered;
    int start;
} dxabs_level;

typedef struct dxnum_level {
    int num_id;
    int ilvl;
    int ordered;
    int start;
    int next;
} dxnum_level;

typedef struct dxfootnote {
    int id;
    char *md;
} dxfootnote;

typedef struct dximp {
    dxrel *rels;
    int rel_count, rel_cap;
    dxabs_level *abs_levels;
    int abs_count, abs_cap;
    dxnum_level *num_levels;
    int num_count, num_cap;
    dxfootnote *notes;
    int note_count, note_cap;
} dximp;

static void docx_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static char *dx_strndup(const char *s, size_t len) {
    char *p = (char *)malloc(len + 1);
    if (!p) return NULL;
    if (len) memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static void dx_str_append(char *dst, size_t cap, const char *src) {
    size_t used, n;
    if (!dst || cap == 0 || !src) return;
    used = strlen(dst);
    n = strlen(src);
    if (used >= cap || n >= cap - used) return;
    memcpy(dst + used, src, n + 1);
}

static unsigned char dx_lower(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + 32) : c;
}

static int dx_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int dx_name_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.' || c == ':';
}

static void dx_free_node(dxnode *n) {
    dxnode *c, *next;
    int i;
    if (!n) return;
    for (c = n->first; c; c = next) {
        next = c->next;
        dx_free_node(c);
    }
    free(n->name);
    free(n->text);
    for (i = 0; i < n->attr_count; i++) {
        free(n->attrs[i].name);
        free(n->attrs[i].value);
    }
    free(n->attrs);
    free(n);
}

static dxnode *dx_new(dxctx *x, int is_text) {
    dxnode *n;
    if (x->nodes >= DOCX_MAX_NODES) return NULL;
    n = (dxnode *)calloc(1, sizeof *n);
    if (!n) return NULL;
    n->is_text = is_text;
    x->nodes++;
    return n;
}

static void dx_append(dxnode *parent, dxnode *child) {
    child->parent = parent;
    if (parent->last) {
        parent->last->next = child;
        parent->last = child;
    } else {
        parent->first = parent->last = child;
    }
}

static void dx_put_utf8(yamd_md_buf *b, unsigned cp) {
    char bytes[4];
    if (cp == 0 || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) return;
    if (cp < 0x80u) {
        bytes[0] = (char)cp;
        (void)yamd_md_buf_append(b, bytes, 1);
    } else if (cp < 0x800u) {
        bytes[0] = (char)(0xc0u | (cp >> 6));
        bytes[1] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 2);
    } else if (cp < 0x10000u) {
        bytes[0] = (char)(0xe0u | (cp >> 12));
        bytes[1] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[2] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 3);
    } else {
        bytes[0] = (char)(0xf0u | (cp >> 18));
        bytes[1] = (char)(0x80u | ((cp >> 12) & 0x3fu));
        bytes[2] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[3] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 4);
    }
}

static int dx_xml_name(const char *s, size_t len, size_t i, size_t *start, size_t *nlen) {
    size_t st = i;
    while (i < len && dx_name_char((unsigned char)s[i])) i++;
    if (i == st) return 0;
    *start = st;
    *nlen = i - st;
    return 1;
}

static void dx_decode_entities(const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        if (s[i] == '&') {
            size_t j = i + 1;
            while (j < len && j - i < 16 && s[j] != ';' && dx_name_char((unsigned char)s[j])) j++;
            if (j < len && s[j] == ';') {
                size_t n = j - i - 1;
                const char *name = s + i + 1;
                unsigned cp = 0;
                int ok = 1;
                if (n == 3 && memcmp(name, "amp", 3) == 0) cp = '&';
                else if (n == 2 && memcmp(name, "lt", 2) == 0) cp = '<';
                else if (n == 2 && memcmp(name, "gt", 2) == 0) cp = '>';
                else if (n == 4 && memcmp(name, "quot", 4) == 0) cp = '"';
                else if (n == 4 && memcmp(name, "apos", 4) == 0) cp = '\'';
                else if (n >= 2 && name[0] == '#') {
                    unsigned v = 0;
                    size_t k = 1;
                    int base = 10;
                    if (name[1] == 'x' || name[1] == 'X') {
                        base = 16;
                        k = 2;
                    }
                    if (k >= n) ok = 0;
                    for (; k < n && ok; k++) {
                        unsigned char c = (unsigned char)name[k];
                        int d;
                        if (c >= '0' && c <= '9') d = c - '0';
                        else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                        else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                        else d = -1;
                        if (d < 0 || v > 0x10ffffu / 16u) ok = 0;
                        else v = v * (unsigned)base + (unsigned)d;
                    }
                    cp = v;
                } else {
                    ok = 0;
                }
                if (ok) {
                    dx_put_utf8(out, cp);
                    i = j + 1;
                    continue;
                }
            }
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

static void dx_attr_add(dxnode *n, const char *name, size_t nlen, const char *val, size_t vlen) {
    dxattr *a;
    if (n->attr_count == n->attr_cap) {
        int next = n->attr_cap ? n->attr_cap * 2 : 4;
        dxattr *grown = (dxattr *)realloc(n->attrs, (size_t)next * sizeof *grown);
        if (!grown) return;
        n->attrs = grown;
        n->attr_cap = next;
    }
    a = &n->attrs[n->attr_count];
    a->name = dx_strndup(name, nlen);
    a->value = dx_strndup(val, vlen);
    if (!a->name || !a->value) {
        free(a->name);
        free(a->value);
        return;
    }
    n->attr_count++;
}

static const char *dx_attr(const dxnode *n, const char *name) {
    int i;
    if (!n) return NULL;
    for (i = 0; i < n->attr_count; i++)
        if (strcmp(n->attrs[i].name, name) == 0) return n->attrs[i].value;
    return NULL;
}

static dxnode *dx_child(const dxnode *n, const char *name) {
    dxnode *c;
    for (c = n ? n->first : NULL; c; c = c->next)
        if (!c->is_text && c->name && strcmp(c->name, name) == 0) return c;
    return NULL;
}

static void dx_all_text(const dxnode *n, yamd_md_buf *out) {
    const dxnode *c;
    if (!n) return;
    if (n->is_text) {
        if (n->text && n->text_len) (void)yamd_md_buf_append(out, n->text, n->text_len);
        return;
    }
    for (c = n->first; c; c = c->next) dx_all_text(c, out);
}

static int dx_parse_xml(const char *s, size_t len, dxctx *x) {
    size_t pos = 0;
    while (pos < len) {
        if (s[pos] != '<') {
            size_t st = pos, sp;
            dxnode *t;
            yamd_md_buf dec;
            while (pos < len && s[pos] != '<') pos++;
            yamd_md_buf_init(&dec);
            dx_decode_entities(s + st, pos - st, &dec);
            t = dx_new(x, 1);
            if (!t) {
                yamd_md_buf_free(&dec);
                return 0;
            }
            t->text = dec.data ? dec.data : dx_strndup("", 0);
            t->text_len = dec.len;
            if (!t->text) {
                yamd_md_buf_free(&dec);
                free(t);
                return 0;
            }
            dx_append(x->depth > 0 ? x->stack[x->depth - 1] : x->root, t);
            (void)sp;
            continue;
        }
        if (pos + 4 <= len && memcmp(s + pos, "<!--", 4) == 0) {
            size_t e = pos + 4;
            while (e + 2 < len && !(s[e] == '-' && s[e + 1] == '-' && s[e + 2] == '>')) e++;
            pos = e + 2 < len ? e + 3 : len;
            continue;
        }
        if (pos + 9 <= len && memcmp(s + pos, "<![CDATA[", 9) == 0) {
            size_t e = pos + 9;
            dxnode *t;
            while (e + 2 < len && !(s[e] == ']' && s[e + 1] == ']' && s[e + 2] == '>')) e++;
            t = dx_new(x, 1);
            if (!t) return 0;
            t->text = dx_strndup(s + pos + 9, e - (pos + 9));
            t->text_len = e - (pos + 9);
            if (!t->text) {
                free(t);
                return 0;
            }
            dx_append(x->depth > 0 ? x->stack[x->depth - 1] : x->root, t);
            pos = e + 2 < len ? e + 3 : len;
            continue;
        }
        if (pos + 1 < len && (s[pos + 1] == '?' || s[pos + 1] == '!')) {
            size_t e = pos + 2;
            int quote = 0;
            while (e < len) {
                if (quote) {
                    if (s[e] == quote) quote = 0;
                } else if (s[e] == '"' || s[e] == '\'') {
                    quote = s[e];
                } else if (s[e] == '>') {
                    break;
                }
                e++;
            }
            pos = e < len ? e + 1 : len;
            continue;
        }
        if (pos + 1 < len && s[pos + 1] == '/') {
            size_t p = pos + 2, st, nlen;
            while (p < len && dx_is_space((unsigned char)s[p])) p++;
            if (!dx_xml_name(s, len, p, &st, &nlen)) {
                pos = p;
                continue;
            }
            {
                size_t e = st + nlen, colon = 0, k;
                size_t lstart, llen;
                char name[64];
                for (k = st; k < st + nlen; k++)
                    if (s[k] == ':') colon = k + 1;
                lstart = colon ? colon : st;
                llen = st + nlen - lstart;
                if (llen >= sizeof name) return 0;
                for (k = 0; k < llen; k++)
                    name[k] = (char)dx_lower((unsigned char)s[lstart + k]);
                name[llen] = '\0';
                while (e < len && s[e] != '>') e++;
                pos = e < len ? e + 1 : len;
                {
                    int i;
                    for (i = x->depth - 1; i >= 0; i--) {
                        if (x->stack[i]->name && strcmp(x->stack[i]->name, name) == 0) {
                            x->depth = i;
                            break;
                        }
                    }
                }
            }
            continue;
        }
        {
            size_t p = pos + 1, st, nlen, colon = 0, k;
            size_t lstart, llen;
            char name[64];
            dxnode *n;
            int self_close = 0;
            while (p < len && dx_is_space((unsigned char)s[p])) p++;
            if (!dx_xml_name(s, len, p, &st, &nlen)) {
                pos = p + 1;
                continue;
            }
            for (k = st; k < st + nlen; k++)
                if (s[k] == ':') colon = k + 1;
            lstart = colon ? colon : st;
            llen = st + nlen - lstart;
            if (llen >= sizeof name) return 0;
            for (k = 0; k < llen; k++)
                name[k] = (char)dx_lower((unsigned char)s[lstart + k]);
            name[llen] = '\0';
            n = dx_new(x, 0);
            if (!n) return 0;
            n->name = dx_strndup(name, llen);
            if (!n->name) {
                free(n);
                return 0;
            }
            p = st + nlen;
            while (p < len) {
                size_t ast, alen;
                char aname[64];
                size_t acolon = 0;
                while (p < len && dx_is_space((unsigned char)s[p])) p++;
                if (p >= len) break;
                if (s[p] == '>') {
                    p++;
                    break;
                }
                if (s[p] == '/') {
                    self_close = 1;
                    p++;
                    if (p < len && s[p] == '>') {
                        p++;
                        break;
                    }
                    continue;
                }
                if (!dx_xml_name(s, len, p, &ast, &alen)) {
                    p++;
                    continue;
                }
                for (k = ast; k < ast + alen; k++)
                    if (s[k] == ':') acolon = k + 1;
                {
                    size_t astart = acolon ? acolon : ast;
                    size_t alocal = ast + alen - astart;
                    if (alocal >= sizeof aname) {
                        aname[0] = '\0';
                    } else {
                        for (k = 0; k < alocal; k++)
                            aname[k] = (char)dx_lower((unsigned char)s[astart + k]);
                        aname[alocal] = '\0';
                    }
                }
                p = ast + alen;
                while (p < len && dx_is_space((unsigned char)s[p])) p++;
                if (p < len && s[p] == '=') {
                    size_t vs, ve;
                    p++;
                    while (p < len && dx_is_space((unsigned char)s[p])) p++;
                    if (p < len && (s[p] == '"' || s[p] == '\'')) {
                        char q = s[p++];
                        vs = p;
                        while (p < len && s[p] != q) p++;
                        ve = p;
                        if (p < len) p++;
                    } else {
                        vs = p;
                        while (p < len && !dx_is_space((unsigned char)s[p]) && s[p] != '>') p++;
                        ve = p;
                    }
                    if (aname[0]) {
                        yamd_md_buf dec;
                        yamd_md_buf_init(&dec);
                        dx_decode_entities(s + vs, ve - vs, &dec);
                        dx_attr_add(n, aname, strlen(aname), dec.data ? dec.data : "", dec.len);
                        yamd_md_buf_free(&dec);
                    }
                }
            }
            pos = p;
            dx_append(x->depth > 0 ? x->stack[x->depth - 1] : x->root, n);
            if (!self_close) {
                if (x->depth >= DOCX_MAX_DEPTH) return 0;
                x->stack[x->depth++] = n;
            }
        }
    }
    return 1;
}

/* ---- Relationship / numbering / footnote indexes ------------------------- */

static void dx_rel_add(dximp *imp, const char *id, const char *target) {
    if (imp->rel_count == imp->rel_cap) {
        int next = imp->rel_cap ? imp->rel_cap * 2 : 8;
        dxrel *grown = (dxrel *)realloc(imp->rels, (size_t)next * sizeof *grown);
        if (!grown) return;
        imp->rels = grown;
        imp->rel_cap = next;
    }
    imp->rels[imp->rel_count].id = dx_strndup(id, strlen(id));
    imp->rels[imp->rel_count].target = dx_strndup(target, strlen(target));
    if (imp->rels[imp->rel_count].id && imp->rels[imp->rel_count].target)
        imp->rel_count++;
    else {
        free(imp->rels[imp->rel_count].id);
        free(imp->rels[imp->rel_count].target);
    }
}

static const char *dx_rel_target(const dximp *imp, const char *id) {
    int i;
    if (!id) return NULL;
    for (i = 0; i < imp->rel_count; i++)
        if (strcmp(imp->rels[i].id, id) == 0) return imp->rels[i].target;
    return NULL;
}

static void dx_walk_rels(dximp *imp, const dxnode *n) {
    const dxnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) {
        if (!c->is_text && c->name && strcmp(c->name, "relationship") == 0) {
            const char *id = dx_attr(c, "id");
            const char *target = dx_attr(c, "target");
            if (id && target) dx_rel_add(imp, id, target);
        }
        dx_walk_rels(imp, c);
    }
}

static void dx_abs_add(dximp *imp, int abs_id, int ilvl, int ordered, int start) {
    int i;
    for (i = 0; i < imp->abs_count; i++) {
        if (imp->abs_levels[i].abs_id == abs_id && imp->abs_levels[i].ilvl == ilvl) {
            imp->abs_levels[i].ordered = ordered;
            imp->abs_levels[i].start = start;
            return;
        }
    }
    if (imp->abs_count == imp->abs_cap) {
        int next = imp->abs_cap ? imp->abs_cap * 2 : 16;
        dxabs_level *grown = (dxabs_level *)realloc(imp->abs_levels, (size_t)next * sizeof *grown);
        if (!grown) return;
        imp->abs_levels = grown;
        imp->abs_cap = next;
    }
    imp->abs_levels[imp->abs_count].abs_id = abs_id;
    imp->abs_levels[imp->abs_count].ilvl = ilvl;
    imp->abs_levels[imp->abs_count].ordered = ordered;
    imp->abs_levels[imp->abs_count].start = start;
    imp->abs_count++;
}

static const dxabs_level *dx_abs_find(const dximp *imp, int abs_id, int ilvl) {
    int i;
    for (i = 0; i < imp->abs_count; i++)
        if (imp->abs_levels[i].abs_id == abs_id && imp->abs_levels[i].ilvl == ilvl)
            return &imp->abs_levels[i];
    return NULL;
}

static void dx_num_add(dximp *imp, int num_id, int ilvl, int ordered, int start) {
    int i;
    if (imp->num_count < 0) return;
    for (i = 0; i < imp->num_count; i++) {
        if (imp->num_levels[i].num_id == num_id && imp->num_levels[i].ilvl == ilvl) {
            imp->num_levels[i].ordered = ordered;
            imp->num_levels[i].start = start;
            return;
        }
    }
    if (imp->num_count == imp->num_cap) {
        int next = imp->num_cap ? imp->num_cap * 2 : 16;
        dxnum_level *grown = (dxnum_level *)realloc(imp->num_levels, (size_t)next * sizeof *grown);
        if (!grown) return;
        imp->num_levels = grown;
        imp->num_cap = next;
    }
    imp->num_levels[imp->num_count].num_id = num_id;
    imp->num_levels[imp->num_count].ilvl = ilvl;
    imp->num_levels[imp->num_count].ordered = ordered;
    imp->num_levels[imp->num_count].start = start;
    imp->num_levels[imp->num_count].next = 0;
    imp->num_count++;
}

static void dx_walk_numbering(dximp *imp, const dxnode *n) {
    const dxnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) {
        if (!c->is_text && c->name && strcmp(c->name, "abstractnum") == 0) {
            const char *aid = dx_attr(c, "abstractnumid");
            int abs_id = aid ? atoi(aid) : 0;
            const dxnode *l;
            for (l = c->first; l; l = l->next) {
                if (!l->is_text && l->name && strcmp(l->name, "lvl") == 0) {
                    const char *lv = dx_attr(l, "ilvl");
                    const dxnode *fmt = dx_child(l, "numfmt");
                    const dxnode *st = dx_child(l, "start");
                    int ilvl = lv ? atoi(lv) : 0;
                    int ordered = 1, start = 1;
                    const char *fv = fmt ? dx_attr(fmt, "val") : NULL;
                    const char *sv = st ? dx_attr(st, "val") : NULL;
                    if (fv && strstr(fv, "bullet")) ordered = 0;
                    if (sv) start = atoi(sv);
                    if (start <= 0) start = 1;
                    dx_abs_add(imp, abs_id, ilvl, ordered, start);
                }
            }
        } else if (!c->is_text && c->name && strcmp(c->name, "num") == 0) {
            const char *nid = dx_attr(c, "numid");
            const dxnode *an = dx_child(c, "abstractnumid");
            const char *aid = an ? dx_attr(an, "val") : NULL;
            int num_id = nid ? atoi(nid) : 0;
            int abs_id = aid ? atoi(aid) : 0;
            const dxnode *ov;
            int il;
            for (il = 0; il < 9; il++) {
                const dxabs_level *al = dx_abs_find(imp, abs_id, il);
                if (al) dx_num_add(imp, num_id, il, al->ordered, al->start);
            }
            for (ov = c->first; ov; ov = ov->next) {
                if (!ov->is_text && ov->name && strcmp(ov->name, "lvloverride") == 0) {
                    const char *iv = dx_attr(ov, "ilvl");
                    const dxnode *so = dx_child(ov, "startoverride");
                    if (iv && so) {
                        int ilvl = atoi(iv);
                        int st = atoi(dx_attr(so, "val") ? dx_attr(so, "val") : "1");
                        int j;
                        for (j = 0; j < imp->num_count; j++) {
                            if (imp->num_levels[j].num_id == num_id &&
                                imp->num_levels[j].ilvl == ilvl) {
                                imp->num_levels[j].start = st > 0 ? st : 1;
                                imp->num_levels[j].next = 0;
                            }
                        }
                    }
                }
            }
        }
        dx_walk_numbering(imp, c);
    }
}

static dxnum_level *dx_num_find(dximp *imp, int num_id, int ilvl) {
    int i;
    for (i = 0; i < imp->num_count; i++)
        if (imp->num_levels[i].num_id == num_id && imp->num_levels[i].ilvl == ilvl)
            return &imp->num_levels[i];
    return NULL;
}

static void dx_add_note(dximp *imp, int id, const char *md) {
    if (imp->note_count == imp->note_cap) {
        int next = imp->note_cap ? imp->note_cap * 2 : 8;
        dxfootnote *grown = (dxfootnote *)realloc(imp->notes, (size_t)next * sizeof *grown);
        if (!grown) return;
        imp->notes = grown;
        imp->note_cap = next;
    }
    imp->notes[imp->note_count].id = id;
    imp->notes[imp->note_count].md = dx_strndup(md, strlen(md));
    if (imp->notes[imp->note_count].md) imp->note_count++;
}

/* ---- Markdown emission -------------------------------------------------- */

static void dx_md_ensure_blank(yamd_md_buf *out) {
    if (!out || !out->data || out->len == 0) return;
    while (out->len > 0 && (out->data[out->len - 1] == ' ' || out->data[out->len - 1] == '\t'))
        out->len--;
    {
        size_t nl = 0;
        while (out->len > nl && out->data[out->len - 1 - nl] == '\n' && nl < 2) nl++;
        while (nl < 2) {
            (void)yamd_md_buf_append(out, "\n", 1);
            nl++;
        }
    }
    if (out->data) out->data[out->len] = '\0';
}

static void dx_escape_md(yamd_md_buf *out, const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        char c = s[i];
        if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' || c == '$' ||
            c == '~' || c == '^' || c == '|')
            (void)yamd_md_buf_append(out, "\\", 1);
        (void)yamd_md_buf_append(out, &c, 1);
    }
}

static void dx_append_code_span(yamd_md_buf *out, const char *s, size_t len) {
    size_t i, run = 0, max_run = 0, fence, k;
    for (i = 0; i < len; i++) {
        if (s[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    fence = max_run + 1;
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`'))
        (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, s, len);
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`'))
        (void)yamd_md_buf_append(out, " ", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
}

static void dx_append_fenced(yamd_md_buf *out, const char *lit, size_t len, const char *lang) {
    size_t i, run = 0, max_run = 0, fence, k;
    if (len == 0) return;
    for (i = 0; i < len; i++) {
        if (lit[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    fence = max_run + 1;
    if (fence < 3) fence = 3;
    dx_md_ensure_blank(out);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang[0]) (void)yamd_md_buf_puts(out, lang);
    (void)yamd_md_buf_append(out, "\n", 1);
    (void)yamd_md_buf_append(out, lit, len);
    if (lit[len - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    (void)yamd_md_buf_puts(out, "\n\n");
}

typedef struct dxrunstyle {
    int bold, italic, strike, highlight, sub, sup, code, math;
} dxrunstyle;

static void dx_parse_rpr(const dxnode *rpr, dxrunstyle *st) {
    const dxnode *c;
    memset(st, 0, sizeof *st);
    if (!rpr) return;
    for (c = rpr->first; c; c = c->next) {
        const char *val;
        if (c->is_text || !c->name) continue;
        val = dx_attr(c, "val");
        if (strcmp(c->name, "b") == 0) {
            if (!val || (strcmp(val, "0") != 0 && strcmp(val, "false") != 0)) st->bold = 1;
        } else if (strcmp(c->name, "i") == 0) {
            if (!val || (strcmp(val, "0") != 0 && strcmp(val, "false") != 0)) st->italic = 1;
        } else if (strcmp(c->name, "strike") == 0 || strcmp(c->name, "dstrike") == 0) {
            if (!val || (strcmp(val, "0") != 0 && strcmp(val, "false") != 0)) st->strike = 1;
        } else if (strcmp(c->name, "highlight") == 0) {
            if (val && strcmp(val, "none") != 0) st->highlight = 1;
        } else if (strcmp(c->name, "vertalign") == 0 && val) {
            if (strcmp(val, "subscript") == 0) st->sub = 1;
            else if (strcmp(val, "superscript") == 0) st->sup = 1;
        } else if (strcmp(c->name, "rstyle") == 0 && val) {
            if (strstr(val, "Code") || strstr(val, "code")) st->code = 1;
        } else if (strcmp(c->name, "rfonts") == 0) {
            const char *f = dx_attr(c, "ascii");
            if (!f) f = dx_attr(c, "hansi");
            if (f) {
                if (strstr(f, "Cambria Math") || strstr(f, "CambriaMath")) st->math = 1;
                else if (strstr(f, "Courier") || strstr(f, "Consolas") || strstr(f, "Monaco") ||
                         strstr(f, "Liberation Mono"))
                    st->code = 1;
            }
        }
    }
}

typedef struct dxfield {
    int state; /* 0 none, 1 instr, 2 result */
    yamd_md_buf instr;
    yamd_md_buf result;
} dxfield;

static void dx_trim_and_wrap(yamd_md_buf *out, const char *text, size_t len,
                             const char *open, const char *close, int escape) {
    size_t lead = 0, trail = len;
    yamd_md_buf body;
    while (lead < trail && (text[lead] == ' ' || text[lead] == '\t')) lead++;
    while (trail > lead && (text[trail - 1] == ' ' || text[trail - 1] == '\t')) trail--;
    if (lead == trail) {
        (void)yamd_md_buf_append(out, text, len);
        return;
    }
    if (lead) (void)yamd_md_buf_append(out, text, lead);
    (void)yamd_md_buf_puts(out, open);
    yamd_md_buf_init(&body);
    if (escape)
        dx_escape_md(&body, text + lead, trail - lead);
    else
        (void)yamd_md_buf_append(&body, text + lead, trail - lead);
    (void)yamd_md_buf_append(out, body.data ? body.data : "", body.len);
    yamd_md_buf_free(&body);
    (void)yamd_md_buf_puts(out, close);
    if (trail < len) (void)yamd_md_buf_append(out, text + trail, len - trail);
}

static void dx_render_children(dximp *imp, const dxnode *node, yamd_md_buf *out, dxfield *field);

static void dx_handle_field_end(const dxnode *n, yamd_md_buf *out, dxfield *field,
                               const char *instr) {
    if (strstr(instr, "TOC") || strstr(instr, "\\toc")) {
        (void)yamd_md_buf_puts(out, "[TOC]");
    } else if (strstr(instr, "INCLUDEPICTURE")) {
        const char *q1 = strchr(instr, '"');
        if (q1) {
            const char *q2 = strchr(q1 + 1, '"');
            if (q2 && q2 > q1 + 1) {
                yamd_md_buf url;
                yamd_md_buf_init(&url);
                (void)yamd_md_buf_append(&url, q1 + 1, (size_t)(q2 - q1 - 1));
                url.data = (char *)realloc(url.data, url.len + 1);
                if (url.data) {
                    const char *alt = field->result.data ? field->result.data : "";
                    size_t alt_len = field->result.len;
                    while (alt_len > 0 && dx_is_space((unsigned char)alt[alt_len - 1])) alt_len--;
                    while (alt_len > 0 && dx_is_space((unsigned char)alt[0])) {
                        alt++;
                        alt_len--;
                    }
                    url.data[url.len] = '\0';
                    if (yamd_export_url_safe(url.data)) {
                        (void)yamd_md_buf_puts(out, "![");
                        (void)yamd_md_buf_append(out, alt, alt_len);
                        (void)yamd_md_buf_puts(out, "](");
                        (void)yamd_md_buf_puts(out, url.data);
                        (void)yamd_md_buf_append(out, ")", 1);
                    } else if (alt_len) {
                        (void)yamd_md_buf_append(out, alt, alt_len);
                    }
                }
                yamd_md_buf_free(&url);
            }
        }
    } else if (strstr(instr, "HYPERLINK")) {
        const char *q1 = strchr(instr, '"');
        const char *alt = field->result.data ? field->result.data : "";
        size_t alt_len = field->result.len;
        while (alt_len > 0 && dx_is_space((unsigned char)alt[alt_len - 1])) alt_len--;
        if (q1) {
            const char *q2 = strchr(q1 + 1, '"');
            if (q2 && q2 > q1 + 1) {
                yamd_md_buf url;
                yamd_md_buf_init(&url);
                (void)yamd_md_buf_append(&url, q1 + 1, (size_t)(q2 - q1 - 1));
                url.data = (char *)realloc(url.data, url.len + 1);
                if (url.data) {
                    url.data[url.len] = '\0';
                    if (yamd_export_url_safe(url.data)) {
                        (void)yamd_md_buf_append(out, "[", 1);
                        (void)yamd_md_buf_append(out, alt, alt_len);
                        (void)yamd_md_buf_puts(out, "](");
                        (void)yamd_md_buf_puts(out, url.data);
                        (void)yamd_md_buf_append(out, ")", 1);
                    } else {
                        (void)yamd_md_buf_append(out, alt, alt_len);
                    }
                }
                yamd_md_buf_free(&url);
            }
        } else {
            (void)yamd_md_buf_append(out, alt, alt_len);
        }
    } else {
        (void)yamd_md_buf_append(out, field->result.data ? field->result.data : "",
                                 field->result.len);
    }
    (void)n;
}

static void dx_render_run(dximp *imp, const dxnode *r, yamd_md_buf *out, dxfield *field) {
    dxrunstyle st;
    (void)imp;
    yamd_md_buf text;
    const dxnode *c;
    const dxnode *rpr = dx_child(r, "rpr");
    dx_parse_rpr(rpr, &st);
    yamd_md_buf_init(&text);
    for (c = r->first; c; c = c->next) {
        if (c->is_text || !c->name) continue;
        if (strcmp(c->name, "t") == 0 || strcmp(c->name, "instrtext") == 0) {
            yamd_md_buf content;
            yamd_md_buf_init(&content);
            dx_all_text(c, &content);
            if (strcmp(c->name, "instrtext") == 0) {
                if (field && field->state == 1)
                    (void)yamd_md_buf_append(&field->instr, content.data ? content.data : "",
                                             content.len);
            } else if (field && field->state == 2) {
                (void)yamd_md_buf_append(&field->result, content.data ? content.data : "",
                                         content.len);
            } else {
                (void)yamd_md_buf_append(&text, content.data ? content.data : "", content.len);
            }
            yamd_md_buf_free(&content);
        } else if (strcmp(c->name, "tab") == 0) {
            (void)yamd_md_buf_append(&text, " ", 1);
        } else if (strcmp(c->name, "nobreakhyphen") == 0) {
            (void)yamd_md_buf_append(&text, "-", 1);
        } else if (strcmp(c->name, "br") == 0) {
            const char *ty = dx_attr(c, "type");
            if (ty && strcmp(ty, "page") == 0) {
                (void)yamd_md_buf_puts(&text, "\n\n---\n\n");
            } else {
                (void)yamd_md_buf_puts(&text, "  \n");
            }
        } else if (strcmp(c->name, "footnotereference") == 0) {
            const char *id = dx_attr(c, "id");
            char label[32];
            snprintf(label, sizeof label, "[^%d]", id ? atoi(id) : 1);
            (void)yamd_md_buf_puts(out, label);
        } else if (strcmp(c->name, "fldchar") == 0 && field) {
            const char *ty = dx_attr(c, "fldchartype");
            if (ty) {
                if (strcmp(ty, "begin") == 0) {
                    field->state = 1;
                    field->instr.len = 0;
                    field->result.len = 0;
                    if (field->instr.data) field->instr.data[0] = '\0';
                    if (field->result.data) field->result.data[0] = '\0';
                } else if (strcmp(ty, "separate") == 0) {
                    field->state = 2;
                } else if (strcmp(ty, "end") == 0) {
                    (void)yamd_md_buf_append(&field->instr, "\0", 1);
                    field->instr.len--;
                    (void)yamd_md_buf_append(&field->result, "\0", 1);
                    field->result.len--;
                    dx_handle_field_end(c, out, field, field->instr.data ? field->instr.data : "");
                    field->state = 0;
                }
            }
        }
    }
    if (field && field->state == 2) {
        /* Captured result text; no run formatting applied. */
    } else if (text.len > 0) {
        const char *txt = text.data ? text.data : "";
        size_t len = text.len;
        if (st.math) {
            dx_trim_and_wrap(out, txt, len, "$", "$", 0);
        } else if (st.code) {
            yamd_md_buf trimmed;
            size_t lead = 0, trail = len;
            while (lead < trail && (txt[lead] == ' ' || txt[lead] == '\t')) lead++;
            while (trail > lead && (txt[trail - 1] == ' ' || txt[trail - 1] == '\t')) trail--;
            if (lead) (void)yamd_md_buf_append(out, txt, lead);
            yamd_md_buf_init(&trimmed);
            (void)yamd_md_buf_append(&trimmed, txt + lead, trail - lead);
            dx_append_code_span(out, trimmed.data ? trimmed.data : "",
                                trimmed.data ? trimmed.len : 0);
            yamd_md_buf_free(&trimmed);
            if (trail < len) (void)yamd_md_buf_append(out, txt + trail, len - trail);
        } else {
            char open[16] = "", close[16] = "";
            if (st.bold) dx_str_append(open, sizeof open, "**");
            if (st.italic) dx_str_append(open, sizeof open, "*");
            if (st.strike) dx_str_append(open, sizeof open, "~~");
            if (st.highlight) dx_str_append(open, sizeof open, "==");
            if (st.sub || st.sup) dx_str_append(open, sizeof open, st.sub ? "~" : "^");
            if (st.strike) dx_str_append(close, sizeof close, "~~");
            if (st.italic) dx_str_append(close, sizeof close, "*");
            if (st.bold) dx_str_append(close, sizeof close, "**");
            if (st.highlight) dx_str_append(close, sizeof close, "==");
            if (st.sub || st.sup) dx_str_append(close, sizeof close, st.sub ? "~" : "^");
            if (open[0]) dx_trim_and_wrap(out, txt, len, open, close, 1);
            else (void)yamd_md_buf_append(out, txt, len);
        }
    }
    yamd_md_buf_free(&text);
}

static void dx_render_children(dximp *imp, const dxnode *node, yamd_md_buf *out, dxfield *field) {
    const dxnode *c;
    for (c = node ? node->first : NULL; c; c = c->next) {
        if (c->is_text || !c->name) continue;
        if (strcmp(c->name, "r") == 0) {
            dx_render_run(imp, c, out, field);
        } else if (strcmp(c->name, "hyperlink") == 0) {
            const char *id = dx_attr(c, "id");
            const char *anchor = dx_attr(c, "anchor");
            const char *target = NULL;
            yamd_md_buf inner;
            char target_buf[1024];
            if (id) target = dx_rel_target(imp, id);
            if (!target && anchor && anchor[0]) {
                snprintf(target_buf, sizeof target_buf, "#%s", anchor);
                target = target_buf;
            }
            yamd_md_buf_init(&inner);
            dx_render_children(imp, c, &inner, field);
            if (target && yamd_export_url_safe(target) && inner.len > 0) {
                (void)yamd_md_buf_append(out, "[", 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_puts(out, "](");
                (void)yamd_md_buf_puts(out, target);
                (void)yamd_md_buf_append(out, ")", 1);
            } else if (inner.len) {
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
            }
            yamd_md_buf_free(&inner);
        } else if (strcmp(c->name, "fldsimple") == 0) {
            const char *instr = dx_attr(c, "instr");
            dxfield f;
            memset(&f, 0, sizeof f);
            yamd_md_buf_init(&f.instr);
            yamd_md_buf_init(&f.result);
            yamd_md_buf_puts(&f.instr, instr ? instr : "");
            f.state = 2;
            dx_render_children(imp, c, &f.result, NULL);
            dx_handle_field_end(c, out, &f, instr ? instr : "");
            yamd_md_buf_free(&f.instr);
            yamd_md_buf_free(&f.result);
        } else if (strcmp(c->name, "pPr") == 0 || strcmp(c->name, "rPr") == 0 ||
                   strcmp(c->name, "tblPr") == 0 || strcmp(c->name, "trPr") == 0 ||
                   strcmp(c->name, "tcPr") == 0 || strcmp(c->name, "sectPr") == 0 ||
                   strcmp(c->name, "bookmarkstart") == 0 || strcmp(c->name, "bookmarkend") == 0 ||
                   strcmp(c->name, "proofErr") == 0 || strcmp(c->name, "commentrangestart") == 0 ||
                   strcmp(c->name, "commentrangeend") == 0) {
            /* properties / markers: ignore */
        } else {
            dx_render_children(imp, c, out, field);
        }
    }
}

static char *dx_trim_copy(const char *s, size_t len) {
    while (len > 0 && dx_is_space((unsigned char)s[len - 1])) len--;
    while (len > 0 && dx_is_space((unsigned char)s[0])) {
        s++;
        len--;
    }
    return dx_strndup(s, len);
}

static char *dx_render_inline_node(dximp *imp, const dxnode *node) {
    yamd_md_buf b;
    dxfield field;
    char *res;
    yamd_md_buf_init(&b);
    memset(&field, 0, sizeof field);
    yamd_md_buf_init(&field.instr);
    yamd_md_buf_init(&field.result);
    dx_render_children(imp, node, &b, &field);
    yamd_md_buf_free(&field.instr);
    yamd_md_buf_free(&field.result);
    res = dx_trim_copy(b.data ? b.data : "", b.len);
    yamd_md_buf_free(&b);
    return res;
}

static void dx_paragraph_style(const dxnode *p, char *style, size_t cap) {
    const dxnode *pr = dx_child(p, "ppr");
    const dxnode *st = pr ? dx_child(pr, "pstyle") : NULL;
    const char *v = st ? dx_attr(st, "val") : NULL;
    if (!v) v = "";
    snprintf(style, cap, "%s", v);
}

static int dx_style_heading(const char *style) {
    const char *s = style;
    if (strncmp(s, "Heading", 7) == 0 || strncmp(s, "heading", 7) == 0) {
        int lv = atoi(s + 7);
        if (lv >= 1 && lv <= 6) return lv;
    }
    if (strcmp(s, "Title") == 0 || strcmp(s, "title") == 0) return 1;
    return 0;
}

static int dx_style_code(const char *style) {
    return strcmp(style, "Code") == 0 || strcmp(style, "code") == 0 ||
           strcmp(style, "SourceCode") == 0 || strcmp(style, "Preformatted") == 0 ||
           strcmp(style, "HTMLPreformatted") == 0 || strcmp(style, "MacroText") == 0 ||
           strcmp(style, "CodeBlock") == 0;
}

static int dx_style_quote(const char *style) {
    return strstr(style, "Quote") != NULL || strstr(style, "quote") != NULL ||
           strncmp(style, "BlockText", 9) == 0;
}

static int dx_paragraph_num(const dxnode *p, int *num_id, int *ilvl) {
    const dxnode *pr = dx_child(p, "ppr");
    const dxnode *np = pr ? dx_child(pr, "numpr") : NULL;
    const dxnode *ni, *il;
    if (!np) return 0;
    ni = dx_child(np, "numid");
    il = dx_child(np, "ilvl");
    if (!ni) return 0;
    *num_id = atoi(dx_attr(ni, "val") ? dx_attr(ni, "val") : "0");
    *ilvl = il ? atoi(dx_attr(il, "val") ? dx_attr(il, "val") : "0") : 0;
    if (*ilvl < 0) *ilvl = 0;
    if (*ilvl > 8) *ilvl = 8;
    return 1;
}

static char *dx_code_paragraph_text(const dxnode *p) {
    yamd_md_buf b;
    char *res;
    size_t len;
    yamd_md_buf_init(&b);
    dx_all_text(p, &b);
    len = b.len;
    while (len > 0 && (b.data[len - 1] == '\n' || b.data[len - 1] == '\r')) len--;
    res = dx_strndup(b.data ? b.data : "", len);
    yamd_md_buf_free(&b);
    return res;
}

static char *dx_plain_paragraph_text(const dxnode *p) {
    yamd_md_buf b;
    char *res;
    yamd_md_buf_init(&b);
    dx_all_text(p, &b);
    /* dx_all_text also picks up pPr text? pPr has no text nodes in Word; fine. */
    res = dx_trim_copy(b.data ? b.data : "", b.len);
    yamd_md_buf_free(&b);
    return res;
}

static int dx_paragraph_is_math(const dxnode *p) {
    const dxnode *pr = dx_child(p, "ppr");
    const dxnode *jc = pr ? dx_child(pr, "jc") : NULL;
    const char *jv = jc ? dx_attr(jc, "val") : NULL;
    int runs_with_text = 0, math_runs = 0;
    const dxnode *c;
    if (!jv || strcmp(jv, "center") != 0) return 0;
    for (c = p->first; c; c = c->next) {
        if (c->is_text || !c->name || strcmp(c->name, "r") != 0) continue;
        {
            yamd_md_buf t;
            dxrunstyle st;
            yamd_md_buf_init(&t);
            dx_all_text(c, &t);
            dx_parse_rpr(dx_child(c, "rpr"), &st);
            if (t.len > 0) {
                runs_with_text++;
                if (st.math) math_runs++;
            }
            yamd_md_buf_free(&t);
        }
    }
    return runs_with_text > 0 && runs_with_text == math_runs;
}

static void dx_render_paragraph(dximp *imp, const dxnode *p, yamd_md_buf *out) {
    char style[64];
    char *inline_md;
    int heading, code, quote;
    dx_paragraph_style(p, style, sizeof style);
    heading = dx_style_heading(style);
    code = dx_style_code(style);
    quote = dx_style_quote(style);
    (void)code;
    if (dx_paragraph_is_math(p)) {
        char *math = dx_plain_paragraph_text(p);
        dx_md_ensure_blank(out);
        (void)yamd_md_buf_puts(out, "$$\n");
        if (math) (void)yamd_md_buf_puts(out, math);
        (void)yamd_md_buf_puts(out, "\n$$\n\n");
        free(math);
        return;
    }
    inline_md = dx_render_inline_node(imp, p);
    if (!inline_md || !inline_md[0]) {
        free(inline_md);
        return;
    }
    if (heading > 0) {
        int k;
        dx_md_ensure_blank(out);
        for (k = 0; k < heading; k++) (void)yamd_md_buf_append(out, "#", 1);
        (void)yamd_md_buf_append(out, " ", 1);
        (void)yamd_md_buf_puts(out, inline_md);
        (void)yamd_md_buf_puts(out, "\n\n");
    } else if (quote) {
        const char *s = inline_md;
        size_t len = strlen(s), pos = 0;
        dx_md_ensure_blank(out);
        while (pos <= len) {
            size_t end = pos;
            while (end < len && s[end] != '\n') end++;
            (void)yamd_md_buf_puts(out, end > pos ? "> " : ">");
            if (end > pos) (void)yamd_md_buf_append(out, s + pos, end - pos);
            (void)yamd_md_buf_append(out, "\n", 1);
            if (end >= len) break;
            pos = end + 1;
        }
        (void)yamd_md_buf_append(out, "\n", 1);
    } else {
        dx_md_ensure_blank(out);
        (void)yamd_md_buf_puts(out, inline_md);
        (void)yamd_md_buf_puts(out, "\n\n");
    }
    free(inline_md);
}

static void dx_collect_cells(const dxnode *n, const dxnode **cells, int *count, int cap) {
    const dxnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) {
        if (c->is_text || !c->name) continue;
        if (strcmp(c->name, "tc") == 0) {
            if (*count < cap) cells[(*count)++] = c;
        } else if (strcmp(c->name, "sdt") == 0 || strcmp(c->name, "sdtcontent") == 0 ||
                   strcmp(c->name, "customxml") == 0) {
            dx_collect_cells(c, cells, count, cap);
        }
    }
}

static void dx_collect_rows(const dxnode *n, const dxnode **rows, int *count, int cap) {
    const dxnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) {
        if (c->is_text || !c->name) continue;
        if (strcmp(c->name, "tr") == 0) {
            if (*count < cap) rows[(*count)++] = c;
        } else if (strcmp(c->name, "sdt") == 0 || strcmp(c->name, "sdtcontent") == 0 ||
                   strcmp(c->name, "customxml") == 0 || strcmp(c->name, "tbl") == 0) {
            /* only recurse into wrappers, not into nested tables of cells */
            if (strcmp(c->name, "tbl") != 0) dx_collect_rows(c, rows, count, cap);
        }
    }
}

static char *dx_render_cell(dximp *imp, const dxnode *tc) {
    yamd_md_buf out;
    const dxnode *c;
    char *res;
    yamd_md_buf_init(&out);
    for (c = tc->first; c; c = c->next) {
        if (c->is_text || !c->name) continue;
        if (strcmp(c->name, "p") == 0) {
            char *md = dx_render_inline_node(imp, c);
            if (md && md[0]) {
                if (out.len) (void)yamd_md_buf_puts(&out, "<br>");
                (void)yamd_md_buf_puts(&out, md);
            }
            free(md);
        } else if (strcmp(c->name, "sdt") == 0 || strcmp(c->name, "sdtcontent") == 0) {
            /* nested wrapper: recurse through helper not needed for cells */
        }
    }
    res = dx_trim_copy(out.data ? out.data : "", out.len);
    yamd_md_buf_free(&out);
    return res;
}

static char *dx_render_cell_escaped(dximp *imp, const dxnode *tc) {
    char *raw = dx_render_cell(imp, tc);
    yamd_md_buf out;
    size_t i;
    char *res;
    if (!raw) return NULL;
    yamd_md_buf_init(&out);
    for (i = 0; raw[i]; i++) {
        if (raw[i] == '|') (void)yamd_md_buf_puts(&out, "\\|");
        else if (raw[i] == '\n') (void)yamd_md_buf_puts(&out, "<br>");
        else (void)yamd_md_buf_append(&out, raw + i, 1);
    }
    free(raw);
    res = dx_trim_copy(out.data ? out.data : "", out.len);
    yamd_md_buf_free(&out);
    return res;
}

static int dx_cell_align(const dxnode *tc) {
    const dxnode *c;
    for (c = tc->first; c; c = c->next) {
        if (!c->is_text && c->name && strcmp(c->name, "p") == 0) {
            const dxnode *pr = dx_child(c, "ppr");
            const dxnode *jc = pr ? dx_child(pr, "jc") : NULL;
            const char *v = jc ? dx_attr(jc, "val") : NULL;
            if (v) {
                if (strcmp(v, "center") == 0) return 2;
                if (strcmp(v, "right") == 0) return 3;
                if (strcmp(v, "left") == 0) return 1;
            }
        }
    }
    return 0;
}

static void dx_render_table(dximp *imp, const dxnode *tbl, yamd_md_buf *out) {
    const dxnode *rows[256];
    int row_count = 0, cols = 0, r, c;
    dx_collect_rows(tbl, rows, &row_count, 256);
    if (row_count == 0) return;
    for (r = 0; r < row_count; r++) {
        const dxnode *cells[64];
        int count = 0;
        dx_collect_cells(rows[r], cells, &count, 64);
        if (count > cols) cols = count;
    }
    if (cols <= 0) return;
    dx_md_ensure_blank(out);
    for (r = 0; r < row_count; r++) {
        const dxnode *cells[64];
        int count = 0;
        dx_collect_cells(rows[r], cells, &count, 64);
        (void)yamd_md_buf_puts(out, "|");
        for (c = 0; c < cols; c++) {
            char *md = c < count ? dx_render_cell_escaped(imp, cells[c]) : dx_strndup("", 0);
            (void)yamd_md_buf_append(out, " ", 1);
            (void)yamd_md_buf_puts(out, md ? md : "");
            (void)yamd_md_buf_puts(out, " |");
            free(md);
        }
        (void)yamd_md_buf_append(out, "\n", 1);
        if (r == 0) {
            (void)yamd_md_buf_puts(out, "|");
            for (c = 0; c < cols; c++) {
                int al = c < count ? dx_cell_align(cells[c]) : 0;
                if (al == 2) (void)yamd_md_buf_puts(out, " :---: |");
                else if (al == 3) (void)yamd_md_buf_puts(out, " ---: |");
                else if (al == 1) (void)yamd_md_buf_puts(out, " :--- |");
                else (void)yamd_md_buf_puts(out, " --- |");
            }
            (void)yamd_md_buf_append(out, "\n", 1);
        }
    }
    (void)yamd_md_buf_append(out, "\n", 1);
}

static void dx_render_blocks(dximp *imp, const dxnode *node, yamd_md_buf *out) {
    const dxnode *c = node ? node->first : NULL;
    int active_list = 0;
    while (c) {
        if (c->is_text || !c->name) {
            c = c->next;
            continue;
        }
        if (strcmp(c->name, "p") == 0) {
            char style[64];
            dx_paragraph_style(c, style, sizeof style);
            if (dx_style_code(style)) {
                yamd_md_buf lines;
                const dxnode *q = c;
                yamd_md_buf_init(&lines);
                while (q && !q->is_text && q->name && strcmp(q->name, "p") == 0) {
                    char st2[64];
                    dx_paragraph_style(q, st2, sizeof st2);
                    if (!dx_style_code(st2)) break;
                    {
                        char *t = dx_code_paragraph_text(q);
                        if (lines.len) (void)yamd_md_buf_append(&lines, "\n", 1);
                        if (t) (void)yamd_md_buf_puts(&lines, t);
                        free(t);
                    }
                    q = q->next;
                }
                dx_append_fenced(out, lines.data ? lines.data : "",
                                 lines.data ? lines.len : 0, NULL);
                yamd_md_buf_free(&lines);
                c = q;
                continue;
            }
            {
                int num_id = 0, ilvl = 0;
                if (dx_paragraph_num(c, &num_id, &ilvl)) {
                    char *md = dx_render_inline_node(imp, c);
                    dxnum_level *lvl = dx_num_find(imp, num_id, ilvl);
                    int ordered = lvl ? lvl->ordered : 0;
                    int n = 1;
                    int i;
                    if (active_list != 0 && active_list != num_id) dx_md_ensure_blank(out);
                    active_list = num_id;
                    if (lvl) {
                        if (lvl->next == 0) lvl->next = lvl->start > 0 ? lvl->start : 1;
                        n = lvl->next++;
                    }
                    if (out->len > 0 && out->data[out->len - 1] != '\n')
                        (void)yamd_md_buf_append(out, "\n", 1);
                    for (i = 0; i < ilvl * 2; i++) (void)yamd_md_buf_append(out, " ", 1);
                    if (ordered) {
                        char mk[32];
                        snprintf(mk, sizeof mk, "%d. ", n);
                        (void)yamd_md_buf_puts(out, mk);
                    } else {
                        (void)yamd_md_buf_puts(out, "- ");
                    }
                    (void)yamd_md_buf_puts(out, md ? md : "");
                    (void)yamd_md_buf_append(out, "\n", 1);
                    free(md);
                } else {
                    active_list = 0;
                    dx_render_paragraph(imp, c, out);
                }
            }
        } else if (strcmp(c->name, "tbl") == 0) {
            dx_render_table(imp, c, out);
        } else if (strcmp(c->name, "sdt") == 0 || strcmp(c->name, "sdtcontent") == 0 ||
                   strcmp(c->name, "customxml") == 0) {
            dx_render_blocks(imp, c, out);
        }
        c = c->next;
    }
}

static void dx_parse_footnotes_xml(dximp *imp, const char *xml, size_t len) {
    dxctx x;
    memset(&x, 0, sizeof x);
    x.root = dx_new(&x, 0);
    if (!x.root) return;
    if (!dx_parse_xml(xml, len, &x)) {
        dx_free_node(x.root);
        return;
    }
    {
        /* iterative walk through the tree looking for <footnote> elements */
        dxnode *stack[512];
        int sp = 0;
        stack[sp++] = x.root;
        while (sp > 0) {
            dxnode *n = stack[--sp];
            dxnode *ch;
            if (!n->is_text && n->name && strcmp(n->name, "footnote") == 0) {
                const char *idv = dx_attr(n, "id");
                int id = idv ? atoi(idv) : 0;
                if (id > 0) {
                    const dxnode *p;
                    yamd_md_buf b;
                    yamd_md_buf_init(&b);
                    for (p = n->first; p; p = p->next) {
                        if (!p->is_text && p->name && strcmp(p->name, "p") == 0) {
                            char *md = dx_render_inline_node(imp, p);
                            if (md && md[0]) {
                                if (b.len) (void)yamd_md_buf_append(&b, " ", 1);
                                {
                                    size_t i;
                                    for (i = 0; md[i]; i++)
                                        (void)yamd_md_buf_append(&b, md[i] == '\n' ? " " : &md[i],
                                                                 md[i] == '\n' ? 1 : 1);
                                }
                            }
                            free(md);
                        }
                    }
                    if (b.data) b.data[b.len] = '\0';
                    dx_add_note(imp, id, b.data ? b.data : "");
                    yamd_md_buf_free(&b);
                }
                continue;
            }
            for (ch = n->first; ch; ch = ch->next) {
                if (sp < 512) stack[sp++] = ch;
            }
        }
    }
    dx_free_node(x.root);
}

static void dx_read_part(const yamd_zip_reader *zip, const char *name, char **out, size_t *len) {
    unsigned char *data = NULL;
    size_t dlen = 0;
    *out = NULL;
    *len = 0;
    if (!yamd_zip_reader_read(zip, name, &data, &dlen)) return;
    *out = (char *)data;
    *len = dlen;
}

int yamd_import_docx_to_markdown(const unsigned char *data, size_t len, char **out,
                                 size_t *out_len, char *err, size_t err_cap) {
    yamd_zip_reader *zip;
    char *doc_xml = NULL, *rel_xml = NULL, *num_xml = NULL, *fn_xml = NULL;
    size_t doc_len = 0, rel_len = 0, num_len = 0, fn_len = 0;
    dxctx x;
    dximp imp;
    yamd_md_buf md;
    const dxnode *body = NULL;
    int ok = 0;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!data && len > 0)) {
        docx_error(err, err_cap, "invalid input");
        return 0;
    }
    zip = yamd_zip_reader_open(data, len);
    if (!zip) {
        docx_error(err, err_cap, "invalid docx");
        return 0;
    }
    dx_read_part(zip, "word/document.xml", &doc_xml, &doc_len);
    if (!doc_xml) {
        yamd_zip_reader_close(zip);
        docx_error(err, err_cap, "invalid docx");
        return 0;
    }
    dx_read_part(zip, "word/_rels/document.xml.rels", &rel_xml, &rel_len);
    dx_read_part(zip, "word/numbering.xml", &num_xml, &num_len);
    dx_read_part(zip, "word/footnotes.xml", &fn_xml, &fn_len);
    yamd_zip_reader_close(zip);
    memset(&x, 0, sizeof x);
    memset(&imp, 0, sizeof imp);
    x.root = dx_new(&x, 0);
    if (!x.root || !dx_parse_xml(doc_xml, doc_len, &x)) {
        docx_error(err, err_cap, "invalid docx");
        goto done;
    }
    {
        const dxnode *c;
        for (c = x.root->first; c; c = c->next) {
            if (!c->is_text && c->name && strcmp(c->name, "document") == 0) {
                body = dx_child(c, "body");
                break;
            }
        }
    }
    if (!body) {
        docx_error(err, err_cap, "invalid docx");
        goto done;
    }
    if (rel_xml) {
        dxctx rx;
        memset(&rx, 0, sizeof rx);
        rx.root = dx_new(&rx, 0);
        if (rx.root && dx_parse_xml(rel_xml, rel_len, &rx)) dx_walk_rels(&imp, rx.root);
        dx_free_node(rx.root);
    }
    if (num_xml) {
        dxctx nx;
        memset(&nx, 0, sizeof nx);
        nx.root = dx_new(&nx, 0);
        if (nx.root && dx_parse_xml(num_xml, num_len, &nx)) dx_walk_numbering(&imp, nx.root);
        dx_free_node(nx.root);
    }
    if (fn_xml) dx_parse_footnotes_xml(&imp, fn_xml, fn_len);
    yamd_md_buf_init(&md);
    dx_render_blocks(&imp, body, &md);
    if (imp.note_count > 0) {
        int i;
        int has_ref = 0;
        const char *all = md.data ? md.data : "";
        for (i = 0; i < imp.note_count; i++) {
            char lbl[32];
            snprintf(lbl, sizeof lbl, "[^%d]", imp.notes[i].id);
            if (strstr(all, lbl)) has_ref = 1;
        }
        if (has_ref) {
            dx_md_ensure_blank(&md);
            for (i = 0; i < imp.note_count; i++) {
                char lbl[32];
                snprintf(lbl, sizeof lbl, "[^%d]: ", imp.notes[i].id);
                (void)yamd_md_buf_puts(&md, lbl);
                (void)yamd_md_buf_puts(&md, imp.notes[i].md ? imp.notes[i].md : "");
                (void)yamd_md_buf_append(&md, "\n", 1);
            }
        }
    }
    while (md.data && md.len > 0 && (md.data[md.len - 1] == '\n' || md.data[md.len - 1] == ' '))
        md.len--;
    if (md.data) md.data[md.len] = '\0';
    (void)yamd_md_buf_append(&md, "\n", 1);
    *out = md.data;
    *out_len = md.len;
    md.data = NULL;
    yamd_md_buf_free(&md);
    ok = 1;
done:
    dx_free_node(x.root);
    {
        int i;
        for (i = 0; i < imp.rel_count; i++) {
            free(imp.rels[i].id);
            free(imp.rels[i].target);
        }
        free(imp.rels);
        free(imp.abs_levels);
        free(imp.num_levels);
        for (i = 0; i < imp.note_count; i++) free(imp.notes[i].md);
        free(imp.notes);
    }
    free(doc_xml);
    free(rel_xml);
    free(num_xml);
    free(fn_xml);
    return ok;
}
