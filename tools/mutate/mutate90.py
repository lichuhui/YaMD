"""Mutations for smart punctuation (TC-WYS-036, FR-WYS-021): curly quote
selection, pairing and closing skip, escapes, dash/ellipsis conversion, code
and math exclusion, the two settings and their JSONC round trip, the Editor
page switches and the app text-input wiring."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

ER = "src/core/edit_rules.c"
ST = "src/service/settings.c"
SH = "src/shell/shell.c"
AP = "src/shell/app.c"
FILES = [ER, ST, SH, AP]
CASE = "TC-WYS-036"

MUTATIONS = [
    # ---- core input filter and flags ----
    ('sp_len_check', ER,
     "    if (!doc || !text || len != 1 || flags == 0) return 0;",
     "    if (!doc || !text || len != 2 || flags == 0) return 0;",
     CASE, 'only multi-character input is accepted'),
    ('sp_quotes_flag_ignored', ER,
     "        if (!(flags & YAMD_SMART_QUOTES)) return 0;",
     "        if (!(flags & YAMD_SMART_QUOTES) && flags < 0) return 0;",
     CASE, 'quotes convert even when the quote flag is off'),
    ('sp_dashes_flag_ignored', ER,
     "        if (!(flags & YAMD_SMART_DASHES)) return 0;",
     "        if (!(flags & YAMD_SMART_DASHES) && flags < 0) return 0;",
     CASE, 'dashes convert even when the dash flag is off'),
    ('sp_ellipsis_flag_ignored', ER,
     "    } else if (!(flags & YAMD_SMART_ELLIPSIS)) {\n        return 0;\n    }",
     "    } else if (!(flags & YAMD_SMART_ELLIPSIS) && flags < 0) {\n        return 0;\n    }",
     CASE, 'ellipses convert even when the ellipsis flag is off'),

    # ---- quote direction and context ----
    ('sp_double_quote_swapped', ER,
     "    if (quote == '\"') return opening ? 0x201C : 0x201D;",
     "    if (quote == '\"') return opening ? 0x201D : 0x201C;",
     CASE, 'double curly quotes are reversed'),
    ('sp_single_quote_swapped', ER,
     "    return opening ? 0x2018 : 0x2019;",
     "    return opening ? 0x2019 : 0x2018;",
     CASE, 'single curly quotes are reversed'),
    ('sp_no_prev_not_open', ER,
     "        int opening = !has_prev || smart_is_space(prev) || smart_is_open_punct(prev);",
     "        int opening = (has_prev && smart_is_space(prev)) || smart_is_open_punct(prev);",
     CASE, 'a quote at the start of the text closes instead of opening'),
    ('sp_space_not_open', ER,
     "        int opening = !has_prev || smart_is_space(prev) || smart_is_open_punct(prev);",
     "        int opening = !has_prev || smart_is_open_punct(prev);",
     CASE, 'whitespace before a quote no longer opens it'),
    ('sp_open_punct_not_open', ER,
     "        int opening = !has_prev || smart_is_space(prev) || smart_is_open_punct(prev);",
     "        int opening = !has_prev || smart_is_space(prev);",
     CASE, 'opening punctuation before a quote no longer opens it'),
    ('sp_space_nbsp_removed', ER,
     "           cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||",
     "           cp == 0xA1 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 || cp == 0x2029 ||",
     CASE, 'a non-breaking space before a quote no longer opens it'),
    ('sp_space_ideographic_removed', ER,
     "           cp == 0x202F || cp == 0x205F || cp == 0x3000 || cp == 0xFEFF;",
     "           cp == 0x202F || cp == 0x205F || cp == 0x3001 || cp == 0xFEFF;",
     CASE, 'an ideographic space before a quote no longer opens it'),
    ('sp_open_emdash_removed', ER,
     "    case 0x2014: /* em dash */",
     "    case 0x2015: /* em dash */",
     CASE, 'an em dash before a quote no longer opens it'),
    ('sp_open_corner_removed', ER,
     "    case 0x300C:",
     "    case 0x300D:",
     CASE, 'a corner bracket before a quote no longer opens it'),

    # ---- escapes ----
    ('sp_escape_parity', ER,
     "    return (n & 1u) != 0;",
     "    return n != 0;",
     CASE, 'an even run of backslashes also escapes'),
    ('sp_escape_quotes_skipped', ER,
     "        if (smart_escaped(src, at)) {",
     "        if (smart_escaped(src, at) && !pair_quotes) {",
     CASE, 'an escaped quote is still paired when pairing is on'),
    ('sp_escape_quote_not_consumed', ER,
     "            return yamd_doc_insert(doc, &ch, 1);",
     "            return yamd_doc_insert(doc, &ch, 0);",
     CASE, 'an escaped quote inserts nothing'),

    # ---- pairing and overtype ----
    ('sp_pair_ignores_toggle', ER,
     "        if (pair_quotes) {",
     "        if (pair_quotes || flags) {",
     CASE, 'a closing curly quote is skipped even with pairing off'),
    ('sp_pair_opening_reversed', ER,
     "                memcpy(pair, q, (size_t)qlen);\n"
     "                memcpy(pair + qlen, other, (size_t)olen);",
     "                memcpy(pair, other, (size_t)olen);\n"
     "                memcpy(pair + olen, q, (size_t)qlen);",
     CASE, 'an opening quote inserts the closing quote first'),
    ('sp_pair_opening_caret', ER,
     "                doc->caret = doc->anchor = at + (size_t)qlen;\n"
     "                return 1;\n"
     "            }\n"
     "        }\n"
     "        if (!yamd_doc_insert(doc, q, (size_t)qlen)) return 0;",
     "                doc->caret = doc->anchor = at + (size_t)qlen + (size_t)olen;\n"
     "                return 1;\n"
     "            }\n"
     "        }\n"
     "        if (!yamd_doc_insert(doc, q, (size_t)qlen)) return 0;",
     CASE, 'the caret lands after the paired quote instead of between'),
    ('sp_pair_skip_needs_closing', ER,
     "            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {",
     "            if (opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {",
     CASE, 'a closing quote no longer steps over the closing curly quote'),
    ('sp_pair_skip_wrong_cp', ER,
     "            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {",
     "            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 1)) {",
     CASE, 'the skip check looks for an opening curly quote'),
    ('sp_pair_skip_no_move', ER,
     "            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {\n"
     "                doc->caret = doc->anchor = at + (size_t)olen;",
     "            if (!opening && has_next && next == (uint32_t)smart_quote_cp(ch, 0)) {\n"
     "                doc->caret = doc->anchor = at;",
     CASE, 'stepping over a closing quote does not move the caret'),

    # ---- selection wrapping ----
    ('sp_selection_close_is_open', ER,
     "        clen = smart_encode(smart_quote_cp(ch, 0), close);",
     "        clen = smart_encode(smart_quote_cp(ch, 1), close);",
     CASE, 'selection wrapping closes with an opening quote'),
    ('sp_selection_allows_nonquote', ER,
     "        if (ch != '\"' && ch != '\\'') return 0;\n        olen = smart_encode",
     "        if (ch != '\"' && ch != '\\'' && flags < 0) return 0;\n        olen = smart_encode",
     CASE, 'dashes and dots wrap a selection'),
    ('sp_selection_anchor', ER,
     "        doc->anchor = start + (size_t)olen;\n"
     "        doc->caret = start + (size_t)olen + inner;",
     "        doc->anchor = start;\n"
     "        doc->caret = start + inner;",
     CASE, 'the wrapped selection no longer covers the original text'),

    # ---- dashes ----
    ('sp_dash_prev_wrong', ER,
     "        if (has_prev && prev == '-') {",
     "        if (has_prev && prev == '_') {",
     CASE, 'a single hyphen does not become an en dash'),
    ('sp_dash_run_guard', ER,
     "            if (p > 0 && src[p - 1] == '-') return 0;",
     "            if (p > 0 && src[p - 1] == '#') return 0;",
     CASE, 'an existing dash run is converted again'),
    ('sp_dash_escape_ignored', ER,
     "            if (p > 0 && src[p - 1] == '-') return 0;\n"
     "            if (smart_escaped(src, p)) return 0;\n"
     "            dlen = smart_encode(0x2013, dash);",
     "            if (p > 0 && src[p - 1] == '-') return 0;\n"
     "            if (smart_escaped(src, p) && flags < 0) return 0;\n"
     "            dlen = smart_encode(0x2013, dash);",
     CASE, 'an escaped hyphen still becomes an en dash'),
    ('sp_dash_wrong_cp', ER,
     "            dlen = smart_encode(0x2013, dash);",
     "            dlen = smart_encode(0x2014, dash);",
     CASE, '-- becomes an em dash instead of an en dash'),
    ('sp_dash_caret', ER,
     "            if (!yamd_doc_replace(doc, p, at, dash, (size_t)dlen)) return 0;\n"
     "            doc->caret = doc->anchor = p + (size_t)dlen;\n"
     "            return 1;\n"
     "        }\n"
     "        if (has_prev && prev == 0x2013) {",
     "            if (!yamd_doc_replace(doc, p, at, dash, (size_t)dlen)) return 0;\n"
     "            doc->caret = doc->anchor = p + 1;\n"
     "            return 1;\n"
     "        }\n"
     "        if (has_prev && prev == 0x2013) {",
     CASE, 'the caret lands inside the en dash'),
    ('sp_emdash_prev_wrong', ER,
     "        if (has_prev && prev == 0x2013) {",
     "        if (has_prev && prev == 0x2014) {",
     CASE, 'typing a dash after an en dash does not make an em dash'),
    ('sp_emdash_escape_ignored', ER,
     "            p = at - (size_t)nprev;\n"
     "            if (smart_escaped(src, p)) return 0;\n"
     "            dlen = smart_encode(0x2014, dash);",
     "            p = at - (size_t)nprev;\n"
     "            if (smart_escaped(src, p) && flags < 0) return 0;\n"
     "            dlen = smart_encode(0x2014, dash);",
     CASE, 'an escaped en dash still becomes an em dash'),
    ('sp_emdash_wrong_cp', ER,
     "            dlen = smart_encode(0x2014, dash);",
     "            dlen = smart_encode(0x2013, dash);",
     CASE, '--- stays an en dash instead of an em dash'),
    ('sp_emdash_start_wrong', ER,
     "            p = at - (size_t)nprev;",
     "            p = at - 1;",
     CASE, 'the em dash replacement starts inside the en dash'),

    # ---- ellipsis ----
    ('sp_ellipsis_second_dot', ER,
     "    if (at >= 2 && src[at - 1] == '.' && src[at - 2] == '.' &&",
     "    if (at >= 2 && src[at - 1] == '.' && src[at - 2] != '.' &&",
     CASE, 'two dots do not become an ellipsis'),
    ('sp_ellipsis_run_guard', ER,
     "        (at == 2 || src[at - 3] != '.') && !smart_escaped(src, at - 2)) {",
     "        (at == 2 || src[at - 3] == '.') && !smart_escaped(src, at - 2)) {",
     CASE, 'a fourth dot after three dots is converted'),
    ('sp_ellipsis_escape_ignored', ER,
     "        (at == 2 || src[at - 3] != '.') && !smart_escaped(src, at - 2)) {",
     "        (at == 2 || src[at - 3] != '.') && !smart_escaped(src, at)) {",
     CASE, 'an escaped run of dots still becomes an ellipsis'),
    ('sp_ellipsis_wrong_cp', ER,
     "        int elen = smart_encode(0x2026, ell);",
     "        int elen = smart_encode(0x2025, ell);",
     CASE, 'the wrong code point is inserted for an ellipsis'),
    ('sp_ellipsis_caret', ER,
     "        doc->caret = doc->anchor = at - 2 + (size_t)elen;",
     "        doc->caret = doc->anchor = at - 2 + 1;",
     CASE, 'the caret lands inside the ellipsis'),
    ('sp_prev_zero', ER,
     "    if (at == 0) return 0;",
     "    if (at == 0) return 1;",
     CASE, 'the caret at the start of the text has a previous character'),

    # ---- code / math / HTML exclusion ----
    ('sp_blocked_code_removed', ER,
     "    return type == YAMD_MD_CODE_BLOCK || type == YAMD_MD_MATH_BLOCK ||",
     "    return type == YAMD_MD_HEADING || type == YAMD_MD_MATH_BLOCK ||",
     CASE, 'fenced code blocks are no longer excluded'),
    ('sp_blocked_math_removed', ER,
     "    return type == YAMD_MD_CODE_BLOCK || type == YAMD_MD_MATH_BLOCK ||",
     "    return type == YAMD_MD_CODE_BLOCK || type == YAMD_MD_HEADING ||",
     CASE, 'math blocks are no longer excluded'),
    ('sp_blocked_diagram_removed', ER,
     "           type == YAMD_MD_DIAGRAM_BLOCK || type == YAMD_MD_FRONT_MATTER ||",
     "           type == YAMD_MD_TABLE || type == YAMD_MD_FRONT_MATTER ||",
     CASE, 'diagram blocks are no longer excluded'),
    ('sp_blocked_front_removed', ER,
     "           type == YAMD_MD_DIAGRAM_BLOCK || type == YAMD_MD_FRONT_MATTER ||",
     "           type == YAMD_MD_DIAGRAM_BLOCK || type == YAMD_MD_TOC ||",
     CASE, 'front matter is no longer excluded'),
    ('sp_blocked_html_removed', ER,
     "           type == YAMD_MD_HTML_BLOCK;",
     "           type == YAMD_MD_FOOTNOTE_DEF;",
     CASE, 'raw HTML blocks are no longer excluded'),
    ('sp_block_span_bounds', ER,
     "                blocked = at >= start && at <= end;",
     "                blocked = at > start && at < end;",
     CASE, 'the caret at a fenced block content edge is not excluded'),
    ('sp_front_bounds', ER,
     "        if (root->type == YAMD_MD_FRONT_MATTER || root->type == YAMD_MD_HTML_BLOCK) {\n"
     "            blocked = at >= root->start && at <= root->end;",
     "        if (root->type == YAMD_MD_FRONT_MATTER || root->type == YAMD_MD_HTML_BLOCK) {\n"
     "            blocked = at >= root->start && at < root->start;",
     CASE, 'front matter and HTML block ranges never block'),
    ('sp_ensure_inlines_skipped', ER,
     "    if (!blocked && root && yamd_md_ensure_inlines(md, root) == 0) {",
     "    if (!blocked && root && yamd_md_ensure_inlines(md, root) == 1) {",
     CASE, 'inline code/math/HTML nodes are never examined'),
    ('sp_inline_strict_bounds', ER,
     "        if (n->type == types[i] && n->start < at && at < n->end) return 1;",
     "        if (n->type == types[i] && n->start <= at && at <= n->end) return 1;",
     CASE, 'the caret at an inline span edge counts as inside it'),
    ('sp_inline_code_type', ER,
     "        types[0] = YAMD_MD_CODE;",
     "        types[0] = YAMD_MD_LINK;",
     CASE, 'inline code spans are no longer checked'),
    ('sp_inline_math_type', ER,
     "        types[1] = YAMD_MD_MATH_INLINE;",
     "        types[1] = YAMD_MD_LINK;",
     CASE, 'inline math spans are no longer checked'),
    ('sp_inline_html_type', ER,
     "        types[2] = YAMD_MD_HTML_INLINE;",
     "        types[2] = YAMD_MD_LINK;",
     CASE, 'inline HTML spans are no longer checked'),
    ('sp_inline_count', ER,
     "        blocked = smart_find_inline(root, at, types, 3);",
     "        blocked = smart_find_inline(root, at, types, 2);",
     CASE, 'only two of the three inline node types are checked'),

    # ---- settings ----
    ('st_default_smart_quotes_on', ST,
     "    settings->smart_quotes = 0;",
     "    settings->smart_quotes = 1;",
     "TC-PREF-001", 'smart quotes defaults to on'),
    ('st_default_smart_dashes_on', ST,
     "    settings->smart_dashes = 0;",
     "    settings->smart_dashes = 1;",
     "TC-PREF-001", 'smart dashes defaults to on'),
    ('st_load_smart_quotes_ignored', ST,
     "            parsed.smart_quotes = value;",
     "            parsed.smart_quotes = 0;",
     "TC-PREF-001", 'config smart_quotes is not read'),
    ('st_load_smart_dashes_ignored', ST,
     "            parsed.smart_dashes = value;",
     "            parsed.smart_dashes = 0;",
     "TC-PREF-001", 'config smart_dashes is not read'),
    ('st_load_smart_dashes_from_quotes', ST,
     "            parsed.smart_dashes = value;",
     "            parsed.smart_dashes = parsed.smart_quotes;",
     "TC-PREF-001", 'smart_dashes copies the quotes value'),
    ('st_save_smart_quotes_always_false', ST,
     '        ok = fputs(settings->smart_quotes ? "  \\"smart_quotes\\": true,\\n"\n'
     '                                          : "  \\"smart_quotes\\": false,\\n",\n'
     '                   f) >= 0;',
     '        ok = fputs(settings->smart_quotes ? "  \\"smart_quotes\\": false,\\n"\n'
     '                                          : "  \\"smart_quotes\\": false,\\n",\n'
     '                   f) >= 0;',
     "TC-PREF-001", 'saving smart_quotes always writes false'),
    ('st_save_smart_dashes_always_true', ST,
     '        ok = fputs(settings->smart_dashes ? "  \\"smart_dashes\\": true,\\n"\n'
     '                                          : "  \\"smart_dashes\\": false,\\n",\n'
     '                   f) >= 0;',
     '        ok = fputs(settings->smart_dashes ? "  \\"smart_dashes\\": true,\\n"\n'
     '                                          : "  \\"smart_dashes\\": true,\\n",\n'
     '                   f) >= 0;',
     CASE, 'saving smart_dashes always writes true'),

    # ---- shell Preferences switches ----
    ('sh_smart_quotes_missing', SH,
     '    (void)cui_switch_ex(ctx, "Smart quotes", &shell->preferences_smart_quotes, NULL);',
     '    (void)shell->preferences_smart_quotes;',
     CASE, 'the Editor page has no Smart quotes switch'),
    ('sh_smart_dashes_missing', SH,
     '    (void)cui_switch_ex(ctx, "Smart dashes", &shell->preferences_smart_dashes, NULL);',
     '    (void)shell->preferences_smart_dashes;',
     CASE, 'the Editor page has no Smart dashes switch'),
    ('sh_smart_quotes_wrong_field', SH,
     '    (void)cui_switch_ex(ctx, "Smart quotes", &shell->preferences_smart_quotes, NULL);',
     '    (void)cui_switch_ex(ctx, "Smart quotes", &shell->preferences_smart_dashes, NULL);',
     CASE, 'the Smart quotes switch edits the dashes field'),
    ('sh_smart_dashes_wrong_field', SH,
     '    (void)cui_switch_ex(ctx, "Smart dashes", &shell->preferences_smart_dashes, NULL);',
     '    (void)cui_switch_ex(ctx, "Smart dashes", &shell->preferences_smart_quotes, NULL);',
     CASE, 'the Smart dashes switch edits the quotes field'),

    # ---- app wiring ----
    ('app_open_prefill_quotes_zero', AP,
     "        app->shell.preferences_smart_quotes = app->settings.smart_quotes != 0;",
     "        app->shell.preferences_smart_quotes = 0;",
     CASE, 'opening Preferences always shows smart quotes off'),
    ('app_open_prefill_dashes_zero', AP,
     "        app->shell.preferences_smart_dashes = app->settings.smart_dashes != 0;",
     "        app->shell.preferences_smart_dashes = 0;",
     CASE, 'opening Preferences always shows smart dashes off'),
    ('app_open_prefill_swapped', AP,
     "        app->shell.preferences_smart_quotes = app->settings.smart_quotes != 0;\n"
     "        app->shell.preferences_smart_dashes = app->settings.smart_dashes != 0;",
     "        app->shell.preferences_smart_quotes = app->settings.smart_dashes != 0;\n"
     "        app->shell.preferences_smart_dashes = app->settings.smart_quotes != 0;",
     CASE, 'opening Preferences swaps the two smart-punctuation switches'),
    ('app_save_quotes_keeps_old', AP,
     "    next.smart_quotes = sh->preferences_smart_quotes ? 1 : 0;",
     "    next.smart_quotes = app->settings.smart_quotes;",
     CASE, 'saving Preferences keeps the old smart_quotes value'),
    ('app_save_dashes_keeps_old', AP,
     "    next.smart_dashes = sh->preferences_smart_dashes ? 1 : 0;",
     "    next.smart_dashes = app->settings.smart_dashes;",
     CASE, 'saving Preferences keeps the old smart_dashes value'),
    ('app_save_quotes_from_dashes', AP,
     "    next.smart_quotes = sh->preferences_smart_quotes ? 1 : 0;",
     "    next.smart_quotes = sh->preferences_smart_dashes ? 1 : 0;",
     CASE, 'saving smart_quotes reads the dashes switch'),
    ('app_save_dashes_from_quotes', AP,
     "    next.smart_dashes = sh->preferences_smart_dashes ? 1 : 0;",
     "    next.smart_dashes = sh->preferences_smart_quotes ? 1 : 0;",
     CASE, 'saving smart_dashes reads the quotes switch'),
    ('app_text_smart_disabled', AP,
     "            if (yamd_edit_smart_punct_md(&app->doc, ev->text, ev->text_len, smart_flags,",
     "            if (yamd_edit_smart_punct_md(&app->doc, ev->text, 0, smart_flags,",
     CASE, 'typed text never reaches smart punctuation'),
    ('app_text_ignores_render', AP,
     "        if (app->shell.render && (app->settings.smart_quotes || app->settings.smart_dashes)) {",
     "        if (app->settings.smart_quotes || app->settings.smart_dashes) {",
     CASE, 'smart punctuation also runs in the source view'),
    ('app_text_quotes_flag_missing', AP,
     "            if (app->settings.smart_quotes) smart_flags |= YAMD_SMART_QUOTES;",
     "            if (app->settings.smart_quotes) smart_flags |= 0;",
     CASE, 'the app never enables the smart-quotes flag'),
    ('app_text_dashes_flag_missing', AP,
     "            if (app->settings.smart_dashes) smart_flags |= YAMD_SMART_DASHES | YAMD_SMART_ELLIPSIS;",
     "            if (app->settings.smart_dashes) smart_flags |= YAMD_SMART_DASHES;",
     CASE, 'the app never enables the ellipsis flag'),
    ('app_text_dashes_from_quotes', AP,
     "            if (app->settings.smart_dashes) smart_flags |= YAMD_SMART_DASHES | YAMD_SMART_ELLIPSIS;",
     "            if (app->settings.smart_quotes) smart_flags |= YAMD_SMART_DASHES | YAMD_SMART_ELLIPSIS;",
     CASE, 'the dash/ellipsis flags follow the quotes switch'),
    ('app_text_pair_quotes_wrong', AP,
     "                                         app->settings.auto_pair_brackets, rendered_md(app))) {",
     "                                         0, rendered_md(app))) {",
     CASE, 'the app tells smart quotes that pairing is always off'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
