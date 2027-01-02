#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/diag.h"
#include "core/edit_rules.h"
#include "core/format.h"
#include "core/md.h"
#include "core/slash_menu.h"

static yamd_md_document *sl_parse(const char *text, size_t len) {
    yamd_md_options opt;
    yamd_md_options_typora(&opt);
    return yamd_md_parse(text, len, &opt);
}

static int sl_has_top_type(yamd_md_document *md, yamd_md_type type, int admonition,
                           yamd_md_node **found) {
    int i, n = yamd_md_block_count(md);
    for (i = 0; i < n; i++) {
        yamd_md_node *b = yamd_md_block_at(md, i, NULL, NULL);
        if (b && b->type == type && (admonition < 0 || b->admonition == admonition)) {
            if (found) *found = b;
            return 1;
        }
    }
    return 0;
}

static int sl_has_paragraph_text(yamd_md_document *md, const char *needle) {
    int i, n = yamd_md_block_count(md);
    size_t nl = strlen(needle);
    for (i = 0; i < n; i++) {
        yamd_md_node *b = yamd_md_block_at(md, i, NULL, NULL);
        size_t j;
        if (!b || b->type != YAMD_MD_PARAGRAPH || !b->literal || b->literal_len < nl) continue;
        for (j = 0; j + nl <= b->literal_len; j++)
            if (memcmp(b->literal + j, needle, nl) == 0) return 1;
    }
    return 0;
}

static int sl_kind_expect_block(yamd_slash_kind kind, yamd_md_type *type, int *admonition) {
    *admonition = -1;
    switch (kind) {
    case YAMD_SLASH_TABLE: *type = YAMD_MD_TABLE; break;
    case YAMD_SLASH_MATH_BLOCK: *type = YAMD_MD_MATH_BLOCK; break;
    case YAMD_SLASH_CODE_BLOCK: *type = YAMD_MD_CODE_BLOCK; break;
    case YAMD_SLASH_QUOTE: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 0; break;
    case YAMD_SLASH_CALLOUT_NOTE: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 1; break;
    case YAMD_SLASH_CALLOUT_TIP: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 2; break;
    case YAMD_SLASH_CALLOUT_IMPORTANT: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 3; break;
    case YAMD_SLASH_CALLOUT_WARNING: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 4; break;
    case YAMD_SLASH_CALLOUT_CAUTION: *type = YAMD_MD_BLOCK_QUOTE; *admonition = 5; break;
    case YAMD_SLASH_DIAGRAM_FLOW:
    case YAMD_SLASH_DIAGRAM_SEQUENCE:
    case YAMD_SLASH_DIAGRAM_PIE: *type = YAMD_MD_DIAGRAM_BLOCK; break;
    case YAMD_SLASH_DIVIDER: *type = YAMD_MD_THEMATIC_BREAK; break;
    case YAMD_SLASH_TASK_LIST: *type = YAMD_MD_LIST; break;
    default: return 0;
    }
    return 1;
}

static void tc_sl_catalog(void) {
    size_t n = 0, i, j;
    const yamd_slash_item *cat = yamd_slash_catalog(&n);
    YAMD_CHECK_INT((int)n, 14);
    YAMD_CHECK(cat != NULL);
    for (i = 0; i < n; i++) {
        size_t flen = 0, carets = 0;
        char *frag;
        YAMD_CHECK(cat[i].key && cat[i].key[0]);
        YAMD_CHECK(cat[i].en_title && cat[i].en_title[0]);
        YAMD_CHECK(cat[i].keywords && cat[i].keywords[0]);
        YAMD_CHECK_INT((int)cat[i].kind, (int)i);
        for (j = i + 1; j < n; j++)
            YAMD_CHECK(strcmp(cat[i].key, cat[j].key) != 0);
        frag = yamd_slash_build_fragment(cat[i].kind, YAMD_EOL_LF, &flen, &carets);
        YAMD_CHECK(frag != NULL && flen > 0 && carets <= flen);
        YAMD_CHECK(frag && frag[flen - 1] != '\n' && frag[flen - 1] != '\r');
        free(frag);
    }
}

static void tc_sl_filter(void) {
    static const int callout_kinds[5] = {YAMD_SLASH_CALLOUT_NOTE, YAMD_SLASH_CALLOUT_TIP,
                                          YAMD_SLASH_CALLOUT_IMPORTANT,
                                          YAMD_SLASH_CALLOUT_WARNING,
                                          YAMD_SLASH_CALLOUT_CAUTION};
    int out[16], seen[16];
    size_t total, i;
    const yamd_slash_item *cat = yamd_slash_catalog(NULL);
    total = yamd_slash_filter(NULL, out, 16);
    YAMD_CHECK_INT((int)total, 14);
    for (i = 0; i < 14; i++) YAMD_CHECK_INT(out[i], (int)i);
    total = yamd_slash_filter("", out, 16);
    YAMD_CHECK_INT((int)total, 14);
    total = yamd_slash_filter("", out, 3);
    YAMD_CHECK_INT((int)total, 14);
    YAMD_CHECK_INT(out[0], 0); YAMD_CHECK_INT(out[1], 1); YAMD_CHECK_INT(out[2], 2);
    YAMD_CHECK(yamd_slash_filter("table", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_TABLE);
    YAMD_CHECK(yamd_slash_filter("tbl", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_TABLE);
    YAMD_CHECK(yamd_slash_filter("code", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_CODE_BLOCK);
    YAMD_CHECK(yamd_slash_filter("表格", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_TABLE);
    YAMD_CHECK(yamd_slash_filter("公式", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_MATH_BLOCK);
    YAMD_CHECK(yamd_slash_filter("提示块", out, 16) >= 5);
    memset(seen, 0, sizeof seen);
    total = yamd_slash_filter("提示块", out, 16);
    for (i = 0; i < total && i < 16; i++)
        for (int k = 0; k < 5; k++)
            if (cat[out[i]].kind == callout_kinds[k]) seen[k]++;
    for (int k = 0; k < 5; k++) YAMD_CHECK_INT(seen[k], 1);
    YAMD_CHECK(yamd_slash_filter("流程图", out, 16) >= 1);
    YAMD_CHECK_INT(cat[out[0]].kind, YAMD_SLASH_DIAGRAM_FLOW);
    YAMD_CHECK_INT((int)yamd_slash_filter("zzzzqqqqxxxx", out, 16), 0);
}

static void tc_sl_trigger(void) {
    yamd_slash_trigger t;
    char q64[80], q65[80];
    memset(&t, 0, sizeof t);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/", 1, 1, -1, &t), 1);
    YAMD_CHECK_INT((int)t.slash_start, 0);
    YAMD_CHECK_INT((int)t.query_start, 1);
    YAMD_CHECK_INT((int)t.query_end, 1);
    YAMD_CHECK_INT((int)t.line_end_full, 1);
    YAMD_CHECK_INT(yamd_slash_trigger_check("  /biao", 7, 7, YAMD_MD_PARAGRAPH, &t), 1);
    YAMD_CHECK_INT((int)t.slash_start, 2);
    YAMD_CHECK_INT((int)t.query_start, 3);
    YAMD_CHECK_INT((int)t.query_end, 7);
    /* CRLF line boundaries: second line "/tab" at offsets 6..10, full end 12. */
    YAMD_CHECK_INT(yamd_slash_trigger_check("prev\r\n/tab\r\nnext", 16, 10, -1, &t), 1);
    YAMD_CHECK_INT((int)t.line_start, 6);
    YAMD_CHECK_INT((int)t.line_end_no_eol, 10);
    YAMD_CHECK_INT((int)t.line_end_full, 12);
    YAMD_CHECK_INT((int)t.slash_start, 6);
    YAMD_CHECK_INT((int)t.query_end, 10);
    /* Rejections. */
    YAMD_CHECK_INT(yamd_slash_trigger_check("/ ", 2, 2, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("a/b", 3, 3, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("https://x/y", 11, 11, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/table x", 8, 6, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/table", 6, 3, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("\\/x", 3, 3, -1, &t), 0);
    q64[0] = '/'; memset(q64 + 1, 'a', 64); q64[65] = 0;
    q65[0] = '/'; memset(q65 + 1, 'a', 65); q65[66] = 0;
    YAMD_CHECK_INT(yamd_slash_trigger_check(q64, 65, 65, -1, &t), 1);
    YAMD_CHECK_INT(yamd_slash_trigger_check(q65, 66, 66, -1, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_CODE_BLOCK, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_MATH_BLOCK, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_FRONT_MATTER, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_HTML_BLOCK, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_TABLE, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_BLOCK_QUOTE, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_LIST, &t), 0);
    YAMD_CHECK_INT(yamd_slash_trigger_check("/x", 2, 2, YAMD_MD_ITEM, &t), 0);
}

static void tc_sl_replacement(void) {
    static const yamd_eol eols[2] = {YAMD_EOL_LF, YAMD_EOL_CRLF};
    static const char *nls[2] = {"\n", "\r\n"};
    size_t n = 0, k;
    const yamd_slash_item *cat = yamd_slash_catalog(&n);

    for (k = 0; k < n; k++) {
        int ei;
        for (ei = 0; ei < 2; ei++) {
            const char *nl = nls[ei];
            yamd_eol eol = eols[ei];
            int scen;
            for (scen = 0; scen < 6; scen++) {
                char doc[256], full[1024];
                size_t dl = 0, ls = 0, le = 0, rlen = 0, cr = 0, flen = 0;
                char *rep;
                yamd_md_type expect_type;
                int expect_adm = -1;
                int has_prev = scen == 2 || scen == 4 || scen == 5;
                int has_next = scen == 1 || scen == 3 || scen == 5;
                int prev_blank = scen == 3;
                if (has_prev) {
                    if (prev_blank) { memcpy(doc + dl, nl, strlen(nl)); dl += strlen(nl); }
                    else { memcpy(doc + dl, "Prev", 4); dl += 4; memcpy(doc + dl, nl, strlen(nl)); dl += strlen(nl); }
                }
                ls = dl;
                memcpy(doc + dl, "/x", 2); dl += 2;
                le = dl;
                if (scen == 1 || scen == 4) { memcpy(doc + dl, nl, strlen(nl)); dl += strlen(nl); }
                if (has_next) { memcpy(doc + dl, "Next", 4); dl += 4; }
                doc[dl] = 0;
                rep = yamd_slash_build_replacement(doc, dl, eol, ls, le, cat[k].kind, &rlen, &cr);
                YAMD_CHECK(rep != NULL);
                if (!rep) continue;
                YAMD_CHECK(cr <= rlen);
                snprintf(full, sizeof full, "%.*s%s%s", (int)ls, doc, rep, doc + le);
                {
                    yamd_md_document *md = sl_parse(full, strlen(full));
                    yamd_md_node *node = NULL;
                    YAMD_CHECK(md != NULL);
                    if (md && sl_kind_expect_block(cat[k].kind, &expect_type, &expect_adm)) {
                        YAMD_CHECK(sl_has_top_type(md, expect_type, expect_adm, &node));
                        if (node && expect_type == YAMD_MD_TABLE) {
                            YAMD_CHECK_INT(node->columns, 3);
                            YAMD_CHECK(node->first_child != NULL && node->first_child->next != NULL &&
                                       node->first_child->next->next != NULL);
                        }
                        if (node && cat[k].kind == YAMD_SLASH_TASK_LIST) {
                            YAMD_CHECK(node->first_child && node->first_child->task == 1);
                        }
                        if (has_prev && !prev_blank) YAMD_CHECK(sl_has_paragraph_text(md, "Prev"));
                        if (has_next) YAMD_CHECK(sl_has_paragraph_text(md, "Next"));
                    }
                    yamd_md_free(md);
                }
                /* Caret context and document bytes are valid UTF-8 boundaries. */
                YAMD_CHECK(ls + cr <= strlen(full));
                if (cat[k].kind == YAMD_SLASH_DIVIDER) {
                    size_t nl_s = strlen(nl);
                    YAMD_CHECK(cr >= 3 + nl_s);
                    YAMD_CHECK(strncmp(full + ls + cr - (3 + nl_s), "---", 3) == 0);
                } else {
                    size_t abs = ls + cr;
                    char fragbuf[256];
                    size_t flen2 = 0, fcaret = 0;
                    char *frag = yamd_slash_build_fragment(cat[k].kind, eol, &flen2, &fcaret);
                    YAMD_CHECK(frag != NULL);
                    if (frag) {
                        memcpy(fragbuf, full + abs - fcaret, flen2);
                        fragbuf[flen2] = 0;
                        YAMD_CHECK(strncmp(fragbuf, frag, flen2) == 0);
                    }
                    free(frag);
                }
                free(rep);
                (void)flen;
            }
        }
    }
    YAMD_CHECK(yamd_slash_build_replacement("/", 1, YAMD_EOL_LF, 2, 2, YAMD_SLASH_TABLE, NULL, NULL) == NULL);
    YAMD_CHECK(yamd_slash_build_replacement("/", 1, YAMD_EOL_LF, 0, 2, YAMD_SLASH_TABLE, NULL, NULL) == NULL);
    YAMD_CHECK(yamd_slash_build_replacement(NULL, 0, YAMD_EOL_LF, 0, 0, YAMD_SLASH_TABLE, NULL, NULL) == NULL);
}

static void tc_sl_diagrams(void) {
    static const yamd_slash_kind kinds[3] = {YAMD_SLASH_DIAGRAM_FLOW, YAMD_SLASH_DIAGRAM_SEQUENCE,
                                             YAMD_SLASH_DIAGRAM_PIE};
    static const yamd_diag_kind expect[3] = {YAMD_DIAG_FLOW, YAMD_DIAG_SEQUENCE, YAMD_DIAG_PIE};
    int i;
    for (i = 0; i < 3; i++) {
        size_t flen = 0, cr = 0;
        char *frag = yamd_slash_build_fragment(kinds[i], YAMD_EOL_LF, &flen, &cr);
        const char *body, *end;
        yamd_diag *d;
        YAMD_CHECK(frag != NULL);
        if (!frag) continue;
        body = strchr(frag, '\n');
        YAMD_CHECK(body != NULL);
        if (!body) { free(frag); continue; }
        body++;
        end = strstr(frag, "\n```");
        YAMD_CHECK(end != NULL);
        if (end) {
            d = yamd_diag_parse(body, (size_t)(end - body), 0);
            YAMD_CHECK(d != NULL);
            if (d) {
                YAMD_CHECK_INT((int)yamd_diag_get_kind(d), (int)expect[i]);
                if (i == 0) YAMD_CHECK(yamd_diag_node_count(d) >= 2 && yamd_diag_edge_count(d) >= 1);
                if (i == 1) {
                    char *dump = yamd_diag_dump(d);
                    YAMD_CHECK(dump != NULL && strstr(dump, "actor") != NULL &&
                               strstr(dump, "message") != NULL);
                    free(dump);
                }
                if (i == 2) YAMD_CHECK(yamd_diag_node_count(d) >= 2);
                yamd_diag_free(d);
            }
        }
        free(frag);
    }
}

static void tc_sl_table_matches_inserter(void) {
    yamd_doc tmp;
    size_t flen = 0, cr = 0;
    char *frag = yamd_slash_build_fragment(YAMD_SLASH_TABLE, YAMD_EOL_LF, &flen, &cr);
    const char *text;
    YAMD_CHECK(frag != NULL);
    YAMD_CHECK_INT((int)cr, 2);
    yamd_doc_init(&tmp);
    YAMD_CHECK_INT(yamd_edit_insert_table(&tmp, 3, 3), 1);
    text = yamd_doc_text(&tmp);
    YAMD_CHECK(text != NULL);
    if (text) {
        /* Extracted core rows must match exactly. */
        YAMD_CHECK(strstr(text, frag) != NULL);
    }
    yamd_doc_free(&tmp);
    free(frag);
}

static const yamd_test_case k_cases[] = {
    {"TC-SL-001", "斜杆目录（FR-CMD-006）：14 项目录字段非空、key 唯一、kind 一一对应且片段均非空不以 EOL 结尾", 1,
     tc_sl_catalog},
    {"TC-SL-002", "斜杆过滤（FR-CMD-006）：空串全量原序、英文/缩写/中文关键词分层匹配、提示块返回全部 5 项、乱码 0 项", 1,
     tc_sl_filter},
    {"TC-SL-003", "斜杆触发（FR-CMD-006）：空行/缩进/CRLF 区间精确，斜杠后空格、路径/URL、行中、超 64 字节及受限块类型全部拒绝", 1,
     tc_sl_trigger},
    {"TC-SL-004", "斜杆片段与邻接拼接（FR-CMD-006）：14 项 × LF/CRLF × 6 种前后邻接场景解析出预期块、邻段不粘连、光标上下文正确", 1,
     tc_sl_replacement},
    {"TC-SL-005", "斜杆图表模板探针（FR-CMD-006）：flow/sequence/pie 源码经 yamd_diag_parse 解析为对应图类型并含节点/连线", 1,
     tc_sl_diagrams},
    {"TC-SL-006", "斜杆表格与现有插入器一致（FR-CMD-006）：3×3 片段与 yamd_edit_insert_table 输出核心行一致且表头光标偏移为 2", 1,
     tc_sl_table_matches_inserter},
};

const yamd_test_suite yamd_suite_slash = {"slash", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0])};
