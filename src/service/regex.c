/* Linear-time regular expressions for in-document find and replace
 * (FR-FIND-002, TC-FIND-002/003). Compiles patterns to a Thompson NFA and runs
 * a Pike VM that deduplicates states by program counter at each input step, so
 * pathological nested quantifiers such as (a+)+$ run in O(n * m) time and never
 * backtrack exponentially. Capture registers preserve Perl-style
 * leftmost-first (greedy/lazy) semantics for $1..$N replacement expansion. */
#include "service/search.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REGEX_MAX_PROG 10000
#define REGEX_MAX_REPEAT 1000
#define REGEX_MAX_DEPTH 128
#define REGEX_MAX_CLASSES 256
#define REGEX_MAX_UTF8_LITS 16

enum {
    OP_CHAR,
    OP_CLASS,
    OP_DOT,
    OP_BOL,
    OP_EOL,
    OP_WB,
    OP_NWB,
    OP_SPLIT,
    OP_JMP,
    OP_SAVE,
    OP_MATCH
};

typedef struct {
    unsigned char op;
    unsigned char ci;
    int x;
    int y;
    int ch;
} reg_inst;

typedef struct {
    unsigned char bits[32];
    int nonascii;   /* non-ASCII codepoints match */
    int neg_utf8;   /* non-ASCII codepoints match unless listed in utf8[] */
    int n_utf8;
    char utf8[REGEX_MAX_UTF8_LITS][4];
    unsigned char utf8_len[REGEX_MAX_UTF8_LITS];
} reg_class;

struct yamd_regex {
    reg_inst *prog;
    int nprog;
    int ngroups;
    int nslots;
    reg_class *classes;
    int nclasses;
};

enum {
    N_EMPTY, N_CHAR, N_CLASS, N_DOT, N_BOL, N_EOL, N_WB, N_NWB,
    N_CONCAT, N_ALT, N_STAR, N_GROUP, N_REPEAT
};

typedef struct rnode {
    int type;
    int ch;
    int ci;
    struct rnode *a;
    struct rnode *b;
    int min, max;   /* N_REPEAT: min >= 0, max == -1 means unbounded */
    int greedy;
    int gidx;
} rnode;

typedef struct {
    const char *pat;
    size_t len;
    size_t pos;
    int ci;
    int groups;
    int depth;
    rnode **nodes;
    int n_nodes, cap_nodes;
    reg_class *classes;
    int n_classes, cap_classes;
    int failed;
    char err[128];
} rparser;

static int rx_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int rx_is_word(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') || c == '_';
}

static size_t rx_utf8_len(const char *text, size_t len, size_t pos) {
    unsigned char c, i;
    size_t n = 1, k;
    if (pos >= len) return 1;
    c = (unsigned char)text[pos];
    if (c >= 0xF0) n = 4;
    else if (c >= 0xE0) n = 3;
    else if (c >= 0xC0) n = 2;
    if (pos + n > len) return 1;
    for (k = 1; k < n; k++) {
        i = (unsigned char)text[pos + k];
        if ((i & 0xC0) != 0x80) return 1;
    }
    return n;
}

static void r_fail(rparser *p, const char *msg) {
    if (p->failed) return;
    p->failed = 1;
    snprintf(p->err, sizeof p->err, "%s", msg);
}

static rnode *r_new_node(rparser *p, int type) {
    rnode *n;
    if (p->failed) return NULL;
    if (p->n_nodes == p->cap_nodes) {
        int nc = p->cap_nodes ? p->cap_nodes * 2 : 64;
        rnode **nn = (rnode **)realloc(p->nodes, sizeof(rnode *) * (size_t)nc);
        if (!nn) {
            r_fail(p, "out of memory");
            return NULL;
        }
        p->nodes = nn;
        p->cap_nodes = nc;
    }
    n = (rnode *)calloc(1, sizeof *n);
    if (!n) {
        r_fail(p, "out of memory");
        return NULL;
    }
    n->type = type;
    n->greedy = 1;
    p->nodes[p->n_nodes++] = n;
    return n;
}

static rnode *r_unary(rparser *p, int type, rnode *child) {
    rnode *n = r_new_node(p, type);
    if (n) n->a = child;
    return n;
}

static rnode *r_binary(rparser *p, int type, rnode *a, rnode *b) {
    rnode *n = r_new_node(p, type);
    if (n) { n->a = a; n->b = b; }
    return n;
}

static int r_new_class(rparser *p) {
    reg_class *cc;
    if (p->n_classes >= REGEX_MAX_CLASSES) {
        r_fail(p, "too many character classes");
        return -1;
    }
    if (p->n_classes == p->cap_classes) {
        int nc = p->cap_classes ? p->cap_classes * 2 : 16;
        reg_class *tmp = (reg_class *)realloc(p->classes, sizeof(reg_class) * (size_t)nc);
        if (!tmp) {
            r_fail(p, "out of memory");
            return -1;
        }
        p->classes = tmp;
        p->cap_classes = nc;
    }
    cc = &p->classes[p->n_classes];
    memset(cc, 0, sizeof *cc);
    return p->n_classes++;
}

static void r_class_bit(reg_class *cc, unsigned char b) {
    cc->bits[b >> 3] |= (unsigned char)(1u << (b & 7));
}

static int r_class_has_bit(const reg_class *cc, unsigned char b) {
    return (cc->bits[b >> 3] >> (b & 7)) & 1;
}

static void r_class_range(reg_class *cc, int lo, int hi) {
    int i;
    if (lo < 0) lo = 0;
    if (hi > 255) hi = 255;
    for (i = lo; i <= hi; i++) r_class_bit(cc, (unsigned char)i);
}

static void r_class_add_utf8(reg_class *cc, const char *s, size_t n) {
    size_t copy = n < 4 ? n : 4;
    if (cc->n_utf8 >= REGEX_MAX_UTF8_LITS) return;
    memcpy(cc->utf8[cc->n_utf8], s, copy);
    cc->utf8_len[cc->n_utf8] = (unsigned char)copy;
    cc->n_utf8++;
}

/* Fills `bits` (256 entries, 1 = match) for \d \D \w \W \s \S; returns the
 * non-ASCII behaviour (1 for negated classes, 0 for ASCII-only). */
static int r_shorthand_bits(int esc, unsigned char *bits) {
    int i;
    int neg = (esc == 'D' || esc == 'W' || esc == 'S');
    int base = rx_lower(esc);
    memset(bits, 0, 256);
    for (i = 0; i < 128; i++) {
        int ok = 0;
        if (base == 'd') ok = (i >= '0' && i <= '9');
        else if (base == 'w') ok = rx_is_word((unsigned char)i);
        else if (base == 's') ok = (i == ' ' || i == '\t' || i == '\n' || i == '\r' || i == '\f' || i == '\v');
        if (neg) ok = !ok;
        bits[i] = (unsigned char)(ok ? 1 : 0);
    }
    return neg;
}

static void r_class_merge_bits(reg_class *cc, const unsigned char *bits, int nonascii) {
    int i;
    for (i = 0; i < 128; i++) {
        if (bits[i]) r_class_bit(cc, (unsigned char)i);
    }
    if (nonascii) cc->nonascii = 1;
}

static void r_class_invert(reg_class *cc) {
    int i;
    for (i = 0; i < 32; i++) cc->bits[i] = (unsigned char)~cc->bits[i];
    cc->nonascii = cc->nonascii ? 0 : 1;
    cc->neg_utf8 = cc->nonascii;
}

static int r_hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Reads one character-class item after '[' or '-' (escapes included).
 * Shorthand classes (\d etc.) are merged into cc directly and set *shorthand=1;
 * ASCII bytes return 0..255; multi-byte UTF-8 characters return 0x10000 | len
 * with cc->pos advanced past the sequence. */
static int r_class_item(rparser *p, reg_class *cc, int *shorthand) {
    int c, out = 0;
    *shorthand = 0;
    if (p->pos >= p->len) return -1;
    c = (unsigned char)p->pat[p->pos];
    if (c == '\\') {
        unsigned char bits[256];
        p->pos++;
        if (p->pos >= p->len) {
            r_fail(p, "trailing backslash");
            return -1;
        }
        c = (unsigned char)p->pat[p->pos++];
        if (c == 'd' || c == 'D' || c == 'w' || c == 'W' || c == 's' || c == 'S') {
            int na = r_shorthand_bits(c, bits);
            r_class_merge_bits(cc, bits, na);
            *shorthand = 1;
            return 0;
        }
        switch (c) {
        case 'n': out = '\n'; break;
        case 'r': out = '\r'; break;
        case 't': out = '\t'; break;
        case 'f': out = '\f'; break;
        case 'v': out = '\v'; break;
        case 'b': out = 8; break;
        case 'x': {
            if (p->pos + 2 <= p->len) {
                int h1 = r_hexval((unsigned char)p->pat[p->pos]);
                int h2 = r_hexval((unsigned char)p->pat[p->pos + 1]);
                if (h1 >= 0 && h2 >= 0) {
                    out = h1 * 16 + h2;
                    p->pos += 2;
                    break;
                }
            }
            out = 'x';
            break;
        }
        default: out = c; break;
        }
        return out;
    }
    p->pos++;
    if (c >= 0x80) {
        size_t clen = rx_utf8_len(p->pat, p->len, p->pos - 1);
        p->pos = (p->pos - 1) + clen;
        return (int)(0x10000 | clen);
    }
    return c;
}

static int r_parse_class(rparser *p) {
    int idx, neg = 0;
    reg_class *cc;
    int first = 1;
    idx = r_new_class(p);
    if (idx < 0) return 0;
    cc = &p->classes[idx];
    if (p->pos < p->len && p->pat[p->pos] == '^') {
        neg = 1;
        p->pos++;
    }
    while (p->pos < p->len) {
        int a, as = 0;
        if (p->pat[p->pos] == ']' && !first) {
            p->pos++;
            if (neg) r_class_invert(cc);
            return idx;
        }
        first = 0;
        a = r_class_item(p, cc, &as);
        if (p->failed) return -1;
        if (as) continue;
        /* Range a-b (a literal '-' at the end is not a range). */
        if (p->pos + 1 < p->len && p->pat[p->pos] == '-' && p->pat[p->pos + 1] != ']') {
            int b, bs = 0;
            p->pos++; /* '-' */
            b = r_class_item(p, cc, &bs);
            if (p->failed) return -1;
            if (bs || a >= 0x10000 || b >= 0x10000) {
                r_fail(p, "invalid range in character class");
                return -1;
            }
            if (a < 0 || b < 0 || a > b) {
                r_fail(p, "invalid range in character class");
                return -1;
            }
            r_class_range(cc, a, b);
            continue;
        }
        if (a >= 0x10000) {
            size_t clen = (size_t)(a & 0xFF);
            size_t start = p->pos - clen;
            r_class_add_utf8(cc, p->pat + start, clen);
        } else if (a >= 0) {
            r_class_bit(cc, (unsigned char)a);
        }
    }
    r_fail(p, "unclosed '['");
    return -1;
}

static rnode *r_parse_alt(rparser *p);

/* Returns 1 and consumes a valid {m}, {m,}, {m,n} quantifier, or returns 0
 * without consuming anything when '{' starts a literal brace. */
static int r_try_brace(rparser *p, int *min_out, int *max_out) {
    size_t q = p->pos + 1;
    long m = 0, n = -1;
    int digits = 0;
    if (q >= p->len || p->pat[p->pos] != '{') return 0;
    if (p->pat[q] < '0' || p->pat[q] > '9') return 0;
    while (q < p->len && p->pat[q] >= '0' && p->pat[q] <= '9') {
        m = m * 10 + (p->pat[q] - '0');
        if (m > 1000000) { r_fail(p, "repetition count too large"); return 0; }
        q++;
        digits = 1;
    }
    if (!digits) return 0;
    if (q < p->len && p->pat[q] == ',') {
        q++;
        if (q < p->len && p->pat[q] >= '0' && p->pat[q] <= '9') {
            n = 0;
            while (q < p->len && p->pat[q] >= '0' && p->pat[q] <= '9') {
                n = n * 10 + (p->pat[q] - '0');
                if (n > 1000000) { r_fail(p, "repetition count too large"); return 0; }
                q++;
            }
        }
    } else {
        n = m;
    }
    if (q >= p->len || p->pat[q] != '}') {
        r_fail(p, "invalid repetition");
        return 0;
    }
    if (m > REGEX_MAX_REPEAT || n > REGEX_MAX_REPEAT || (n != -1 && n < m)) {
        r_fail(p, "invalid repetition range");
        return 0;
    }
    p->pos = q + 1;
    *min_out = (int)m;
    *max_out = (int)n;
    return 1;
}

static rnode *r_parse_atom(rparser *p) {
    int c;
    rnode *n = NULL;
    if (p->pos >= p->len) return r_new_node(p, N_EMPTY);
    c = (unsigned char)p->pat[p->pos++];
    switch (c) {
    case '(': {
        int gidx = 0, save_ci = p->ci;
        if (p->depth >= REGEX_MAX_DEPTH) {
            r_fail(p, "group nesting too deep");
            return NULL;
        }
        p->depth++;
        if (p->pos < p->len && p->pat[p->pos] == '?') {
            p->pos++;
            if (p->pos < p->len && p->pat[p->pos] == ':') {
                p->pos++;
                n = r_parse_alt(p);
            } else {
                int neg_flag = 0, got_i = 0;
                if (p->pos < p->len && p->pat[p->pos] == '-') {
                    neg_flag = 1;
                    p->pos++;
                }
                if (p->pos < p->len && p->pat[p->pos] == 'i') {
                    got_i = 1;
                    p->ci = neg_flag ? 0 : 1;
                    p->pos++;
                }
                if (!got_i) {
                    r_fail(p, "unsupported (?...) group syntax");
                } else if (p->pos < p->len && p->pat[p->pos] == ')') {
                    p->pos++;
                    p->depth--;
                    return r_new_node(p, N_EMPTY);
                } else if (p->pos < p->len && p->pat[p->pos] == ':') {
                    p->pos++;
                    n = r_parse_alt(p);
                } else {
                    r_fail(p, "invalid (?i...) flag syntax");
                }
            }
        } else {
            gidx = ++p->groups;
            if (gidx > YAMD_REGEX_MAX_GROUPS) r_fail(p, "too many capture groups");
            n = r_parse_alt(p);
        }
        if (!p->failed) {
            if (p->pos >= p->len || p->pat[p->pos] != ')') {
                r_fail(p, "unmatched '('");
            } else {
                p->pos++;
            }
        }
        p->ci = save_ci;
        p->depth--;
        if (p->failed) return NULL;
        if (gidx > 0) {
            rnode *g = r_new_node(p, N_GROUP);
            if (g) { g->a = n; g->gidx = gidx; }
            return g;
        }
        return n ? n : r_new_node(p, N_EMPTY);
    }
    case '[': {
        int idx = r_parse_class(p);
        if (idx < 0) return NULL;
        n = r_new_node(p, N_CLASS);
        if (n) n->ch = idx;
        return n;
    }
    case '.':
        return r_new_node(p, N_DOT);
    case '^':
        return r_new_node(p, N_BOL);
    case '$':
        return r_new_node(p, N_EOL);
    case '*': case '+': case '?':
        r_fail(p, "quantifier without target");
        return NULL;
    case '\\': {
        int e;
        unsigned char bits[256];
        if (p->pos >= p->len) {
            r_fail(p, "trailing backslash");
            return NULL;
        }
        e = (unsigned char)p->pat[p->pos++];
        if (e == 'b') return r_new_node(p, N_WB);
        if (e == 'B') return r_new_node(p, N_NWB);
        if (e == 'd' || e == 'D' || e == 'w' || e == 'W' || e == 's' || e == 'S') {
            int idx = r_new_class(p);
            int na;
            if (idx < 0) return NULL;
            na = r_shorthand_bits(e, bits);
            r_class_merge_bits(&p->classes[idx], bits, na);
            n = r_new_node(p, N_CLASS);
            if (n) n->ch = idx;
            return n;
        }
        switch (e) {
        case 'n': c = '\n'; break;
        case 'r': c = '\r'; break;
        case 't': c = '\t'; break;
        case 'f': c = '\f'; break;
        case 'v': c = '\v'; break;
        case 'x': {
            if (p->pos + 2 <= p->len) {
                int h1 = r_hexval((unsigned char)p->pat[p->pos]);
                int h2 = r_hexval((unsigned char)p->pat[p->pos + 1]);
                if (h1 >= 0 && h2 >= 0) {
                    c = h1 * 16 + h2;
                    p->pos += 2;
                    break;
                }
            }
            c = 'x';
            break;
        }
        default:
            if (e >= '1' && e <= '9') {
                r_fail(p, "backreferences are not supported");
                return NULL;
            }
            c = e;
            break;
        }
        n = r_new_node(p, N_CHAR);
        if (n) { n->ch = c; n->ci = (p->ci && c < 0x80) ? 1 : 0; }
        return n;
    }
    default:
        n = r_new_node(p, N_CHAR);
        if (n) { n->ch = c; n->ci = (!p->ci || c >= 0x80) ? 0 : 1; }
        return n;
    }
}

static rnode *r_parse_seq(rparser *p) {
    rnode *seq = NULL;
    while (p->pos < p->len && p->pat[p->pos] != '|' && p->pat[p->pos] != ')' && !p->failed) {
        rnode *atom = r_parse_atom(p);
        if (!atom || p->failed) break;
        for (;;) {
            int t = -1, mn = 0, mx = 0, greedy = 1;
            if (p->pos >= p->len) break;
            char qc = p->pat[p->pos];
            if (qc == '*') { t = N_STAR; p->pos++; }
            else if (qc == '+') { mn = 1; mx = -1; t = N_REPEAT; p->pos++; }
            else if (qc == '?') { mn = 0; mx = 1; t = N_REPEAT; p->pos++; }
            else if (qc == '{') {
                size_t save = p->pos;
                if (!r_try_brace(p, &mn, &mx)) {
                    if (p->failed) p->pos = save;
                    break;
                }
                t = N_REPEAT;
            } else break;
            if (t == N_STAR) {
                atom = r_unary(p, N_STAR, atom);
            } else {
                rnode *rn = r_new_node(p, N_REPEAT);
                if (rn) {
                    rn->a = atom; rn->min = mn; rn->max = mx;
                    atom = rn;
                }
            }
            if (p->pos < p->len && p->pat[p->pos] == '?') {
                greedy = 0;
                p->pos++;
            }
            if (atom && !greedy) atom->greedy = 0;
            if (p->failed) break;
        }
        seq = seq ? r_binary(p, N_CONCAT, seq, atom) : atom;
    }
    return seq ? seq : r_new_node(p, N_EMPTY);
}

static rnode *r_parse_alt(rparser *p) {
    rnode *left = r_parse_seq(p);
    while (!p->failed && p->pos < p->len && p->pat[p->pos] == '|') {
        rnode *right;
        p->pos++;
        right = r_parse_seq(p);
        left = r_binary(p, N_ALT, left, right);
    }
    return left;
}

typedef struct {
    reg_inst *prog;
    int n, cap;
    reg_class *classes;
    int failed;
} remit;

static int e_inst(remit *em, int op, int x, int y, int ch, int ci) {
    reg_inst *in;
    if (em->failed) return 0;
    if (em->n >= REGEX_MAX_PROG) {
        em->failed = 1;
        return 0;
    }
    if (em->n == em->cap) {
        int nc = em->cap ? em->cap * 2 : 128;
        reg_inst *ni = (reg_inst *)realloc(em->prog, sizeof(reg_inst) * (size_t)nc);
        if (!ni) { em->failed = 1; return 0; }
        em->prog = ni;
        em->cap = nc;
    }
    in = &em->prog[em->n];
    in->op = (unsigned char)op;
    in->ci = (unsigned char)ci;
    in->x = x;
    in->y = y;
    in->ch = ch;
    return em->n++;
}

static void e_node(remit *em, const rnode *n) {
    int s, l, j, i;
    if (em->failed || !n) return;
    switch (n->type) {
    case N_EMPTY:
        break;
    case N_CHAR:
        e_inst(em, OP_CHAR, 0, 0, n->ch, n->ci);
        break;
    case N_CLASS:
        e_inst(em, OP_CLASS, 0, 0, n->ch, 0);
        break;
    case N_DOT:
        e_inst(em, OP_DOT, 0, 0, 0, 0);
        break;
    case N_BOL:
        e_inst(em, OP_BOL, 0, 0, 0, 0);
        break;
    case N_EOL:
        e_inst(em, OP_EOL, 0, 0, 0, 0);
        break;
    case N_WB:
        e_inst(em, OP_WB, 0, 0, 0, 0);
        break;
    case N_NWB:
        e_inst(em, OP_NWB, 0, 0, 0, 0);
        break;
    case N_CONCAT:
        e_node(em, n->a);
        e_node(em, n->b);
        break;
    case N_ALT: {
        int a_start, b_start, end;
        s = e_inst(em, OP_SPLIT, 0, 0, 0, 0);
        a_start = em->n;
        e_node(em, n->a);
        j = e_inst(em, OP_JMP, 0, 0, 0, 0);
        b_start = em->n;
        e_node(em, n->b);
        end = em->n;
        if (!em->failed) {
            em->prog[s].x = a_start;
            em->prog[s].y = b_start;
            em->prog[j].x = end;
        }
        break;
    }
    case N_STAR: {
        l = em->n;
        s = e_inst(em, OP_SPLIT, 0, 0, 0, 0);
        e_node(em, n->a);
        e_inst(em, OP_JMP, l, 0, 0, 0);
        if (!em->failed) {
            if (n->greedy) { em->prog[s].x = l + 1; em->prog[s].y = em->n; }
            else { em->prog[s].x = em->n; em->prog[s].y = l + 1; }
        }
        break;
    }
    case N_GROUP:
        e_inst(em, OP_SAVE, n->gidx * 2, 0, 0, 0);
        e_node(em, n->a);
        e_inst(em, OP_SAVE, n->gidx * 2 + 1, 0, 0, 0);
        break;
    case N_REPEAT:
        for (i = 0; i < n->min && !em->failed; i++) e_node(em, n->a);
        if (em->failed) break;
        if (n->max < 0) {
            l = em->n;
            s = e_inst(em, OP_SPLIT, 0, 0, 0, 0);
            e_node(em, n->a);
            e_inst(em, OP_JMP, l, 0, 0, 0);
            if (!em->failed) {
                if (n->greedy) { em->prog[s].x = l + 1; em->prog[s].y = em->n; }
                else { em->prog[s].x = em->n; em->prog[s].y = l + 1; }
            }
        } else {
            for (i = n->min; i < n->max && !em->failed; i++) {
                int end_opt;
                s = e_inst(em, OP_SPLIT, 0, 0, 0, 0);
                e_node(em, n->a);
                end_opt = em->n;
                if (!em->failed) {
                    if (n->greedy) { em->prog[s].x = s + 1; em->prog[s].y = end_opt; }
                    else { em->prog[s].x = end_opt; em->prog[s].y = s + 1; }
                }
            }
        }
        break;
    default:
        break;
    }
}

yamd_regex *yamd_regex_compile(const char *pattern, int case_sensitive,
                               char *err, size_t err_cap) {
    rparser p;
    remit em;
    yamd_regex *re = NULL;
    rnode *root;
    size_t plen, i;

    if (err && err_cap) err[0] = '\0';
    if (!pattern) pattern = "";
    plen = strlen(pattern);
    memset(&p, 0, sizeof p);
    memset(&em, 0, sizeof em);
    p.pat = pattern;
    p.len = plen;
    p.ci = case_sensitive ? 0 : 1;
    if (plen > 2048) {
        if (err && err_cap) snprintf(err, err_cap, "pattern too long");
        return NULL;
    }

    root = r_parse_alt(&p);
    if (!p.failed && p.pos < p.len) {
        if (p.pat[p.pos] == ')') r_fail(&p, "unmatched ')'");
        else r_fail(&p, "invalid pattern");
    }
    if (p.failed) goto fail;

    e_inst(&em, OP_SAVE, 0, 0, 0, 0);
    e_node(&em, root);
    e_inst(&em, OP_SAVE, 1, 0, 0, 0);
    e_inst(&em, OP_MATCH, 0, 0, 0, 0);
    if (em.failed || em.n < 4) {
        if (err && err_cap) snprintf(err, err_cap, "regex is too complex");
        goto fail;
    }

    re = (yamd_regex *)calloc(1, sizeof *re);
    if (!re) goto fail;
    re->prog = (reg_inst *)malloc(sizeof(reg_inst) * (size_t)em.n);
    if (!re->prog) { free(re); re = NULL; goto fail; }
    memcpy(re->prog, em.prog, sizeof(reg_inst) * (size_t)em.n);
    re->nprog = em.n;
    re->ngroups = p.groups;
    re->nslots = 2 * (p.groups + 1);
    re->nclasses = p.n_classes;
    re->classes = (reg_class *)malloc(sizeof(reg_class) * (size_t)(p.n_classes > 0 ? p.n_classes : 1));
    if (!re->classes) { free(re->prog); free(re); re = NULL; goto fail; }
    if (p.n_classes > 0) memcpy(re->classes, p.classes, sizeof(reg_class) * (size_t)p.n_classes);

    for (i = 0; i < (size_t)p.n_nodes; i++) free(p.nodes[i]);
    free(p.nodes);
    free(p.classes);
    free(em.prog);
    return re;

fail:
    for (i = 0; i < (size_t)p.n_nodes; i++) free(p.nodes[i]);
    free(p.nodes);
    free(p.classes);
    free(em.prog);
    if (err && err_cap && !err[0]) {
        snprintf(err, err_cap, "%s", p.err[0] ? p.err : "invalid regular expression");
    }
    return NULL;
}

void yamd_regex_free(yamd_regex *re) {
    if (!re) return;
    free(re->prog);
    free(re->classes);
    free(re);
}

typedef struct {
    int *pcs;
    size_t *caps;
    int n;
    unsigned stamp;
} tlist;

typedef struct {
    const yamd_regex *re;
    const char *text;
    size_t len;
    int nslots;
    tlist ring[5];      /* thread lists indexed by input offset % 5 */
    size_t *best;
    size_t *stack;
    int stack_cap;
    unsigned *seen;
    unsigned stamp;
} vm_ctx;

static void vm_free(vm_ctx *vm) {
    int k;
    for (k = 0; k < 5; k++) {
        free(vm->ring[k].pcs);
        free(vm->ring[k].caps);
    }
    free(vm->best);
    free(vm->stack);
    free(vm->seen);
    memset(vm, 0, sizeof *vm);
}

static int vm_init(vm_ctx *vm, const yamd_regex *re) {
    size_t nprog = (size_t)re->nprog;
    size_t nslots = (size_t)re->nslots;
    int k;
    memset(vm, 0, sizeof *vm);
    vm->re = re;
    vm->nslots = re->nslots;
    for (k = 0; k < 5; k++) {
        vm->ring[k].pcs = (int *)malloc(sizeof(int) * nprog);
        vm->ring[k].caps = (size_t *)malloc(sizeof(size_t) * nprog * nslots);
        if (!vm->ring[k].pcs || !vm->ring[k].caps) {
            vm_free(vm);
            return 0;
        }
    }
    vm->best = (size_t *)malloc(sizeof(size_t) * nslots);
    vm->stack = (size_t *)malloc(sizeof(size_t) * (nprog + 1) * (nslots + 1));
    vm->seen = (unsigned *)calloc(nprog, sizeof(unsigned));
    if (!vm->best || !vm->stack || !vm->seen) {
        vm_free(vm);
        return 0;
    }
    vm->stack_cap = (int)(nprog + 1);
    vm->stamp = 0;
    return 1;
}

static unsigned vm_next_stamp(vm_ctx *vm) {
    vm->stamp++;
    if (vm->stamp == 0) {
        memset(vm->seen, 0, sizeof(unsigned) * (size_t)vm->re->nprog);
        vm->stamp = 1;
    }
    return vm->stamp;
}

/* Adds a thread at pc with captures cap, expanding epsilon transitions in
 * priority order into `l` (deduplicated by l->stamp). */
static void vm_add_thread(vm_ctx *vm, tlist *l, int pc0, const size_t *cap0, size_t pos) {
    const yamd_regex *re = vm->re;
    const char *text = vm->text;
    size_t len = vm->len;
    int nslots = vm->nslots;
    size_t stride = (size_t)(nslots + 1);
    size_t sp = 0;
    size_t cap_tmp[2 * (YAMD_REGEX_MAX_GROUPS + 1)];

    memcpy(vm->stack, &pc0, sizeof(int));
    memcpy(vm->stack + 1, cap0, sizeof(size_t) * (size_t)nslots);
    sp = 1;

    while (sp > 0) {
        size_t *frame;
        int pc;
        sp--;
        frame = vm->stack + sp * stride;
        memcpy(&pc, frame, sizeof(int));
        if (vm->seen[pc] == l->stamp) continue;
        vm->seen[pc] = l->stamp;
        memcpy(cap_tmp, frame + 1, sizeof(size_t) * (size_t)nslots);

        for (;;) {
            const reg_inst *in = &re->prog[pc];
            switch (in->op) {
            case OP_JMP:
                pc = in->x;
                if (vm->seen[pc] == l->stamp) goto next_frame;
                vm->seen[pc] = l->stamp;
                continue;
            case OP_SPLIT:
                /* Push lower-priority branch (y) first so x runs first. */
                if (sp < (size_t)vm->stack_cap) {
                    size_t *dst = vm->stack + sp * stride;
                    memcpy(dst, &in->y, sizeof(int));
                    memcpy(dst + 1, cap_tmp, sizeof(size_t) * (size_t)nslots);
                    sp++;
                }
                pc = in->x;
                if (vm->seen[pc] == l->stamp) goto next_frame;
                vm->seen[pc] = l->stamp;
                continue;
            case OP_SAVE:
                if (in->x >= 0 && in->x < nslots) cap_tmp[in->x] = pos;
                pc++;
                if (vm->seen[pc] == l->stamp) goto next_frame;
                vm->seen[pc] = l->stamp;
                continue;
            case OP_BOL:
                if (pos == 0 || text[pos - 1] == '\n') {
                    pc++;
                    if (vm->seen[pc] == l->stamp) goto next_frame;
                    vm->seen[pc] = l->stamp;
                    continue;
                }
                goto next_frame;
            case OP_EOL:
                if (pos == len || text[pos] == '\n' ||
                    (text[pos] == '\r' && pos + 1 < len && text[pos + 1] == '\n')) {
                    pc++;
                    if (vm->seen[pc] == l->stamp) goto next_frame;
                    vm->seen[pc] = l->stamp;
                    continue;
                }
                goto next_frame;
            case OP_WB:
            case OP_NWB: {
                int lw = pos > 0 && rx_is_word((unsigned char)text[pos - 1]);
                int rw = pos < len && rx_is_word((unsigned char)text[pos]);
                int is_wb = (lw != rw);
                if ((in->op == OP_WB && is_wb) || (in->op == OP_NWB && !is_wb)) {
                    pc++;
                    if (vm->seen[pc] == l->stamp) goto next_frame;
                    vm->seen[pc] = l->stamp;
                    continue;
                }
                goto next_frame;
            }
            default:
                if (l->n < re->nprog) {
                    size_t idx = (size_t)l->n;
                    l->pcs[idx] = pc;
                    memcpy(l->caps + idx * (size_t)nslots, cap_tmp,
                           sizeof(size_t) * (size_t)nslots);
                    l->n++;
                }
                goto next_frame;
            }
        }
    next_frame:
        continue;
    }
}

/* Returns byte length consumed by a match at pos, or 0 when no match. */
static size_t vm_consume(const yamd_regex *re, const reg_inst *in,
                         const char *text, size_t len, size_t pos) {
    switch (in->op) {
    case OP_CHAR: {
        unsigned char c = (unsigned char)text[pos];
        int target = in->ch;
        if (in->ci) {
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
            target = rx_lower(target);
        }
        return (int)c == target ? 1 : 0;
    }
    case OP_CLASS: {
        const reg_class *cc = &re->classes[in->ch];
        unsigned char c = (unsigned char)text[pos];
        if (c < 0x80) return r_class_has_bit(cc, c) ? 1 : 0;
        if (cc->n_utf8 > 0) {
            int k;
            for (k = 0; k < cc->n_utf8; k++) {
                size_t cl = cc->utf8_len[k];
                if (pos + cl <= len && memcmp(text + pos, cc->utf8[k], cl) == 0)
                    return cc->neg_utf8 ? 0 : cl;
            }
        }
        if (cc->nonascii) return rx_utf8_len(text, len, pos);
        return 0;
    }
    case OP_DOT:
        if (text[pos] == '\n') return 0;
        return rx_utf8_len(text, len, pos);
    default:
        return 0;
    }
}

static int vm_whole_word_ok(const char *text, size_t len, size_t s, size_t e, int whole_word) {
    if (!whole_word) return 1;
    if (s > 0 && rx_is_word((unsigned char)text[s - 1])) return 0;
    if (e < len && rx_is_word((unsigned char)text[e])) return 0;
    return 1;
}

/* Leftmost-first Pike VM search starting at or after `start`. When `anchored`
 * is set, only matches beginning exactly at `start` are considered. */
static int vm_search(vm_ctx *vm, const char *text, size_t len, size_t start,
                     int anchored, int whole_word, size_t *slots_out) {
    const yamd_regex *re = vm->re;
    size_t p, init_cap[2 * (YAMD_REGEX_MAX_GROUPS + 1)];
    int matched = 0, s, i, k;
    size_t nslots = (size_t)vm->nslots;

    for (s = 0; s < (int)nslots; s++) init_cap[s] = SIZE_MAX;
    vm->text = text;
    vm->len = len;
    for (k = 0; k < 5; k++) {
        vm->ring[k].n = 0;
        vm->ring[k].stamp = vm_next_stamp(vm);
    }

    for (p = start; p <= len; p++) {
        tlist *clist = &vm->ring[p % 5];
        /* Prepare the furthest landing slot this position can reach (p+4). */
        if (p + 4 <= len) {
            tlist *far = &vm->ring[(p + 4) % 5];
            far->n = 0;
            far->stamp = vm_next_stamp(vm);
        }
        if (!matched && (!anchored || p == start)) {
            vm_add_thread(vm, clist, 0, init_cap, p);
        }
        for (i = 0; i < clist->n; i++) {
            int pc = clist->pcs[i];
            const reg_inst *in = &re->prog[pc];
            size_t *tcaps = clist->caps + (size_t)i * nslots;
            if (in->op == OP_MATCH) {
                size_t ms = tcaps[0] == SIZE_MAX ? p : tcaps[0];
                if (ms <= p && vm_whole_word_ok(text, len, ms, p, whole_word)) {
                    memcpy(vm->best, tcaps, sizeof(size_t) * nslots);
                    vm->best[0] = ms;
                    vm->best[1] = p;
                    matched = 1;
                    break;
                }
                continue;
            }
            if (p >= len) continue;
            if (in->op == OP_CHAR || in->op == OP_CLASS || in->op == OP_DOT) {
                size_t consumed = vm_consume(re, in, text, len, p);
                if (consumed > 0 && p + consumed <= len) {
                    tlist *dest = &vm->ring[(p + consumed) % 5];
                    vm_add_thread(vm, dest, pc + 1, tcaps, p + consumed);
                }
            }
        }
        if (matched) {
            int alive = 0;
            for (k = 1; k <= 4; k++) {
                if (p + (size_t)k <= len && vm->ring[(p + (size_t)k) % 5].n > 0) {
                    alive = 1;
                    break;
                }
            }
            if (!alive) break;
        }
        if (anchored && !matched) {
            int alive = 0;
            for (k = 1; k <= 4; k++) {
                if (p + (size_t)k <= len && vm->ring[(p + (size_t)k) % 5].n > 0) {
                    alive = 1;
                    break;
                }
            }
            if (!alive) break;
        }
    }
    if (matched && slots_out) memcpy(slots_out, vm->best, sizeof(size_t) * nslots);
    return matched;
}

static int span_push(yamd_text_span **items, size_t *count, size_t *cap,
                     size_t start, size_t end) {
    if (*count == *cap) {
        size_t nc = *cap ? *cap * 2 : 32;
        yamd_text_span *ni = (yamd_text_span *)realloc(*items, sizeof(yamd_text_span) * nc);
        if (!ni) return 0;
        *items = ni;
        *cap = nc;
    }
    (*items)[*count].start = start;
    (*items)[*count].end = end;
    (*count)++;
    return 1;
}

int yamd_regex_find(yamd_regex *re, const char *text, size_t len, int whole_word,
                    yamd_text_span **out) {
    vm_ctx vm;
    yamd_text_span *items = NULL;
    size_t count = 0, cap = 0, pos = 0, slots[2 * (YAMD_REGEX_MAX_GROUPS + 1)];

    if (out) *out = NULL;
    if (!out || !re || !text) return 0;
    if (!vm_init(&vm, re)) return -1;
    while (pos <= len) {
        if (!vm_search(&vm, text, len, pos, 0, whole_word, slots)) break;
        {
            size_t s = slots[0], e = slots[1];
            if (!span_push(&items, &count, &cap, s, e)) {
                free(items);
                vm_free(&vm);
                return -1;
            }
            if (e > s) {
                pos = e;
            } else {
                if (s >= len) break;
                pos = s + rx_utf8_len(text, len, s);
            }
        }
    }
    vm_free(&vm);
    if (!count) {
        free(items);
        *out = NULL;
        return 0;
    }
    *out = items;
    return count > 0x7fffffff ? 0x7fffffff : (int)count;
}

typedef struct {
    char *out;
    size_t cap;
    size_t len;
} str_buf;

static void sb_put(str_buf *sb, const char *s, size_t n) {
    size_t room = sb->cap > 0 ? sb->cap - 1 : 0;
    if (sb->len < room) {
        size_t take = room - sb->len;
        if (take > n) take = n;
        memcpy(sb->out + sb->len, s, take);
    }
    sb->len += n;
}

static void sb_group(str_buf *sb, const char *text, const size_t *slots, int nslots, int g) {
    size_t a, b;
    if (g < 0 || g * 2 + 1 >= nslots) return;
    a = slots[g * 2];
    b = slots[g * 2 + 1];
    if (a == SIZE_MAX || b == SIZE_MAX || b < a) return;
    sb_put(sb, text + a, b - a);
}

int yamd_regex_expand_at(yamd_regex *re, const char *text, size_t len,
                         size_t match_start, int whole_word,
                         const char *repl, char *out, size_t out_cap) {
    vm_ctx vm;
    size_t slots[2 * (YAMD_REGEX_MAX_GROUPS + 1)];
    size_t i, rlen;
    str_buf sb;
    int found;

    if (!out && out_cap) return -1;
    if (!re || !text || !repl || match_start > len) {
        if (out && out_cap) out[0] = '\0';
        return -1;
    }
    if (!vm_init(&vm, re)) {
        if (out && out_cap) out[0] = '\0';
        return -1;
    }
    found = vm_search(&vm, text, len, match_start, 1, whole_word, slots);
    vm_free(&vm);
    if (!found) {
        if (out && out_cap) out[0] = '\0';
        return -1;
    }

    sb.out = out;
    sb.cap = out_cap;
    sb.len = 0;
    rlen = strlen(repl);
    for (i = 0; i < rlen; i++) {
        char c = repl[i];
        if (c == '$' && i + 1 < rlen) {
            char nx = repl[i + 1];
            if (nx == '$') { sb_put(&sb, "$", 1); i++; continue; }
            if (nx == '&') { sb_group(&sb, text, slots, re->nslots, 0); i++; continue; }
            if (nx >= '0' && nx <= '9') {
                int g = nx - '0';
                size_t consumed = 2;
                if (nx != '0' && i + 2 < rlen && repl[i + 2] >= '0' && repl[i + 2] <= '9') {
                    int g2 = g * 10 + (repl[i + 2] - '0');
                    if (g2 <= re->ngroups) { g = g2; consumed = 3; }
                }
                if (g == 0 || g <= re->ngroups) {
                    sb_group(&sb, text, slots, re->nslots, g);
                    i += consumed - 1;
                    continue;
                }
            }
        } else if (c == '\\' && i + 1 < rlen) {
            char nx = repl[i + 1];
            if (nx == '\\') { sb_put(&sb, "\\", 1); i++; continue; }
            if (nx == '$') { sb_put(&sb, "$", 1); i++; continue; }
            if (nx >= '1' && nx <= '9' && nx - '0' <= re->ngroups) {
                sb_group(&sb, text, slots, re->nslots, nx - '0');
                i++;
                continue;
            }
        }
        sb_put(&sb, &c, 1);
    }
    if (out && out_cap) {
        size_t term = sb.len < out_cap - 1 ? sb.len : out_cap - 1;
        out[term] = '\0';
    }
    return sb.len > 0x7fffffff ? 0x7fffffff : (int)sb.len;
}
