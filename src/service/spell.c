#include "service/spell.h"

#include "core/md.h"
#include "support/path.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct spell_rule {
    char flag[12];
    int prefix;
    int cross;
    char strip[32];
    char add[64];
    char cond[64];
} spell_rule;

struct yamd_spell {
    char **forms;
    size_t form_count, form_cap;
    spell_rule *rules;
    size_t rule_count, rule_cap;
    int flag_mode; /* 0 single char, 1 two-char long, 2 numeric */
    char dic_path[1024];
    char learned_path[1024];
    int loaded;
};

static char *sp_dup(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static int sp_alpha(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static char sp_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

/* One word character starting at `i`: returns its byte length (1 for an
 * ASCII letter/apostrophe, 3 for a curly apostrophe U+2019) or 0. */
static int sp_word_step(const char *text, size_t len, size_t i) {
    unsigned char c;
    if (i >= len) return 0;
    c = (unsigned char)text[i];
    if (sp_alpha(c) || c == '\'') return 1;
    if (c == 0xE2 && i + 2 < len && (unsigned char)text[i + 1] == 0x80 &&
        (unsigned char)text[i + 2] == 0x99)
        return 3;
    return 0;
}

static int sp_str_ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (sp_lower(*a) != sp_lower(*b)) return 0;
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

static int sp_form_cmp(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcmp(sa, sb);
}

static int sp_add_form(yamd_spell *spell, const char *word, size_t len) {
    char *copy;
    if (!spell || !word || len == 0) return 0;
    if (spell->form_count == spell->form_cap) {
        size_t cap = spell->form_cap ? spell->form_cap * 2 : 256;
        char **grown = (char **)realloc(spell->forms, cap * sizeof *grown);
        if (!grown) return 0;
        spell->forms = grown;
        spell->form_cap = cap;
    }
    copy = sp_dup(word, len);
    if (!copy) return 0;
    spell->forms[spell->form_count++] = copy;
    return 1;
}

static int sp_add_rule(yamd_spell *spell, const spell_rule *rule) {
    if (spell->rule_count == spell->rule_cap) {
        size_t cap = spell->rule_cap ? spell->rule_cap * 2 : 64;
        spell_rule *grown = (spell_rule *)realloc(spell->rules, cap * sizeof *grown);
        if (!grown) return 0;
        spell->rules = grown;
        spell->rule_cap = cap;
    }
    spell->rules[spell->rule_count++] = *rule;
    return 1;
}

/* Reads a whole file into a NUL-terminated malloc'd buffer. */
static char *sp_read_file(const char *path, size_t *len_out) {
    FILE *f;
    long size;
    size_t got;
    char *buf;
    if (!path || !path[0]) return NULL;
    f = yamd_path_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > 64L * 1024L * 1024L) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    if (len_out) *len_out = got;
    return buf;
}

/* Parses flag tokens from `flags` on a dictionary entry. */
static int sp_flag_has(const char *flags, const char *flag, int mode) {
    size_t i;
    if (!flags || !flag || !flag[0]) return 0;
    if (mode == 0) {
        for (i = 0; flags[i]; i++)
            if (flags[i] == flag[0]) return 1;
        return 0;
    }
    if (mode == 1) {
        size_t fl = strlen(flag);
        for (i = 0; flags[i]; i += 2) {
            if (strncmp(flags + i, flag, fl) == 0) return 1;
            if (!flags[i + 1]) break;
        }
        return 0;
    }
    /* Numeric flags: comma-separated tokens. */
    {
        const char *p = flags;
        size_t fl = strlen(flag);
        while (*p) {
            const char *e = strchr(p, ',');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            if (n == fl && strncmp(p, flag, fl) == 0) return 1;
            if (!e) break;
            p = e + 1;
        }
    }
    return 0;
}

/* Matches a Hunspell condition at an anchored edge. Condition alphabet is
 * ASCII: `.` any char, `[...]`/`[^...]` classes, `^` start, `$` end. */
static int sp_class_match(const char *pat, size_t plen, char c) {
    size_t i = 0;
    int negate = 0, hit = 0;
    if (plen && pat[0] == '^') {
        negate = 1;
        i = 1;
    }
    for (; i < plen; i++) {
        if (i + 2 < plen && pat[i + 1] == '-') {
            char lo = sp_lower(pat[i]), hi = sp_lower(pat[i + 2]);
            char lc = sp_lower(c);
            if (lc >= lo && lc <= hi) hit = 1;
            i += 2;
        } else if (sp_lower(pat[i]) == sp_lower(c)) {
            hit = 1;
        }
    }
    return negate ? !hit : hit;
}

static int sp_cond_match(const char *cond, const char *word, size_t word_len, int prefix) {
    char pat[64];
    size_t n = 0, i, count = 0, start, at = 0;
    int anchor_start = 0, anchor_end = 0;
    if (!cond || !cond[0]) return 1;
    for (i = 0; cond[i] && cond[i] != '#' && n + 1 < sizeof pat; i++) pat[n++] = cond[i];
    pat[n] = '\0';
    if (n && pat[0] == '^') {
        anchor_start = 1;
        memmove(pat, pat + 1, n);
        n--;
    }
    if (n && pat[n - 1] == '$') {
        anchor_end = 1;
        pat[--n] = '\0';
    }
    if (!prefix && !anchor_start) anchor_end = 1;
    if (prefix && !anchor_end) anchor_start = 1;
    /* Number of character slots the condition consumes. */
    for (i = 0; i < n;) {
        if (pat[i] == '[') {
            size_t close = i + 1;
            while (close < n && pat[close] != ']') close++;
            i = close < n ? close + 1 : n;
        } else {
            i++;
        }
        count++;
    }
    if (count > word_len) return 0;
    start = anchor_start ? 0 : word_len - count;
    for (i = 0; i < n;) {
        char wc = word[start + at];
        if (pat[i] == '[') {
            size_t close = i + 1;
            while (close < n && pat[close] != ']') close++;
            if (close < n) {
                if (!sp_class_match(pat + i + 1, close - i - 1, wc)) return 0;
                i = close + 1;
            } else {
                return 0;
            }
        } else if (pat[i] == '.') {
            i++;
        } else {
            if (sp_lower(pat[i]) != sp_lower(wc)) return 0;
            i++;
        }
        at++;
    }
    return 1;
}

/* Applies one rule to `word`; the product is appended to the checker. */
static int sp_apply_rule(yamd_spell *spell, const char *word, size_t len, const spell_rule *rule) {
    char out[256];
    size_t sl = strlen(rule->strip), al = strlen(rule->add), blen, n = 0;
    if (!sp_cond_match(rule->cond, word, len, rule->prefix)) return 1;
    if (sl > len) return 1;
    if (rule->prefix) {
        if (strncmp(word, rule->strip, sl) != 0) return 1;
        blen = len - sl;
        if (al + blen >= sizeof out) return 1;
        memcpy(out, rule->add, al);
        memcpy(out + al, word + sl, blen);
        n = al + blen;
    } else {
        if (strncmp(word + len - sl, rule->strip, sl) != 0) return 1;
        blen = len - sl;
        if (al + blen >= sizeof out) return 1;
        memcpy(out, word, blen);
        memcpy(out + blen, rule->add, al);
        n = blen + al;
    }
    if (n > 0 && n < sizeof out) return sp_add_form(spell, out, n);
    return 1;
}

static void sp_expand_root(yamd_spell *spell, const char *word, size_t len, const char *flags) {
    size_t i, j;
    char lower[256];
    if (len == 0 || len >= sizeof lower) return;
    for (i = 0; i < len; i++) lower[i] = sp_lower(word[i]);
    lower[len] = '\0';
    (void)sp_add_form(spell, lower, len);
    if (memcmp(lower, word, len) != 0) (void)sp_add_form(spell, word, len);

    for (i = 0; i < spell->rule_count; i++) {
        const spell_rule *r = &spell->rules[i];
        if (!sp_flag_has(flags, r->flag, spell->flag_mode)) continue;
        (void)sp_apply_rule(spell, lower, len, r);
        if (!r->cross) continue;
        for (j = 0; j < spell->rule_count; j++) {
            const spell_rule *r2 = &spell->rules[j];
            char mid[256], out[256];
            size_t sl, al, blen, n;
            if (r2->prefix == r->prefix || !r2->cross) continue;
            if (!sp_flag_has(flags, r2->flag, spell->flag_mode)) continue;
            if (!sp_cond_match(r->cond, lower, len, r->prefix)) continue;
            sl = strlen(r->strip);
            if (sl > len || strncmp(r->prefix ? lower : lower + len - sl, r->strip, sl) != 0)
                continue;
            blen = len - sl;
            if (strlen(r->add) + blen >= sizeof mid) continue;
            if (r->prefix) {
                memcpy(mid, r->add, strlen(r->add));
                memcpy(mid + strlen(r->add), lower + sl, blen);
            } else {
                memcpy(mid, lower, blen);
                memcpy(mid + blen, r->add, strlen(r->add));
            }
            n = strlen(r->add) + blen;
            if (!sp_cond_match(r2->cond, mid, n, r2->prefix)) continue;
            sl = strlen(r2->strip);
            if (sl > n || strncmp(r2->prefix ? mid : mid + n - sl, r2->strip, sl) != 0) continue;
            blen = n - sl;
            al = strlen(r2->add);
            if (al + blen >= sizeof out) continue;
            if (r2->prefix) {
                memcpy(out, r2->add, al);
                memcpy(out + al, mid + sl, blen);
            } else {
                memcpy(out, mid, blen);
                memcpy(out + blen, r2->add, al);
            }
            (void)sp_add_form(spell, out, al + blen);
        }
    }
}

static void sp_parse_aff(yamd_spell *spell, char *text) {
    char *line = text;
    int have_pending = 0;
    int pending_prefix = 0, pending_cross = 0;
    char pending_flag[12] = "";
    while (line && *line) {
        char *next = strchr(line, '\n');
        char *hash;
        char *tok[8];
        int ntok = 0;
        char *p;
        if (next) *next++ = '\0';
        if ((hash = strchr(line, '#')) != NULL) *hash = '\0';
        p = line;
        while (*p) {
            while (*p == ' ' || *p == '\t' || *p == '\r') p++;
            if (!*p) break;
            if (ntok < 8) tok[ntok++] = p;
            while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
            if (*p) *p++ = '\0';
        }
        if (ntok >= 2 && sp_str_ieq(tok[0], "FLAG")) {
            if (sp_str_ieq(tok[1], "long")) spell->flag_mode = 1;
            else if (sp_str_ieq(tok[1], "num")) spell->flag_mode = 2;
            else spell->flag_mode = 0;
        } else if (ntok >= 4 && (sp_str_ieq(tok[0], "PFX") || sp_str_ieq(tok[0], "SFX"))) {
            int is_header = 0;
            size_t k;
            /* Header: PFX/SFX <flag> <Y|N> <count>. A rule's third token is
             * the strip text ("0" means empty), so the cross-product letter
             * plus a numeric count is what tells the two apart. */
            if ((sp_str_ieq(tok[2], "Y") || sp_str_ieq(tok[2], "N")) && tok[3][0]) {
                is_header = 1;
                for (k = 0; tok[3][k]; k++)
                    if (!isdigit((unsigned char)tok[3][k])) is_header = 0;
            }
            if (is_header) {
                have_pending = 1;
                pending_prefix = sp_str_ieq(tok[0], "PFX");
                snprintf(pending_flag, sizeof pending_flag, "%s", tok[1]);
                pending_cross = sp_str_ieq(tok[2], "Y");
            } else if (have_pending) {
                spell_rule rule;
                memset(&rule, 0, sizeof rule);
                snprintf(rule.flag, sizeof rule.flag, "%s", pending_flag);
                rule.prefix = pending_prefix;
                rule.cross = pending_cross;
                snprintf(rule.strip, sizeof rule.strip, "%s",
                         strcmp(tok[2], "0") == 0 ? "" : tok[2]);
                snprintf(rule.add, sizeof rule.add, "%s", tok[3]);
                if (ntok >= 5)
                    snprintf(rule.cond, sizeof rule.cond, "%s",
                             strcmp(tok[4], ".") == 0 ? "." : tok[4]);
                (void)sp_add_rule(spell, &rule);
            }
        }
        line = next;
    }
}

static void sp_parse_dic(yamd_spell *spell, char *text) {
    char *line = text;
    int first = 1;
    while (line && *line) {
        char *next = strchr(line, '\n');
        char *p = line, *slash, *end;
        size_t wlen;
        char flags[128];
        if (next) *next++ = '\0';
        {
            char *r = strchr(p, '\r');
            if (r) *r = '\0';
        }
        while (*p == ' ' || *p == '\t') p++;
        if (*p && *p != '#') {
            if (first) {
                int numeric = 1;
                char *q;
                for (q = p; *q; q++)
                    if (!isdigit((unsigned char)*q)) numeric = 0;
                first = 0;
                if (numeric) {
                    line = next;
                    continue;
                }
            }
            end = p;
            while (*end && *end != '/' && *end != ' ' && *end != '\t') end++;
            wlen = (size_t)(end - p);
            flags[0] = '\0';
            slash = (*end == '/') ? end + 1 : NULL;
            if (slash) {
                char *fe = slash;
                while (*fe && *fe != ' ' && *fe != '\t' && (size_t)(fe - slash) + 1 < sizeof flags)
                    fe++;
                memcpy(flags, slash, (size_t)(fe - slash));
                flags[fe - slash] = '\0';
            }
            if (wlen >= 2 && wlen < 200) sp_expand_root(spell, p, wlen, flags);
        }
        line = next;
    }
}

static void sp_finalize(yamd_spell *spell) {
    size_t i, w = 0;
    if (!spell || !spell->form_count) return;
    qsort(spell->forms, spell->form_count, sizeof *spell->forms, sp_form_cmp);
    for (i = 0; i < spell->form_count; i++) {
        if (w > 0 && strcmp(spell->forms[w - 1], spell->forms[i]) == 0) {
            free(spell->forms[i]);
            continue;
        }
        spell->forms[w++] = spell->forms[i];
    }
    spell->form_count = w;
}

yamd_spell *yamd_spell_new(void) {
    yamd_spell *spell = (yamd_spell *)calloc(1, sizeof *spell);
    return spell;
}

void yamd_spell_free(yamd_spell *spell) {
    size_t i;
    if (!spell) return;
    for (i = 0; i < spell->form_count; i++) free(spell->forms[i]);
    free(spell->forms);
    free(spell->rules);
    free(spell);
}

int yamd_spell_loaded(const yamd_spell *spell) {
    return spell && spell->loaded && spell->form_count > 0;
}

const char *yamd_spell_dictionary_path(const yamd_spell *spell) {
    return spell ? spell->dic_path : "";
}

static void sp_clear(yamd_spell *spell) {
    size_t i;
    for (i = 0; i < spell->form_count; i++) free(spell->forms[i]);
    free(spell->forms);
    free(spell->rules);
    spell->forms = NULL;
    spell->rules = NULL;
    spell->form_count = spell->form_cap = 0;
    spell->rule_count = spell->rule_cap = 0;
    spell->flag_mode = 0;
    spell->loaded = 0;
    spell->dic_path[0] = '\0';
}

static void sp_load_learned(yamd_spell *spell, const char *path) {
    FILE *f;
    char line[256];
    if (!path || !path[0]) return;
    f = yamd_path_fopen(path, "rb");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
        if (n >= 2 && n < 200) (void)sp_add_form(spell, line, n);
    }
    fclose(f);
}

int yamd_spell_load(yamd_spell *spell, const char *dic_path, const char *learned_path, char *err,
                    size_t err_cap) {
    char aff_path[1024];
    char *dic_text = NULL, *aff_text = NULL;
    size_t dic_len = 0, aff_len = 0;
    const char *dot;

    if (err && err_cap) err[0] = '\0';
    if (!spell || !dic_path || !dic_path[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no dictionary selected");
        return 0;
    }
    sp_clear(spell);
    snprintf(aff_path, sizeof aff_path, "%s", dic_path);
    dot = strrchr(aff_path, '.');
    if (dot && strchr(dot, '/') == NULL && strchr(dot, '\\') == NULL) {
        snprintf(aff_path + (dot - aff_path), sizeof aff_path - (size_t)(dot - aff_path), ".aff");
    } else {
        snprintf(aff_path, sizeof aff_path, "%s.aff", dic_path);
    }
    dic_text = sp_read_file(dic_path, &dic_len);
    if (!dic_text) {
        if (err && err_cap) snprintf(err, err_cap, "cannot read dictionary %s", dic_path);
        return 0;
    }
    aff_text = sp_read_file(aff_path, &aff_len);
    if (aff_text) sp_parse_aff(spell, aff_text);
    free(aff_text);
    sp_parse_dic(spell, dic_text);
    free(dic_text);
    snprintf(spell->learned_path, sizeof spell->learned_path, "%s",
             learned_path ? learned_path : "");
    sp_load_learned(spell, learned_path);
    sp_finalize(spell);
    if (spell->form_count == 0) {
        if (err && err_cap) snprintf(err, err_cap, "dictionary has no words: %s", dic_path);
        sp_clear(spell);
        return 0;
    }
    snprintf(spell->dic_path, sizeof spell->dic_path, "%s", dic_path);
    spell->loaded = 1;
    return 1;
}

static int sp_has_exact(const yamd_spell *spell, const char *word, size_t len) {
    size_t lo = 0, hi = spell->form_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *f = spell->forms[mid];
        size_t fl = strlen(f);
        int cmp = strncmp(f, word, len < fl ? len : fl);
        if (cmp == 0) {
            if (fl == len) return 1;
            cmp = fl < len ? -1 : 1;
        }
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}

int yamd_spell_check(const yamd_spell *spell, const char *word, size_t len) {
    char lower[256];
    size_t i, n = 0;
    if (!spell || !spell->loaded || !word || len == 0) return 1;
    for (i = 0; i < len;) {
        unsigned char c = (unsigned char)word[i];
        if (c == 0xE2 && i + 2 < len && (unsigned char)word[i + 1] == 0x80 &&
            (unsigned char)word[i + 2] == 0x99) {
            if (n + 1 >= sizeof lower) return 1;
            lower[n++] = '\'';
            i += 3;
            continue;
        }
        if (!sp_alpha(c) && c != '\'') return 1; /* non-Latin: skip */
        if (n + 1 >= sizeof lower) return 1;
        lower[n++] = sp_lower((char)c);
        i++;
    }
    lower[n] = '\0';
    while (n > 0 && lower[n - 1] == '\'') lower[--n] = '\0';
    if (n == 0) return 1;
    if (sp_has_exact(spell, lower, n)) return 1;
    /* Strip a trailing possessive suffix for lookup. */
    if (n > 2 && lower[n - 2] == '\'' && lower[n - 1] == 's') {
        if (sp_has_exact(spell, lower, n - 2)) return 1;
    }
    return 0;
}

int yamd_spell_learn(yamd_spell *spell, const char *word, size_t len) {
    char lower[256];
    size_t i;
    FILE *f;
    if (!spell || !word || len < 2 || len >= sizeof lower) return 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)word[i];
        if (!sp_alpha(c) && c != '\'' && c != 0xE2) return 0;
        lower[i] = sp_lower((char)c);
    }
    lower[len] = '\0';
    if (sp_has_exact(spell, lower, len)) return 1;
    if (!sp_add_form(spell, lower, len)) return 0;
    sp_finalize(spell);
    if (spell->learned_path[0]) {
        f = yamd_path_fopen(spell->learned_path, "ab");
        if (f) {
            fwrite(lower, 1, len, f);
            fputc('\n', f);
            fclose(f);
        }
    }
    return 1;
}

static int sp_edit_distance(const char *a, size_t alen, const char *b, size_t blen, int limit) {
    int prev[65], cur[65];
    size_t i, j;
    if (alen > 64 || blen > 64) return limit + 1;
    if ((alen > blen ? alen - blen : blen - alen) > (size_t)limit) return limit + 1;
    for (j = 0; j <= blen; j++) prev[j] = (int)j;
    for (i = 1; i <= alen; i++) {
        int minv;
        cur[0] = (int)i;
        minv = cur[0];
        for (j = 1; j <= blen; j++) {
            int cost = sp_lower(a[i - 1]) == sp_lower(b[j - 1]) ? 0 : 1;
            int v = prev[j] + 1;
            if (cur[j - 1] + 1 < v) v = cur[j - 1] + 1;
            if (prev[j - 1] + cost < v) v = prev[j - 1] + cost;
            if (i > 1 && j > 1 && sp_lower(a[i - 1]) == sp_lower(b[j - 2]) &&
                sp_lower(a[i - 2]) == sp_lower(b[j - 1]) && prev[j - 2] + 1 < v)
                v = prev[j - 2] + 1;
            cur[j] = v;
            if (v < minv) minv = v;
        }
        if (minv > limit) return limit + 1;
        for (j = 0; j <= blen; j++) prev[j] = cur[j];
    }
    return prev[blen];
}

void yamd_spell_suggest(const yamd_spell *spell, const char *word, size_t len,
                        yamd_spell_suggestions *out) {
    typedef struct cand {
        int dist;
        char word[64];
    } cand;
    cand best[6];
    int nbest = 0;
    size_t i;
    char lower[256];
    int limit;

    if (!out) return;
    memset(out, 0, sizeof *out);
    if (!spell || !spell->loaded || !word || len < 2 || len >= sizeof lower) return;
    for (i = 0; i < len; i++) lower[i] = sp_lower(word[i]);
    lower[len] = '\0';
    limit = len <= 4 ? 1 : 2;
    for (i = 0; i < spell->form_count; i++) {
        const char *f = spell->forms[i];
        size_t fl = strlen(f);
        int d;
        int pos;
        if (fl < 2 || fl >= 64) continue;
        if (fl > len + (size_t)limit || len > fl + (size_t)limit) continue;
        d = sp_edit_distance(lower, len, f, fl, limit);
        if (d > limit) continue;
        pos = nbest;
        while (pos > 0 && (d < best[pos - 1].dist ||
                           (d == best[pos - 1].dist && strcmp(f, best[pos - 1].word) < 0)))
            pos--;
        if (pos >= 6) continue;
        if (nbest < 6) nbest++;
        if (pos + 1 < nbest)
            memmove(&best[pos + 1], &best[pos], (size_t)(nbest - pos - 1) * sizeof best[0]);
        best[pos].dist = d;
        snprintf(best[pos].word, sizeof best[pos].word, "%s", f);
    }
    out->count = nbest;
    for (i = 0; i < (size_t)nbest; i++) snprintf(out->words[i], sizeof out->words[i], "%s", best[i].word);
}

/* Extracts one word token starting at or containing `offset`. */
static int sp_token_at(const char *text, size_t len, size_t offset, size_t *start, size_t *end) {
    size_t s, e;
    int step;
    if (!text || len == 0 || offset > len) return 0;
    if (offset == len) offset = len - 1;
    if (!sp_word_step(text, len, offset)) {
        /* An offset inside the bytes of U+2019 counts as that apostrophe. */
        if (offset >= 2 && (unsigned char)text[offset - 2] == 0xE2 &&
            (unsigned char)text[offset - 1] == 0x80 && (unsigned char)text[offset] == 0x99)
            offset -= 2;
        else if (offset >= 1 && (unsigned char)text[offset - 1] == 0xE2 &&
                 (unsigned char)text[offset] == 0x80 && offset + 1 < len &&
                 (unsigned char)text[offset + 1] == 0x99)
            offset -= 1;
        else
            return 0;
        if (!sp_word_step(text, len, offset)) return 0;
    }
    s = offset;
    while (s > 0) {
        if (sp_word_step(text, len, s - 1)) {
            s--;
            continue;
        }
        if (s >= 3 && (unsigned char)text[s - 3] == 0xE2 &&
            (unsigned char)text[s - 2] == 0x80 && (unsigned char)text[s - 1] == 0x99) {
            s -= 3;
            continue;
        }
        break;
    }
    e = offset;
    while ((step = sp_word_step(text, len, e)) > 0) e += (size_t)step;
    /* Trim surrounding apostrophes; a trailing one is punctuation. */
    while (e > s && text[e - 1] == '\'') e--;
    if (e > s && text[e - 1] == 0x99 && e - s >= 3 && text[e - 3] == 0xE2 && text[e - 2] == 0x80)
        e -= 3;
    while (s < e && text[s] == '\'') s++;
    if (s < e && text[s] == 0xE2 && s + 2 < e && text[s + 1] == 0x80 && text[s + 2] == 0x99) s += 3;
    if (e <= s + 1) return 0;
    /* Require at least two ASCII letters and no digits. */
    {
        size_t letters = 0, k;
        for (k = s; k < e;) {
            unsigned char c = (unsigned char)text[k];
            if (sp_alpha(c)) {
                letters++;
                k++;
            } else if (c == 0xE2 && k + 2 < e && (unsigned char)text[k + 1] == 0x80 &&
                       (unsigned char)text[k + 2] == 0x99) {
                k += 3;
            } else if (c >= 0x80) {
                return 0; /* non-ASCII token: skipped */
            } else if (c != '\'') {
                return 0;
            } else {
                k++;
            }
        }
        if (letters < 2) return 0;
    }
    *start = s;
    *end = e;
    return 1;
}

static int sp_range_push(yamd_spell_ranges *out, size_t start, size_t end) {
    if (!out) return 1;
    if (out->count == out->cap) {
        size_t cap = out->cap ? out->cap * 2 : 16;
        yamd_spell_range *grown =
            (yamd_spell_range *)realloc(out->items, cap * sizeof *grown);
        if (!grown) return 0;
        out->items = grown;
        out->cap = cap;
    }
    out->items[out->count].start = start;
    out->items[out->count].end = end;
    out->count++;
    return 1;
}

void yamd_spell_ranges_free(yamd_spell_ranges *ranges) {
    if (!ranges) return;
    free(ranges->items);
    ranges->items = NULL;
    ranges->count = ranges->cap = 0;
}

static void sp_scan_plain(const yamd_spell *spell, const char *text, size_t len, size_t base,
                          int map_from_literal, size_t map_src_start, size_t map_src_len,
                          yamd_spell_ranges *out) {
    size_t i = 0;
    (void)map_src_start;
    while (i < len) {
        size_t s, e;
        char word[256];
        size_t wl = 0, k;
        int step;
        if (!sp_alpha((unsigned char)text[i])) {
            i++;
            continue;
        }
        s = i;
        while ((step = sp_word_step(text, len, i)) > 0) i += (size_t)step;
        e = i;
        while (e > s) {
            if (text[e - 1] == '\'') {
                e--;
            } else if (e - s >= 3 && (unsigned char)text[e - 3] == 0xE2 &&
                       (unsigned char)text[e - 2] == 0x80 && (unsigned char)text[e - 1] == 0x99) {
                e -= 3;
            } else {
                break;
            }
        }
        if (e - s < 2) continue;
        for (k = s; k < e && wl + 1 < sizeof word; k++) {
            if (text[k] == 0xE2 && k + 2 < e && text[k + 1] == 0x80 && text[k + 2] == 0x99) {
                word[wl++] = '\'';
                k += 2;
            } else {
                word[wl++] = text[k];
            }
        }
        word[wl] = '\0';
        if (!yamd_spell_check(spell, word, wl)) {
            if (map_from_literal) {
                size_t a = base + (s * map_src_len) / (len ? len : 1);
                size_t b = base + ((e * map_src_len) / (len ? len : 1));
                if (b <= a) b = a + 1;
                (void)sp_range_push(out, a, b);
            } else {
                (void)sp_range_push(out, base + s, base + e);
            }
        }
    }
}

int yamd_spell_check_text(const yamd_spell *spell, const char *text, size_t len,
                          yamd_spell_ranges *out) {
    if (!out) return 0;
    out->items = NULL;
    out->count = out->cap = 0;
    if (!spell || !spell->loaded || !text) return 1;
    sp_scan_plain(spell, text, len, 0, 0, 0, 0, out);
    return 1;
}

static void sp_scan_node(const yamd_spell *spell, const yamd_md_node *node, const char *text,
                         size_t len, yamd_spell_ranges *out) {
    const yamd_md_node *child;
    if (!node) return;
    switch (node->type) {
    case YAMD_MD_CODE_BLOCK:
    case YAMD_MD_HTML_BLOCK:
    case YAMD_MD_MATH_BLOCK:
    case YAMD_MD_DIAGRAM_BLOCK:
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_TOC:
    case YAMD_MD_CODE:
    case YAMD_MD_HTML_INLINE:
    case YAMD_MD_MATH_INLINE:
    case YAMD_MD_IMAGE:
    case YAMD_MD_FOOTNOTE_REF:
        return;
    case YAMD_MD_TEXT: {
        size_t span = node->end > node->start ? node->end - node->start : 0;
        if (!node->literal) return;
        if (node->literal_len == span && node->start + span <= len) {
            sp_scan_plain(spell, node->literal, node->literal_len, node->start, 0, 0, 0, out);
        } else {
            sp_scan_plain(spell, node->literal, node->literal_len, node->start, 1, node->start,
                          span, out);
        }
        return;
    }
    default:
        break;
    }
    for (child = node->first_child; child; child = child->next)
        sp_scan_node(spell, child, text, len, out);
}

int yamd_spell_check_markdown(const yamd_spell *spell, yamd_md_document *md, const char *text,
                              size_t len, yamd_spell_ranges *out) {
    int i, count;
    if (!out) return 0;
    out->items = NULL;
    out->count = out->cap = 0;
    if (!spell || !spell->loaded || !md || !text) return 1;
    count = yamd_md_block_count(md);
    for (i = 0; i < count; i++) {
        size_t s = 0, e = 0;
        yamd_md_node *block = yamd_md_block_at(md, i, &s, &e);
        if (!block) continue;
        (void)yamd_md_ensure_inlines(md, block);
        sp_scan_node(spell, block, text, len, out);
    }
    return 1;
}

int yamd_spell_word_at(const yamd_spell *spell, const char *text, size_t len, size_t offset,
                       size_t *start, size_t *end) {
    size_t s = 0, e = 0;
    char word[256];
    size_t wl = 0, k;
    if (!spell || !spell->loaded || !text || !start || !end) return 0;
    if (!sp_token_at(text, len, offset, &s, &e)) return 0;
    for (k = s; k < e && wl + 1 < sizeof word; k++) {
        if (text[k] == 0xE2 && k + 2 < e && text[k + 1] == 0x80 && text[k + 2] == 0x99) {
            word[wl++] = '\'';
            k += 2;
        } else {
            word[wl++] = text[k];
        }
    }
    word[wl] = '\0';
    if (yamd_spell_check(spell, word, wl)) return 0;
    *start = s;
    *end = e;
    return 1;
}