#include "core/slash_menu.h"

#include <stdlib.h>
#include <string.h>

#include "core/md.h"

static const yamd_slash_item k_catalog[] = {
    {"table", "Table", "table tbl 表格", YAMD_SLASH_TABLE},
    {"math-block", "Math Block", "math formula latex 公式 块公式", YAMD_SLASH_MATH_BLOCK},
    {"code-block", "Code Block", "code fence code block 代码块", YAMD_SLASH_CODE_BLOCK},
    {"quote", "Quote", "quote blockquote 引用", YAMD_SLASH_QUOTE},
    {"callout-note", "Note Callout", "note callout 提示块 备注 提示", YAMD_SLASH_CALLOUT_NOTE},
    {"callout-tip", "Tip Callout", "tip callout 提示块 建议", YAMD_SLASH_CALLOUT_TIP},
    {"callout-important", "Important Callout", "important callout 提示块 重要", YAMD_SLASH_CALLOUT_IMPORTANT},
    {"callout-warning", "Warning Callout", "warning callout 提示块 警告 警示", YAMD_SLASH_CALLOUT_WARNING},
    {"callout-caution", "Caution Callout", "caution callout 提示块 注意", YAMD_SLASH_CALLOUT_CAUTION},
    {"diagram-flow", "Flowchart", "mermaid flow graph flowchart diagram 图表 流程图", YAMD_SLASH_DIAGRAM_FLOW},
    {"diagram-sequence", "Sequence Diagram", "mermaid sequence diagram 图表 时序图 序列图", YAMD_SLASH_DIAGRAM_SEQUENCE},
    {"diagram-pie", "Pie Chart", "mermaid pie chart 图表 饼图", YAMD_SLASH_DIAGRAM_PIE},
    {"divider", "Divider", "hr divider horizontal rule 分割线 分隔线", YAMD_SLASH_DIVIDER},
    {"task-list", "Task List", "todo task checkbox task list 任务 待办 清单", YAMD_SLASH_TASK_LIST},
};

const yamd_slash_item *yamd_slash_catalog(size_t *count_out) {
    if (count_out) *count_out = sizeof k_catalog / sizeof k_catalog[0];
    return k_catalog;
}

static int sl_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static int sl_contains_ci(const char *hay, size_t hay_len, const char *needle, size_t needle_len) {
    size_t i;
    if (needle_len == 0) return 1;
    if (needle_len > hay_len) return 0;
    for (i = 0; i + needle_len <= hay_len; i++) {
        size_t j = 0;
        while (j < needle_len && sl_lower((unsigned char)hay[i + j]) == sl_lower((unsigned char)needle[j]))
            j++;
        if (j == needle_len) return 1;
    }
    return 0;
}

/* Case-insensitive subsequence match for ASCII; 0..199, or -1 if not a match. */
static int sl_fuzzy(const char *hay, const char *needle) {
    size_t hi = 0, ni = 0, gaps = 0, last = 0;
    int started = 0;
    if (!needle[0]) return 0;
    while (hay[hi] && needle[ni]) {
        if (sl_lower((unsigned char)hay[hi]) == sl_lower((unsigned char)needle[ni])) {
            if (started && hi > last + 1) gaps += hi - last - 1;
            last = hi;
            started = 1;
            ni++;
        }
        hi++;
    }
    if (needle[ni]) return -1;
    if (gaps > 199) gaps = 199;
    return (int)(199 - gaps);
}

static int sl_match_score(const char *hay, size_t hay_len, const char *query) {
    size_t q = strlen(query), hl = hay_len;
    int f;
    if (q == 0) return 0;
    if (hl == q) {
        size_t i = 0;
        while (i < q && sl_lower((unsigned char)hay[i]) == sl_lower((unsigned char)query[i])) i++;
        if (i == q) return 1000;
    }
    if (hl >= q) {
        size_t i = 0;
        while (i < q && sl_lower((unsigned char)hay[i]) == sl_lower((unsigned char)query[i])) i++;
        if (i == q) return 800;
    }
    if (sl_contains_ci(hay, hay_len, query, q)) return 600;
    f = sl_fuzzy(hay, query);
    return f < 0 ? -1 : f;
}

static int sl_item_score(const yamd_slash_item *it, const char *query) {
    int best = -1, s;
    const char *p;
    s = sl_match_score(it->en_title, strlen(it->en_title), query);
    if (s > best) best = s;
    s = sl_match_score(it->keywords, strlen(it->keywords), query);
    if (s > best) best = s;
    p = it->keywords;
    while (*p) {
        const char *st;
        while (*p == ' ') p++;
        if (!*p) break;
        st = p;
        while (*p && *p != ' ') p++;
        s = sl_match_score(st, (size_t)(p - st), query);
        if (s > best) best = s;
    }
    return best;
}

size_t yamd_slash_filter(const char *query, int *out_indices, size_t max_out) {
    size_t n = sizeof k_catalog / sizeof k_catalog[0], i, total = 0;
    int scores[sizeof k_catalog / sizeof k_catalog[0]];
    int order[sizeof k_catalog / sizeof k_catalog[0]];
    if (!query || !query[0]) {
        for (i = 0; i < n; i++)
            if (out_indices && i < max_out) out_indices[i] = (int)i;
        return n;
    }
    for (i = 0; i < n; i++) {
        scores[i] = sl_item_score(&k_catalog[i], query);
        if (scores[i] >= 0) total++;
    }
    /* Insertion sort: score descending, catalog index ascending on ties. */
    {
        size_t k = 0;
        for (i = 0; i < n; i++) {
            size_t j;
            if (scores[i] < 0) continue;
            j = k;
            while (j > 0 && (scores[order[j - 1]] < scores[i] ||
                             (scores[order[j - 1]] == scores[i] && order[j - 1] > (int)i))) {
                order[j] = order[j - 1];
                j--;
            }
            order[j] = (int)i;
            k++;
        }
    }
    if (out_indices) {
        size_t lim = total < max_out ? total : max_out;
        for (i = 0; i < lim; i++) out_indices[i] = order[i];
    }
    return total;
}

static int sl_is_utf8_cont(unsigned char c) {
    return (c & 0xC0u) == 0x80u;
}

int yamd_slash_trigger_check(const char *text, size_t len, size_t caret,
                             int enclosing_block_type, yamd_slash_trigger *out) {
    size_t ls, le, lf, ss, qlen;
    if (!text || !out) return 0;
    if (caret > len) return 0;
    if (caret < len && sl_is_utf8_cont((unsigned char)text[caret])) return 0;
    if (enclosing_block_type != -1 && enclosing_block_type != YAMD_MD_PARAGRAPH) return 0;
    ls = caret;
    while (ls > 0 && text[ls - 1] != '\n' && text[ls - 1] != '\r') ls--;
    le = ls;
    while (le < len && text[le] != '\n' && text[le] != '\r') le++;
    if (caret != le) return 0;
    lf = le;
    if (lf < len) {
        if (text[lf] == '\r' && lf + 1 < len && text[lf + 1] == '\n') lf += 2;
        else lf += 1;
    }
    ss = ls;
    while (ss < caret && (text[ss] == ' ' || text[ss] == '\t')) ss++;
    if (ss >= caret || text[ss] != '/') return 0;
    qlen = caret - (ss + 1);
    if (qlen > YAMD_SLASH_QUERY_MAX) return 0;
    if (qlen >= 1 && (text[ss + 1] == ' ' || text[ss + 1] == '\t')) return 0;
    out->line_start = ls;
    out->line_end_no_eol = le;
    out->line_end_full = lf;
    out->slash_start = ss;
    out->query_start = ss + 1;
    out->query_end = caret;
    return 1;
}

static const char *sl_eol_str(yamd_eol eol, size_t *len_out) {
    switch (eol) {
    case YAMD_EOL_CRLF: if (len_out) *len_out = 2; return "\r\n";
    case YAMD_EOL_CR: if (len_out) *len_out = 1; return "\r";
    default: if (len_out) *len_out = 1; return "\n";
    }
}

static char *sl_join_lines(const char *const *lines, size_t count, const char *nl,
                           size_t nl_len, size_t *out_len) {
    size_t i, total = 0, at = 0;
    char *buf;
    for (i = 0; i < count; i++) {
        total += strlen(lines[i]);
        if (i + 1 < count) total += nl_len;
    }
    buf = (char *)malloc(total + 1);
    if (!buf) return NULL;
    for (i = 0; i < count; i++) {
        size_t l = strlen(lines[i]);
        memcpy(buf + at, lines[i], l);
        at += l;
        if (i + 1 < count) {
            memcpy(buf + at, nl, nl_len);
            at += nl_len;
        }
    }
    buf[at] = '\0';
    if (out_len) *out_len = at;
    return buf;
}

char *yamd_slash_build_fragment(yamd_slash_kind kind, yamd_eol eol,
                                size_t *out_len, size_t *out_caret_rel) {
    size_t nl_len = 0, len = 0, caret = 0;
    const char *nl = sl_eol_str(eol, &nl_len);
    char *buf = NULL;
    const char *lines[8];
    size_t n = 0;

    switch (kind) {
    case YAMD_SLASH_TABLE:
        lines[0] = "|  |  |  |";
        lines[1] = "| --- | --- | --- |";
        lines[2] = "|  |  |  |";
        lines[3] = "|  |  |  |";
        n = 4;
        caret = 2;
        break;
    case YAMD_SLASH_MATH_BLOCK:
        lines[0] = "$$";
        lines[1] = "";
        lines[2] = "$$";
        n = 3;
        caret = 2 + nl_len;
        break;
    case YAMD_SLASH_CODE_BLOCK:
        lines[0] = "```";
        lines[1] = "";
        lines[2] = "```";
        n = 3;
        caret = 3 + nl_len;
        break;
    case YAMD_SLASH_QUOTE:
        lines[0] = "> ";
        n = 1;
        caret = 2;
        break;
    case YAMD_SLASH_CALLOUT_NOTE:
    case YAMD_SLASH_CALLOUT_TIP:
    case YAMD_SLASH_CALLOUT_IMPORTANT:
    case YAMD_SLASH_CALLOUT_WARNING:
    case YAMD_SLASH_CALLOUT_CAUTION:
        lines[0] = kind == YAMD_SLASH_CALLOUT_NOTE ? "> [!NOTE]" :
                   kind == YAMD_SLASH_CALLOUT_TIP ? "> [!TIP]" :
                   kind == YAMD_SLASH_CALLOUT_IMPORTANT ? "> [!IMPORTANT]" :
                   kind == YAMD_SLASH_CALLOUT_WARNING ? "> [!WARNING]" : "> [!CAUTION]";
        lines[1] = "> ";
        n = 2;
        caret = 0; /* set to full length below */
        break;
    case YAMD_SLASH_DIAGRAM_FLOW:
        lines[0] = "```mermaid";
        lines[1] = "graph TD";
        lines[2] = "  A --> B";
        lines[3] = "```";
        n = 4;
        caret = strlen(lines[0]) + nl_len + strlen(lines[1]);
        break;
    case YAMD_SLASH_DIAGRAM_SEQUENCE:
        lines[0] = "```mermaid";
        lines[1] = "sequenceDiagram";
        lines[2] = "  A->>B: Hello";
        lines[3] = "```";
        n = 4;
        caret = strlen(lines[0]) + nl_len + strlen(lines[1]);
        break;
    case YAMD_SLASH_DIAGRAM_PIE:
        lines[0] = "```mermaid";
        lines[1] = "pie";
        lines[2] = "  \"A\" : 1";
        lines[3] = "  \"B\" : 2";
        lines[4] = "```";
        n = 5;
        caret = strlen(lines[0]) + nl_len + strlen(lines[1]);
        break;
    case YAMD_SLASH_DIVIDER:
        lines[0] = "---";
        n = 1;
        caret = 3;
        break;
    case YAMD_SLASH_TASK_LIST:
        lines[0] = "- [ ] ";
        n = 1;
        caret = 6;
        break;
    default:
        return NULL;
    }
    buf = sl_join_lines(lines, n, nl, nl_len, &len);
    if (!buf) return NULL;
    if (kind == YAMD_SLASH_CALLOUT_NOTE || kind == YAMD_SLASH_CALLOUT_TIP ||
        kind == YAMD_SLASH_CALLOUT_IMPORTANT || kind == YAMD_SLASH_CALLOUT_WARNING ||
        kind == YAMD_SLASH_CALLOUT_CAUTION)
        caret = len;
    if (out_len) *out_len = len;
    if (out_caret_rel) *out_caret_rel = caret;
    return buf;
}

char *yamd_slash_build_replacement(const char *doc_text, size_t doc_len,
                                   yamd_eol eol, size_t line_start,
                                   size_t line_end_full, yamd_slash_kind kind,
                                   size_t *out_len, size_t *out_caret_rel) {
    size_t nl_len = 0, prefix_len = 0, suffix_len = 0, frag_len = 0, frag_caret = 0;
    size_t total, at = 0;
    const char *nl = sl_eol_str(eol, &nl_len);
    char *frag, *out;

    if (!doc_text) return NULL;
    if (line_start > line_end_full || line_end_full > doc_len) return NULL;

    if (line_start > 0) {
        size_t pe = line_start, ps;
        if (pe >= 2 && doc_text[pe - 2] == '\r' && doc_text[pe - 1] == '\n') pe -= 2;
        else pe -= 1;
        ps = pe;
        while (ps > 0 && doc_text[ps - 1] != '\n' && doc_text[ps - 1] != '\r') ps--;
        if (pe > ps) prefix_len = nl_len;
    }
    if (line_end_full < doc_len) {
        size_t ne = line_end_full;
        while (ne < doc_len && doc_text[ne] != '\n' && doc_text[ne] != '\r') ne++;
        if (ne > line_end_full) suffix_len = nl_len;
    }

    frag = yamd_slash_build_fragment(kind, eol, &frag_len, &frag_caret);
    if (!frag) return NULL;
    total = prefix_len + frag_len + nl_len + suffix_len;
    out = (char *)malloc(total + 1);
    if (!out) {
        free(frag);
        return NULL;
    }
    if (prefix_len) {
        memcpy(out + at, nl, nl_len);
        at += nl_len;
    }
    memcpy(out + at, frag, frag_len);
    at += frag_len;
    memcpy(out + at, nl, nl_len);
    at += nl_len;
    if (suffix_len) {
        memcpy(out + at, nl, nl_len);
        at += nl_len;
    }
    out[at] = '\0';
    if (out_len) *out_len = at;
    if (out_caret_rel) {
        if (kind == YAMD_SLASH_DIVIDER)
            *out_caret_rel = prefix_len + frag_len + nl_len;
        else
            *out_caret_rel = prefix_len + frag_caret;
    }
    free(frag);
    return out;
}
