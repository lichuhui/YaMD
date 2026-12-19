"""Mutations for round 131: five built-in importers (FR-IO-005/006 1.x) --
reStructuredText, Org, MediaWiki, DokuWiki and Textile shared helpers,
format detection/dispatch, and each converter's block/inline logic."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

COM = "src/service/import_common.c"
IMP = "src/service/import.c"
RST = "src/service/import_rst.c"
ORG = "src/service/import_org.c"
MW = "src/service/import_mediawiki.c"
DK = "src/service/import_dokuwiki.c"
TX = "src/service/import_textile.c"
FILES = [COM, IMP, RST, ORG, MW, DK, TX]
C29 = "TC-IO-029"
C35 = "TC-IO-035"
C36 = "TC-IO-036"
C37 = "TC-IO-037"
C38 = "TC-IO-038"
C39 = "TC-IO-039"

MUTATIONS = [
    # ---- shared import helpers ----
    ('com_ent_hex', COM,
     r'''cp = cp * 16ul + (unsigned long)(c - '0');''',
     r'''cp = cp * 16ul + (unsigned long)(c - '1');''',
     C35, 'hex numeric entity digit loses one'),
    ('com_ent_dec', COM,
     r'''cp = cp * 10ul + (unsigned long)(name[k] - '0');''',
     r'''cp = cp * 10ul + (unsigned long)(name[k] - '1');''',
     C35, 'decimal numeric entity digit loses one'),
    ('com_ent_amp', COM,
     r'''{ "amp", 3, "&" },       { "lt", 2, "<" },''',
     r'''{ "amp", 3, "A" },       { "lt", 2, "<" },''',
     C35, '&amp; decodes to A'),
    ('com_ent_mdash', COM,
     r'''{ "mdash", 5, "\xE2\x80\x94" }''',
     r'''{ "mdash", 5, "\xE2\x80\x93" }''',
     C35, '&mdash; becomes an en dash'),
    ('com_ent_numeric_utf8', COM,
     r'''if (numeric) {
            import_utf8(out, cp);''',
     r'''if (numeric) {
            import_utf8(out, cp + 1);''',
     C35, 'numeric entity decodes to the next code point'),
    ('com_utf8_three', COM,
     r'''b[n++] = (char)(0xE0ul | (cp >> 12));''',
     r'''b[n++] = (char)(0xE0ul | (cp >> 11));''',
    C35, 'three-byte UTF-8 lead byte shifts 11 bits'),
    ('com_text_drop_star', COM,
     r'''if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' || c == '<' ||
            c == '>' || c == '$' || c == '~' || c == '^' || c == '|') {''',
     r'''if (c == '\\' || c == '`' || c == '_' || c == '[' || c == ']' || c == '<' ||
            c == '>' || c == '$' || c == '~' || c == '^' || c == '|') {''',
     C39, 'text escaping skips asterisks'),
    ('com_code_span_ticks', COM,
     r'''for (i = 0; i < max_run + 1; i++) (void)yamd_md_buf_append(out, "`", 1);
    pad = plain.len > 0 &&''',
     r'''for (i = 0; i < max_run; i++) (void)yamd_md_buf_append(out, "`", 1);
    pad = plain.len > 0 &&''',
     C35, 'code span uses too few fence backticks'),
    ('com_code_span_pad', COM,
     r'''    if (pad) (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, plain.data ? plain.data : "", plain.len);''',
     r'''    if (!pad) (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, plain.data ? plain.data : "", plain.len);''',
     C35, 'code span padding is inverted'),
    ('com_link_safe', COM,
     r'''    if (!import_url_safe(url, url_len)) {
        yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
        return;
    }''',
     r'''    if (url_len == 0) {
        yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
        return;
    }''',
     C38, 'unsafe link URL is emitted as a link'),
    ('com_image_safe', COM,
     r'''    if (!import_url_safe(url, url_len)) {
        yamd_import_text(out, alt ? alt : "", alt_len);
        return;
    }''',
     r'''    if (url_len == 0) {
        yamd_import_text(out, alt ? alt : "", alt_len);
        return;
    }''',
     C38, 'unsafe image URL is emitted as an image'),
    ('com_link_close', COM,
     r'''    (void)yamd_md_buf_append(out, "[", 1);
    yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
    (void)yamd_md_buf_append(out, "](", 2);''',
     r'''    (void)yamd_md_buf_append(out, "[", 1);
    yamd_import_text(out, label && label_len ? label : url, label && label_len ? label_len : url_len);
    (void)yamd_md_buf_append(out, "] (", 3);''',
     C35, 'link target gets a space before the parenthesis'),
    ('com_image_prefix', COM,
     r'''(void)yamd_md_buf_append(out, "![", 2);''',
     r'''(void)yamd_md_buf_append(out, "[", 2);''',
     C35, 'image marker loses its exclamation point'),
    ('com_finish_newlines', COM,
     r'''if (out->len > 0) (void)yamd_md_buf_append(out, "\n\n", 2);''',
     r'''if (out->len > 0) (void)yamd_md_buf_append(out, "\n", 1);''',
     C35, 'finished blocks separate with one newline only'),
    ('com_code_lang_guard', COM,
     r'''    if (lang && lang_len) {''',
     r'''    if (lang && !lang_len) {''',
     C35, 'code block language is never written'),
    ('com_code_trailing_nl', COM,
     r'''if (body[body_len - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);''',
     r'''if (body[body_len - 1] == '\n') (void)yamd_md_buf_append(out, "\n", 1);''',
     C35, 'code block adds a newline before the closing fence'),
    ('com_code_ticks_extra', COM,
     r'''    for (i = 0; i < ticks; i++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang_len) {''',
     r'''    for (i = 0; i <= ticks; i++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang_len) {''',
     C35, 'code block opens with an extra fence backtick'),
    ('com_plain_amp_trigger', COM,
     r'''        if (s[i] == '&') {''',
     r'''        if (s[i] == ';') {''',
     C35, 'plain text no longer decodes entities'),
    ('com_plain_amp_emit', COM,
     r'''            if (import_entity(s, len, &p, &tmp)) {
                (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);''',
     r'''            if (import_entity(s, len, &p, &tmp)) {
                (void)yamd_md_buf_append(out, s + i, 1);''',
     C35, 'decoded entity bytes are discarded'),

    # ---- format detection, names and dispatch ----
    ('imp_ext_rest', IMP,
     r'''    if (imp_ext_is(dot, ".rst") || imp_ext_is(dot, ".rest")) return YAMD_IMPORT_RST;''',
     r'''    if (imp_ext_is(dot, ".rst") || imp_ext_is(dot, ".restx")) return YAMD_IMPORT_RST;''',
     C29, '.rest extension is not detected'),
    ('imp_ext_org', IMP,
     r'''    if (imp_ext_is(dot, ".org")) return YAMD_IMPORT_ORG;''',
     r'''    if (imp_ext_is(dot, ".org")) return YAMD_IMPORT_RST;''',
     C29, '.org maps to the RST importer'),
    ('imp_ext_wiki', IMP,
     r'''    if (imp_ext_is(dot, ".mediawiki") || imp_ext_is(dot, ".wiki"))''',
     r'''    if (imp_ext_is(dot, ".mediawiki") || imp_ext_is(dot, ".wik"))''',
     C29, '.wiki extension is not detected'),
    ('imp_ext_doku', IMP,
     r'''    if (imp_ext_is(dot, ".dokuwiki") || imp_ext_is(dot, ".doku")) return YAMD_IMPORT_DOKUWIKI;''',
     r'''    if (imp_ext_is(dot, ".dokuwiki") || imp_ext_is(dot, ".dokux")) return YAMD_IMPORT_DOKUWIKI;''',
     C29, '.doku extension is not detected'),
    ('imp_ext_textile', IMP,
     r'''    if (imp_ext_is(dot, ".textile")) return YAMD_IMPORT_TEXTILE;''',
     r'''    if (imp_ext_is(dot, ".textile")) return YAMD_IMPORT_NONE;''',
     C29, '.textile maps to no importer'),
    ('imp_ext_fold', IMP,
     r'''        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);''',
     r'''        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 0);''',
     C29, 'extension comparison stops folding upper case'),
    ('imp_name_rst', IMP,
     r'''    case YAMD_IMPORT_RST: return "rst";''',
     r'''    case YAMD_IMPORT_RST: return "rest";''',
     C29, 'RST format name is wrong'),
    ('imp_label_rst', IMP,
     r'''    case YAMD_IMPORT_RST: return "reStructuredText";''',
     r'''    case YAMD_IMPORT_RST: return "ReST";''',
     C29, 'RST format label is wrong'),
    ('imp_label_org', IMP,
     r'''    case YAMD_IMPORT_ORG: return "Org";''',
     r'''    case YAMD_IMPORT_ORG: return "Org mode";''',
     C29, 'Org format label is wrong'),
    ('imp_name_mw', IMP,
     r'''    case YAMD_IMPORT_MEDIAWIKI: return "mediawiki";''',
     r'''    case YAMD_IMPORT_MEDIAWIKI: return "wiki";''',
     C29, 'MediaWiki format name is wrong'),
    ('imp_name_dk', IMP,
     r'''    case YAMD_IMPORT_DOKUWIKI: return "dokuwiki";''',
     r'''    case YAMD_IMPORT_DOKUWIKI: return "doku";''',
     C29, 'DokuWiki format name is wrong'),
    ('imp_label_tx', IMP,
     r'''    case YAMD_IMPORT_TEXTILE: return "Textile";''',
     r'''    case YAMD_IMPORT_TEXTILE: return "Text";''',
     C29, 'Textile format label is wrong'),
    ('imp_dispatch_rst', IMP,
     r'''        return yamd_import_rst_to_markdown((const char *)data, len, out, out_len, err, err_cap);''',
     r'''        return yamd_import_org_to_markdown((const char *)data, len, out, out_len, err, err_cap);''',
     C35, 'RST format dispatches to the Org importer'),
    ('imp_dispatch_mw', IMP,
     r'''        return yamd_import_mediawiki_to_markdown((const char *)data, len, out, out_len, err,
                                                 err_cap);''',
     r'''        return yamd_import_dokuwiki_to_markdown((const char *)data, len, out, out_len, err,
                                                 err_cap);''',
     C37, 'MediaWiki format dispatches to the DokuWiki importer'),
    ('imp_dispatch_tx', IMP,
     r'''        return yamd_import_textile_to_markdown((const char *)data, len, out, out_len, err,
                                               err_cap);''',
     r'''        return yamd_import_org_to_markdown((const char *)data, len, out, out_len, err,
                                               err_cap);''',
     C39, 'Textile format dispatches to the Org importer'),

    # ---- reStructuredText ----
    ('rst_level_eq', RST,
     r'''    case '=': return 1;
    case '-': return 2;''',
     r'''    case '=': return 2;
    case '-': return 2;''',
     C35, 'overline/underline = heading becomes level two'),
    ('rst_underline_short', RST,
     r'''if (!rst_is_adornment(s + nls + ua, ul) || ul < 3 || ul < tl) return 0;''',
     r'''if (!rst_is_adornment(s + nls + ua, ul) || ul < 3 || ul < tl + 2) return 0;''',
     C35, 'equal-length underline is rejected'),
    ('rst_overline_char', RST,
     r'''if (rst_indent_of(s + u2ls, u2ll) != 0 || !rst_is_adornment(s + u2ls + u2a, ul) ||
            s[u2ls + u2a] != s[ls] || ul < 3)''',
     r'''if (rst_indent_of(s + u2ls, u2ll) != 0 || !rst_is_adornment(s + u2ls + u2a, ul) ||
            s[u2ls + u2a] == s[ls] || ul < 3)''',
     C35, 'overline matching char comparison is inverted'),
    ('rst_target_colon', RST,
     r'''while (colon < tl && t[colon] != ':') colon++;''',
     r'''while (colon < tl && t[colon] != ';') colon++;''',
     C35, 'hyperlink target definition is never parsed'),
    ('rst_target_find_len', RST,
     r'''        if (strlen(ctx->target_name[i]) == nlen &&
            rst_ci_equal_n(ctx->target_name[i], name, nlen))
            return ctx->target_url[i];''',
     r'''        if (strlen(ctx->target_name[i]) == nlen + 1 &&
            rst_ci_equal_n(ctx->target_name[i], name, nlen))
            return ctx->target_url[i];''',
     C35, 'named target lookup rejects its own name'),
    ('rst_role_math', RST,
     r'''if (rst_ci_prefix(role, role_len, "math")) {''',
     r'''if (rst_ci_prefix(role, role_len, "maths")) {''',
     C35, ':math: role is not recognized'),
    ('rst_role_code', RST,
     r'''if (rst_ci_prefix(role, role_len, "code") || rst_ci_prefix(role, role_len, "literal"))''',
     r'''if (rst_ci_prefix(role, role_len, "codex") || rst_ci_prefix(role, role_len, "literal"))''',
     C35, ':code: role is not recognized'),
    ('rst_role_sub', RST,
     r'''} else if (rst_ci_prefix(role, role_len, "sub")) {''',
     r'''} else if (rst_ci_prefix(role, role_len, "subx")) {''',
     C35, ':sub: role is not recognized'),
    ('rst_literal_ticks', RST,
     r'''if (c == '`' && i + 1 < len && s[i + 1] == '`') {''',
     r'''if (c == '`' && i + 1 < len && s[i + 1] == '~') {''',
     C35, 'double-backtick literal is not recognized'),
    ('rst_interpreted_link', RST,
     r'''if (k < len && s[k] == '_') {
                    is_link = 1;''',
     r'''if (k < len && s[k] == '-') {
                    is_link = 1;''',
     C35, 'interpreted text link suffix is not recognized'),
    ('rst_link_label_trim', RST,
     r'''while (lab_en > inner_s && (s[lab_en - 1] == ' ' || s[lab_en - 1] == '\t'))
                            lab_en--;''',
     r'''while (lab_en > inner_s && (s[lab_en - 1] == '\t' || s[lab_en - 1] == '\t'))
                            lab_en--;''',
     C35, 'link label keeps its trailing space'),
    ('rst_target_ref_find', RST,
     r'''const char *url = rst_target_find(ctx, s + inner_s, inner_e - inner_s);''',
     r'''const char *url = rst_target_find(ctx, s + inner_s, inner_e - inner_s + 1);''',
     C35, '`name`_ target lookup includes the closing character'),
    ('rst_footnote_ref', RST,
     r'''if (j + 1 < len && s[j] == ']' && s[j + 1] == '_' && j > i + 1) {''',
     r'''if (j + 1 < len && s[j] == ']' && s[j + 1] == '-' && j > i + 1) {''',
     C35, 'footnote reference [1]_ is not recognized'),
    ('rst_plain_target_find', RST,
     r'''const char *url = rst_target_find(ctx, s + w, i - w);''',
     r'''const char *url = rst_target_find(ctx, s + w, i - w + 1);''',
     C35, 'plain named reference lookup includes the underscore'),
    ('rst_note_tag', RST,
     r'''{ "note::", "NOTE" }''',
     r'''{ "note::", "WARN" }''',
     C35, 'note admonition uses the wrong tag'),
    ('rst_image_alt_option', RST,
     r'''if (t2l > 5 && text[l2s + a2] == ':' &&
                            strncmp(text + l2s + a2, ":alt:", 5) == 0) {''',
     r'''if (t2l > 5 && text[l2s + a2] == ':' &&
                            strncmp(text + l2s + a2, ":altx", 5) == 0) {''',
     C35, 'image :alt: option is not recognized'),
    ('rst_image_alt_len', RST,
     r'''yamd_import_image(&buf, alt, strlen(alt), url, strlen(url));''',
     r'''yamd_import_image(&buf, alt, 0, url, strlen(url));''',
     C35, 'image alt text is dropped'),
    ('rst_math_fence', RST,
     r'''(void)yamd_md_buf_append(&buf, "$$\n", 3);''',
     r'''(void)yamd_md_buf_append(&buf, "$\n", 2);''',
     C35, 'math directive opens with a single dollar'),
    ('rst_literal_colon', RST,
     r'''if (!spaced) (void)yamd_md_buf_append(&para, ":", 1);''',
     r'''if (spaced) (void)yamd_md_buf_append(&para, ":", 1);''',
     C35, 'literal marker colon handling is inverted'),
    ('rst_literal_base', RST,
     r'''int base = 0;''',
     r'''int base = 4;''',
     C35, 'literal block base indent skips its own body'),
    ('rst_footnote_colon', RST,
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "]: ", 3);''',
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "]; ", 3);''',
     C35, 'footnote definition colon is replaced'),
    ('rst_ordered_sep', RST,
     r'''snprintf(num, sizeof num, "%d. ", number > 0 ? number : 1);''',
     r'''snprintf(num, sizeof num, "%d) ", number > 0 ? number : 1);''',
     C35, 'ordered list marker uses parentheses'),
    ('rst_nested_level', RST,
     r'''if (list_depth < 64) list_indent[list_depth++] = lvl;''',
     r'''if (list_depth < 64) list_indent[list_depth] = lvl;''',
     C35, 'nested list depth is not incremented'),
    ('rst_list_prefix', RST,
     r'''        prefix[k++] = ' ';
        prefix[k++] = ' ';''',
     r'''        prefix[k++] = ' ';
        prefix[k++] = '\t';''',
     C35, 'nested list prefix uses a tab'),
    ('rst_code_lang_start', RST,
     r'''size_t lang_st = 3 + (rst_ci_prefix(t + 3, tl - 3, "code-block::") ? 12 : 6);''',
     r'''size_t lang_st = 3 + (rst_ci_prefix(t + 3, tl - 3, "code-block::") ? 11 : 6);''',
     C35, 'code-block directive language starts one char early'),
    ('rst_min_indent', RST,
     r'''            if (ind < min_indent) min_indent = ind;''',
     r'''            if (ind > min_indent) min_indent = ind;''',
     C35, 'indented body minimum indent is never lowered'),
    ('rst_indent_strip', RST,
     r'''                if (s[ls + (size_t)k] == ' ') {
                    strip--;
                    k++;
                } else if (s[ls + (size_t)k] == '\t') {''',
     r'''                if (s[ls + (size_t)k] == ' ') {
                    strip--;
                    k += 2;
                } else if (s[ls + (size_t)k] == '\t') {''',
     C35, 'indented body strips two columns per space'),

    # ---- Org ----
    ('org_underline_tag', ORG,
     r'''                if (c == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (c == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);''',
     r'''                if (c == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (c == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "<b>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);''',
     C36, '_under_ maps to <b> instead of <u>'),
    ('org_italic_marker', ORG,
     r'''                else if (c == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);''',
     r'''                else if (c == '/') (void)yamd_md_buf_append(out, "/", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);''',
     C36, '/italic/ is not translated to Markdown emphasis'),
    ('org_verbatim_open', ORG,
     r'''if ((c == '=' || c == '~') && i + 1 < len) {''',
     r'''if ((c == '=' || c == '^') && i + 1 < len) {''',
     C36, '~tilde~ verbatim is not recognized'),
    ('org_link_sep', ORG,
     r'''if (s[k] == ']' && s[k + 1] == '[') {''',
     r'''if (s[k] == ']' && s[k + 1] == ']') {''',
     C36, 'Org link description separator is not recognized'),
    ('org_file_prefix', ORG,
     r'''                if (target_len >= 5 && org_ci_prefix(s + target_st, target_len, "file:")) {
                    target_st += 5;
                    target_len -= 5;
                }''',
     r'''                if (target_len >= 5 && org_ci_prefix(s + target_st, target_len, "file:")) {
                    target_st += 4;
                    target_len -= 5;
                }''',
     C36, 'file: prefix leaves its colon in image targets'),
    ('org_image_png', ORG,
     r'''".png", ".jpg", ".jpeg", ".gif", ".webp",''',
     r'''".pnx", ".jpg", ".jpeg", ".gif", ".webp",''',
     C36, '.png paths are not treated as images'),
    ('org_footnote_ref', ORG,
     r'''if (c == '[' && i + 3 < len && s[i + 1] == 'f' && s[i + 2] == 'n' && s[i + 3] == ':') {''',
     r'''if (c == '[' && i + 3 < len && s[i + 1] == 'f' && s[i + 2] == 'n' && s[i + 3] == ';') {''',
     C36, 'inline [fn:name] reference is not recognized'),
    ('org_sub_sup', ORG,
     r'''                (void)yamd_md_buf_append(out, c == '^' ? "^" : "~", 1);
                yamd_import_text(out, s + i + 2, j - i - 2);
                (void)yamd_md_buf_append(out, c == '^' ? "^" : "~", 1);''',
     r'''                (void)yamd_md_buf_append(out, "^", 1);
                yamd_import_text(out, s + i + 2, j - i - 2);
                (void)yamd_md_buf_append(out, "^", 1);''',
     C36, 'subscript renders as superscript'),
    ('org_meta_skip', ORG,
     r'''if (tl > 2 && org_ci_prefix(t, tl, "#+")) continue;''',
     r'''if (tl > 2 && org_ci_prefix(t, tl, "#-")) continue;''',
     C36, '#+ metadata lines are emitted as paragraphs'),
    ('org_drawer_skip', ORG,
     r'''if (tl >= 1 && t[0] == ':' && (org_ci_prefix(t, tl, ":properties:") ||
                                       org_ci_prefix(t, tl, ":logbook:"))) {''',
     r'''if (tl >= 1 && t[0] == ':' && (org_ci_prefix(t, tl, ":propertiex:") ||
                                       org_ci_prefix(t, tl, ":logbook:"))) {''',
     C36, ':PROPERTIES: drawer contents leak into the output'),
    ('org_begin_block', ORG,
     r'''if (tl > 8 && org_ci_prefix(t, tl, "#+begin_")) {''',
     r'''if (tl > 8 && org_ci_prefix(t, tl, "#+beginx_")) {''',
     C36, '#+BEGIN_ blocks are not recognized'),
    ('org_end_block', ORG,
     r'''if (org_trimmed(s + ls, &a, &b) &&
            org_ci_prefix(s + ls + a, b - a, end_prefix)) {''',
     r'''if (org_trimmed(s + ls, &a, &b) &&
            org_ci_prefix(s + ls + a, b - a - 1, end_prefix)) {''',
     C36, 'block end markers are never matched'),
    ('org_src_block', ORG,
     r'''if (strcmp(name, "src") == 0) {''',
     r'''if (strcmp(name, "srcx") == 0) {''',
     C36, '#+BEGIN_SRC is not emitted as a code block'),
    ('org_quote_prefix', ORG,
     r'''(void)yamd_md_buf_append(&q, "> ", 2);''',
     r'''(void)yamd_md_buf_append(&q, "| ", 2);''',
     C36, 'Org quote block loses its blockquote marker'),
    ('org_task_checked', ORG,
     r'''                    char c = line[k + 1];
                    task = (c == 'X' || c == 'x') ? 1 : 0;''',
     r'''                    char c = line[k + 1];
                    task = (c == 'Y' || c == 'x') ? 1 : 0;''',
     C36, '- [X] is not treated as a checked task'),
    ('org_task_prefix', ORG,
     r'''memcpy(prefix + k, task ? "[x] " : "[ ] ", 4);''',
     r'''memcpy(prefix + k, task ? "[X] " : "[ ] ", 4);''',
     C36, 'checked task marker is uppercase'),
    ('org_list_level', ORG,
     r'''level = depth - 1;''',
     r'''level = depth;''',
     C36, 'top-level list item is indented one level'),
    ('org_ordered_dot', ORG,
     r'''if (d < ll && (line[d] == '.' || line[d] == ')') && d + 1 < ll &&''',
     r'''if (d < ll && (line[d] == ',' || line[d] == ')') && d + 1 < ll &&''',
     C36, 'ordered list dot marker is not recognized'),
    ('org_table_sep', ORG,
     r'''if (c != '|' && c != '-' && c != '+' && c != ':' && c != ' ' && c != '\t') sep = 0;''',
     r'''if (c != '|' && c != '_' && c != '+' && c != ':' && c != ' ' && c != '\t') sep = 0;''',
     C36, 'table separator row is treated as a data row'),
    ('org_table_header_bold', ORG,
     r'''(void)yamd_md_buf_append(&row, " **", 3);''',
     r'''(void)yamd_md_buf_append(&row, " _", 2);''',
     C36, 'table header cells are not bold'),
    ('org_table_ruler', ORG,
     r'''(void)yamd_md_buf_append(out, c == 0 ? "| --- " : "| --- ", 6);''',
     r'''(void)yamd_md_buf_append(out, c == 0 ? "| :-- " : "| --- ", 6);''',
     C36, 'first table column ruler is left aligned only'),
    ('org_hard_break_detect', ORG,
     r'''if (el >= 2 && t[el - 1] == '\\' && t[el - 2] == '\\') {''',
     r'''if (el >= 2 && t[el - 1] == '\\' && t[el - 2] == '/') {''',
     C36, 'trailing double backslash is not a hard break'),
    ('org_hard_break_spaces', ORG,
     r'''(void)yamd_md_buf_append(&para, "  \n", 3);''',
     r'''(void)yamd_md_buf_append(&para, " \n", 2);''',
     C36, 'hard break emits one trailing space only'),
    ('org_footnote_def', ORG,
     r'''if (tl > 5 && t[0] == '[' && t[1] == 'f' && t[2] == 'n' && t[3] == ':' &&
            memchr(t, ']', tl) != NULL) {''',
     r'''if (tl > 5 && t[0] == '[' && t[1] == 'f' && t[2] == 'n' && t[3] == ';' &&
            memchr(t, ']', tl) != NULL) {''',
     C36, 'footnote definition [fn:name] is not recognized'),
    ('org_footnote_colon', ORG,
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "]: ", 3);''',
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "]; ", 3);''',
     C36, 'footnote definition colon is wrong'),
    ('org_link_desc', ORG,
     r'''                    yamd_import_link(out, desc_st ? s + desc_st : s + target_st,
                                     desc_st ? desc_len : target_len, s + target_st, target_len);''',
     r'''                    yamd_import_link(out, desc_st ? s + target_st : s + target_st,
                                     desc_st ? desc_len : target_len, s + target_st, target_len);''',
     C36, 'Org link label ignores the description text'),
    ('org_heading_level', ORG,
     r'''for (k = 0; k < level; k++) (void)yamd_md_buf_append(&buf, "#", 1);''',
     r'''for (k = 0; k < level - 1; k++) (void)yamd_md_buf_append(&buf, "#", 1);''',
     C36, 'heading emits one star short'),

    # ---- MediaWiki ----
    ('mw_comment_strip', MW,
     r'''if (i + 3 < len && strncmp(s + i, "<!--", 4) == 0) {''',
     r'''if (i + 3 < len && strncmp(s + i, "<!x-", 4) == 0) {''',
     C37, 'HTML comments are no longer stripped'),
    ('mw_template_strip', MW,
     r'''if (i + 1 < len && s[i] == '{' && s[i + 1] == '{') {''',
     r'''if (i + 1 < len && s[i] == '{' && s[i + 1] == '[') {''',
     C37, '{{templates}} are no longer stripped'),
    ('mw_quote_five', MW,
     r'''n = run >= 5 ? 5 : (run >= 3 ? 3 : 2);''',
     r'''n = run >= 5 ? 5 : (run >= 3 ? 2 : 2);''',
     C37, "'''bold''' is treated as italic"),
    ('mw_quote_close', MW,
     r'''if (cl >= n) break;''',
     r'''if (cl > n) break;''',
     C37, 'quote run of matching length does not close'),
    ('mw_ext_link_label', MW,
     r'''                    yamd_import_link(out, label_len ? s + label_st : s + cs,
                                     label_len ? label_len : url_len, s + cs, url_len);''',
     r'''                    yamd_import_link(out, label_len == 0 ? s + label_st : s + cs,
                                     label_len ? label_len : url_len, s + cs, url_len);''',
     C37, 'external link ignores its label text'),
    ('mw_wikilink_label', MW,
     r'''        yamd_import_link(out, s + l_st, l_len, s + t_st, t_len);
    }
    *io = end + 2;''',
     r'''        yamd_import_link(out, s + t_st, t_len, s + t_st, t_len);
    }
    *io = end + 2;''',
     C37, 'wiki link label becomes the page target'),
    ('mw_file_image', MW,
     r'''yamd_import_image(out, s + l_st, l_len, s + us, ul);''',
     r'''yamd_import_image(out, s + l_st, l_len, s + t_st, t_len);''',
     C37, 'File: image keeps the namespace in its URL'),
    ('mw_category_skip', MW,
     r'''if (mw_ci_prefix(s + t_st, t_len, "category:") ||''',
     r'''if (mw_ci_prefix(s + t_st, t_len, "categoryx:") ||''',
     C37, 'Category: links are emitted as text'),
    ('mw_u_tag', MW,
     r'''                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "<u>", 3);''',
     r'''                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "<b>", 3);''',
     C37, '<u> tag maps to <b>'),
    ('mw_sub_tag', MW,
     r'''                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "<u>", 3);
                else if (strcmp(name, "sub") == 0)
                    (void)yamd_md_buf_append(out, "~", 1);''',
     r'''                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "<u>", 3);
                else if (strcmp(name, "sub") == 0)
                    (void)yamd_md_buf_append(out, "^", 1);''',
     C37, '<sub> tag maps to superscript'),
    ('mw_math_close', MW,
     r'''                (void)yamd_md_buf_append(out, "$", 1);
                *io = close + 7;''',
     r'''                (void)yamd_md_buf_append(out, "$", 1);
                *io = close + 6;''',
     C37, 'math tag leaves the closing > in the text'),
    ('mw_code_tag', MW,
     r'''if (strcmp(name, "code") == 0 || strcmp(name, "tt") == 0) {''',
     r'''if (strcmp(name, "codex") == 0 || strcmp(name, "tt") == 0) {''',
     C37, '<code> tag is not converted to an inline code span'),
    ('mw_ref_reuse', MW,
     r'''            if (strlen(ctx->refs[i].name) == name_len &&
                memcmp(ctx->refs[i].name, name, name_len) == 0) {''',
     r'''            if (strlen(ctx->refs[i].name) == name_len &&
                memcmp(ctx->refs[i].name, name, name_len) != 0) {''',
     C37, 'named <ref> reuse creates a new footnote'),
    ('mw_ref_head', MW,
     r'''snprintf(head, sizeof head, "[^%d]: ", n);''',
     r'''snprintf(head, sizeof head, "^%d: ", n);''',
     C37, 'footnote definition loses its brackets'),
    ('mw_align_center', MW,
     r'''                align = '^';''',
     r'''                align = '>';''',
     C37, 'center-aligned cell is marked right-aligned'),
    ('mw_cell_attrs', MW,
     r'''            while (j < len && (s[j] == ' ' || s[j] == '\t')) j++;
            s += j;
            len -= j;''',
     r'''            while (j < len && (s[j] == ' ' || s[j] == '\t')) j++;
            s += 0;
            len -= j;''',
     C37, 'cell attributes are left in the cell text'),
    ('mw_cell_header', MW,
     r'''int header = tline[0] == '!';''',
     r'''int header = tline[0] == '?';''',
     C37, 'header cells are not marked as headers'),
    ('mw_table_row_break', MW,
     r'''        if (tl >= 2 && tline[0] == '|' && tline[1] == '-') {
            new_row = 1;
            continue;
        }''',
     r'''        if (tl >= 2 && tline[0] == '|' && tline[1] == '-') {
            new_row = 0;
            continue;
        }''',
     C37, 'table row separator does not start a new row'),
    ('mw_table_end', MW,
     r'''if (tl >= 2 && tline[0] == '|' && tline[1] == '}') break;''',
     r'''if (tl >= 2 && tline[0] == '|' && tline[1] == ']') break;''',
     C37, 'table end marker is not recognized'),
    ('mw_table_header_bold', MW,
     r'''                if (cell->header)
                    (void)yamd_md_buf_append(out, "**", 2);
                (void)yamd_md_buf_append(out, cell->text.data ? cell->text.data : "",''',
     r'''                if (!cell->header)
                    (void)yamd_md_buf_append(out, "**", 2);
                (void)yamd_md_buf_append(out, cell->text.data ? cell->text.data : "",''',
     C37, 'table header bold flag is inverted'),
    ('mw_table_center_emit', MW,
     r'''if (align == '^') (void)yamd_md_buf_puts(out, "| :---: ");''',
     r'''if (align == '^') (void)yamd_md_buf_puts(out, "| --- ");''',
     C37, 'center alignment is not emitted in the table ruler'),
    ('mw_pre_leading_space', MW,
     r'''(void)yamd_md_buf_append(&pre, text + l2s + 1, l2l - 1);''',
     r'''(void)yamd_md_buf_append(&pre, text + l2s, l2l);''',
     C37, 'preformatted block keeps its leading space'),
    ('mw_list_level', MW,
     r'''int level = (int)p - 1;''',
     r'''int level = (int)p;''',
     C37, 'top-level wiki list item is indented'),
    ('mw_list_ordered', MW,
     r'''int ordered = t[p - 1] == '#';''',
     r'''int ordered = t[p - 1] == '!';''',
     C37, '# ordered list is emitted as bullets'),
    ('mw_toc', MW,
     r'''            if (mw_ci_prefix(t, tl, "__toc__")) {
                if (para.len > 0) {''',
     r'''            if (mw_ci_prefix(t, tl, "__tocx__")) {
                if (para.len > 0) {''',
     C37, '__TOC__ magic word is not recognized'),
    ('mw_pre_block', MW,
     r'''    if (mw_ci_prefix(line + a, tl, "<pre") || mw_ci_prefix(line + a, tl, "<blockquote") ||''',
     r'''    if (mw_ci_prefix(line + a, tl, "<prex") || mw_ci_prefix(line + a, tl, "<blockquote") ||''',
     C37, '<pre> block is not handled as a code block'),
    ('mw_blockquote_prefix', MW,
     r'''(void)yamd_md_buf_append(&q, "> ", 2);''',
     r'''(void)yamd_md_buf_append(&q, "| ", 2);''',
     C37, 'blockquote lines lose their marker'),
    ('mw_heading_hashes', MW,
     r'''for (q = 0; q < eq; q++) (void)yamd_md_buf_append(&buf, "#", 1);''',
     r'''for (q = 0; q < eq - 1; q++) (void)yamd_md_buf_append(&buf, "#", 1);''',
     C37, 'heading emits one equals sign short'),

    # ---- DokuWiki ----
    ('dk_heading_level', DK,
     r'''int level = (int)(7 - lead);''',
     r'''int level = (int)(6 - lead);''',
     C38, '====== heading becomes level zero'),
    ('dk_heading_match', DK,
     r'''if (lead >= 1 && lead <= 6 && lead == trail && tl > lead + trail) {''',
     r'''if (lead >= 1 && lead <= 6 && lead == trail + 1 && tl > lead + trail) {''',
     C38, 'matching heading equals runs are rejected'),
    ('dk_inline_italic', DK,
     r'''                if (d == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (d == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (d == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);''',
     r'''                if (d == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (d == '/') (void)yamd_md_buf_append(out, "/", 1);
                else if (d == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);''',
     C38, '//italic// is not translated to Markdown emphasis'),
    ('dk_underline_close', DK,
     r'''else if (d == '_') (void)yamd_md_buf_append(out, "</u>", 4);''',
     r'''else if (d == '_') (void)yamd_md_buf_append(out, "</b>", 4);''',
     C38, '__under__ closes with the wrong tag'),
    ('dk_mono', DK,
     r'''if (c == '\'' && i + 1 < len && s[i + 1] == '\'') {''',
     r'''if (c == '\'' && i + 1 < len && s[i + 1] == '"') {''',
     C38, "''mono'' is not recognized as code"),
    ('dk_sub', DK,
     r'''if (c == ',' && i + 1 < len && s[i + 1] == ',') {''',
     r'''if (c == ',' && i + 1 < len && s[i + 1] == '.') {''',
     C38, ',,sub,, is not recognized as subscript'),
    ('dk_sup', DK,
     r'''                (void)yamd_md_buf_append(out, "^", 1);
                yamd_import_text(out, s + i + 1, j - i - 1);
                (void)yamd_md_buf_append(out, "^", 1);''',
     r'''                (void)yamd_md_buf_append(out, "*", 1);
                yamd_import_text(out, s + i + 1, j - i - 1);
                (void)yamd_md_buf_append(out, "*", 1);''',
     C38, '^sup^ is emitted as emphasis'),
    ('dk_footnote_inline', DK,
     r'''if (c == '(' && i + 1 < len && s[i + 1] == '(') {''',
     r'''if (c == '(' && i + 1 < len && s[i + 1] == '{') {''',
     C38, '((footnote)) is not recognized'),
    ('dk_footnote_mark', DK,
     r'''snprintf(mark, sizeof mark, "[^%d]", n);''',
     r'''snprintf(mark, sizeof mark, "^%d", n);''',
     C38, 'inline footnote marker loses its brackets'),
    ('dk_footnote_def', DK,
     r'''snprintf(mark, sizeof mark, "[^%d]: ", n);''',
     r'''snprintf(mark, sizeof mark, "[^%d] ", n);''',
     C38, 'footnote definition loses its colon'),
    ('dk_wikilink_label', DK,
     r'''yamd_import_link(out, ll ? s + ls : s + ts, ll ? ll : tl, s + ts, tl);''',
     r'''yamd_import_link(out, s + ts, tl, s + ts, tl);''',
     C38, 'wiki link label becomes the URL'),
    ('dk_image_alt', DK,
     r'''yamd_import_image(out, ll ? s + ls : NULL, ll, s + ts, tl);''',
     r'''yamd_import_image(out, NULL, 0, s + ts, tl);''',
     C38, '{{image|alt}} loses its alt text'),
    ('dk_nowiki_len', DK,
     r'''                    if (j + 9 <= len) {
                        yamd_import_text(out, s + gt + 1, j - gt - 1);''',
     r'''                    if (j + 9 <= len) {
                        yamd_import_text(out, s + gt + 1, j - gt - 2);''',
     C38, 'nowiki content loses its last character'),
    ('dk_del_tag', DK,
     r'''                        if (strcmp(name, "del") == 0 || strcmp(name, "s") == 0)
                            (void)yamd_md_buf_append(out, "~~", 2);
                        else if (strcmp(name, "u") == 0)
                            (void)yamd_md_buf_append(out, "<u>", 3);''',
     r'''                        if (strcmp(name, "del") == 0 || strcmp(name, "s") == 0)
                            (void)yamd_md_buf_append(out, "%%", 2);
                        else if (strcmp(name, "u") == 0)
                            (void)yamd_md_buf_append(out, "<u>", 3);''',
     C38, '<del> tag is mapped to percent signs'),
    ('dk_code_tag', DK,
     r'''const char *ctag = strcmp(name, "code") == 0 ? "</code>" : "</tt>";''',
     r'''const char *ctag = strcmp(name, "code") == 0 ? "</codx>" : "</tt>";''',
     C38, '<code> inline closing tag is not found'),
    ('dk_html_skip', DK,
     r'''if (dk_ci_prefix(t, tl, "<html") || dk_ci_prefix(t, tl, "<php")) {''',
     r'''if (dk_ci_prefix(t, tl, "<htmlx") || dk_ci_prefix(t, tl, "<php")) {''',
     C38, '<html> raw block is emitted instead of skipped'),
    ('dk_code_lang_start', DK,
     r'''size_t la = 5;''',
     r'''size_t la = 4;''',
     C38, '<code lang> language extraction starts too early'),
    ('dk_code_close_scan', DK,
     r'''if (dk_ci_prefix(text + l2s + l2a, l2t, is_file ? "</file>" : "</code>")) {''',
     r'''if (dk_ci_prefix(text + l2s + l2a, l2t, is_file ? "</file>" : "</codx>")) {''',
     C38, 'code block closing tag is not recognized'),
    ('dk_code_body_len', DK,
     r'''(void)yamd_md_buf_append(&body, text + l2s, l2l);''',
     r'''(void)yamd_md_buf_append(&body, text + l2s, l2l - 1);''',
     C38, 'code block body loses the last character of each line'),
    ('dk_table_rows', DK,
     r'''if (l2t == 0 || (text[l2s + l2a] != '|' && text[l2s + l2a] != '^')) break;''',
     r'''if (l2t == 0 || (text[l2s + l2a] != '|' && text[l2s + l2a] != '[')) break;''',
     C38, 'caret table rows are not collected'),
    ('dk_table_split', DK,
     r'''while (p < len && line[p] != '|' && line[p] != '^') p++;''',
     r'''while (p < len && line[p] != '|' && line[p] != '|') p++;''',
     C38, 'table cells split on caret are not separated'),
    ('dk_table_ruler', DK,
     r'''for (i = 0; i < maxc; i++) (void)yamd_md_buf_append(&buf, "| --- ", 6);''',
     r'''for (i = 0; i < maxc; i++) (void)yamd_md_buf_append(&buf, "| :-- ", 6);''',
     C38, 'table ruler has a non-standard dash pattern'),
    ('dk_table_header_bold', DK,
     r'''                        if (i < cc) {
                            if (r == 0) (void)yamd_md_buf_append(&buf, "**", 2);
                            (void)yamd_md_buf_append(&buf, cells[i].data ? cells[i].data : "",''',
     r'''                        if (i < cc) {
                            if (r == 1) (void)yamd_md_buf_append(&buf, "**", 2);
                            (void)yamd_md_buf_append(&buf, cells[i].data ? cells[i].data : "",''',
     C38, 'table header row is no longer bold'),
    ('dk_quote_prefix', DK,
     r'''(void)yamd_md_buf_append(&q, "> ", 2);''',
     r'''(void)yamd_md_buf_append(&q, "| ", 2);''',
     C38, 'DokuWiki blockquote loses its marker'),
    ('dk_list_ordered', DK,
     r'''int ordered = line[p] == '-';''',
     r'''int ordered = line[p] == '!';''',
     C38, 'dash list is not ordered'),
    ('dk_list_indent', DK,
     r'''for (k = 0; k < (size_t)level * 2; k++) (void)yamd_md_buf_append(&buf, " ", 1);''',
     r'''for (k = 0; k < (size_t)level; k++) (void)yamd_md_buf_append(&buf, " ", 1);''',
     C38, 'nested list indentation is one space per level'),
    ('dk_br', DK,
     r'''                if (!closing && strcmp(name, "br") == 0) {
                    (void)yamd_md_buf_append(out, "  \n", 3);''',
     r'''                if (!closing && strcmp(name, "br") == 0) {
                    (void)yamd_md_buf_append(out, "\n", 1);''',
     C38, '<br> line break has no trailing spaces'),

    # ---- Textile ----
    ('tx_heading_range', TX,
     r'''if (tl >= 2 && t[0] == 'h' && t[1] >= '1' && t[1] <= '6') {''',
     r'''if (tl >= 2 && t[0] == 'h' && t[1] >= '1' && t[1] <= '1') {''',
     C39, 'h2 heading signature is not recognized'),
    ('tx_block_attrs', TX,
     r'''while (p < tl && (t[p] == '(' || t[p] == '{' || t[p] == '[')) {''',
     r'''while (p < tl && (t[p] == '<' || t[p] == '{' || t[p] == '[')) {''',
     C39, '(class) block attribute is not skipped'),
    ('tx_block_dot', TX,
     r'''if (p >= tl || t[p] != '.') return 0;''',
     r'''if (p >= tl || t[p] != ',') return 0;''',
     C39, 'block signature dot is not recognized'),
    ('tx_heading_level', TX,
     r'''*level = t[1] - '0';''',
     r'''*level = t[1] - '1';''',
     C39, 'heading level is one less than requested'),
    ('tx_notextile_escape', TX,
     r'''yamd_import_text(&buf, body.data ? body.data : "", body.len);''',
     r'''yamd_import_plain(&buf, body.data ? body.data : "", body.len);''',
     C39, 'notextile block content is not escaped'),
    ('tx_cite', TX,
     r'''(void)yamd_md_buf_append(out, "<cite>", 6);''',
     r'''(void)yamd_md_buf_append(out, "<code>", 6);''',
     C39, '??citation?? uses the wrong tag'),
    ('tx_tie_under', TX,
     r'''                if (c == '-') (void)yamd_md_buf_append(out, "~~", 2);
                else if (c == '+') (void)yamd_md_buf_append(out, "<u>", 3);''',
     r'''                if (c == '-') (void)yamd_md_buf_append(out, "~~", 2);
                else if (c == '+') (void)yamd_md_buf_append(out, "<i>", 3);''',
     C39, '+under+ maps to <i>'),
    ('tx_code_at', TX,
     r'''if (c == '@') {''',
     r'''if (c == '#') {''',
     C39, '@code@ is not recognized'),
    ('tx_quoted_link', TX,
     r'''if (j < len && j + 1 < len && s[j + 1] == ':') {''',
     r'''if (j < len && j + 1 < len && s[j + 1] == ';') {''',
     C39, '"label":url link is not recognized'),
    ('tx_link_comma', TX,
     r'''                while (ue < len && !isspace((unsigned char)s[ue]) && s[ue] != ')' &&
                       s[ue] != ']' && s[ue] != ',')''',
     r'''                while (ue < len && !isspace((unsigned char)s[ue]) && s[ue] != ')' &&
                       s[ue] != ']' && s[ue] != ';')''',
     C39, 'URL scan swallows the following comma'),
    ('tx_image_alt', TX,
     r'''alt_l = ae - alt_s;''',
     r'''alt_l = 0;''',
     C39, '!image(alt)! loses its alt text'),
    ('tx_footnote_ref', TX,
     r'''if (k == j && kn > 0) {''',
     r'''if (k == j && kn > 1) {''',
     C39, 'single-digit footnote reference [1] is not recognized'),
    ('tx_footnote_def_mark', TX,
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "[^", 2);''',
     r'''(void)yamd_md_buf_append(&ctx.footnotes, "^", 1);''',
     C39, 'footnote definition mark loses its brackets'),
    ('tx_bq_prefix', TX,
     r'''                        yamd_md_buf_init(&q);
                        (void)yamd_md_buf_append(&q, "> ", 2);
                        (void)yamd_md_buf_append(&q, block.data ? block.data : "", block.len);''',
     r'''                        yamd_md_buf_init(&q);
                        (void)yamd_md_buf_append(&q, "| ", 2);
                        (void)yamd_md_buf_append(&q, block.data ? block.data : "", block.len);''',
     C39, 'bq. block loses its blockquote marker'),
    ('tx_bc_block', TX,
     r'''yamd_import_code_block(&buf, "", 0, body.data ? body.data : "", body.len);''',
     r'''yamd_import_code_block(&buf, "", 0, body.data ? body.data : "", 0);''',
     C39, 'bc. block content is dropped'),
    ('tx_bc_body', TX,
     r'''(void)yamd_md_buf_append(&body, text + l2s, l2l);''',
     r'''(void)yamd_md_buf_append(&body, text + l2s, l2l - 1);''',
     C39, 'bc. block body loses a character per line'),
    ('tx_bq_sig', TX,
     r'''} else if (tl >= 2 && t[0] == 'b' && t[1] == 'q') {''',
     r'''} else if (tl >= 2 && t[0] == 'b' && t[1] == 'x') {''',
     C39, 'bq. block signature is not recognized'),
    ('tx_bc_sig', TX,
     r'''(t[0] == 'b' && t[1] == 'c') ||''',
     r'''(t[0] == 'b' && t[1] == 'x') ||''',
     C39, 'bc. block signature is not recognized'),
    ('tx_list_ordered', TX,
     r'''int ordered = first == '#';''',
     r'''int ordered = first == '*';''',
     C39, 'ordered/unordered list markers are swapped'),
    ('tx_list_indent', TX,
     r'''for (k = 0; k < (size_t)level * 2; k++) (void)yamd_md_buf_append(&buf, " ", 1);''',
     r'''for (k = 0; k < (size_t)level; k++) (void)yamd_md_buf_append(&buf, " ", 1);''',
     C39, 'nested Textile list indentation is halved'),
    ('tx_table_header_strip', TX,
     r'''if (cl >= 2 && cell[0] == '_' && cell[1] == '.') {''',
     r'''if (cl >= 2 && cell[0] == '_' && cell[1] == ',') {''',
     C39, '|_. header marker is not stripped'),
    ('tx_table_ruler', TX,
     r'''for (c = 0; c < maxc; c++) (void)yamd_md_buf_append(&buf, "| --- ", 6);''',
     r'''for (c = 0; c < maxc; c++) (void)yamd_md_buf_append(&buf, "| :-- ", 6);''',
     C39, 'Textile table ruler has a non-standard dash pattern'),
    ('tx_rule_len', TX,
     r'''if (tl >= 3 && (t[0] == '-' || t[0] == '*')) {''',
     r'''if (tl >= 5 && (t[0] == '-' || t[0] == '*')) {''',
     C39, 'four-dash horizontal rule is not recognized'),
    ('tx_list_else', TX,
     r'''if (ordered) (void)yamd_md_buf_append(&buf, "1. ", 3);
                else (void)yamd_md_buf_append(&buf, "- ", 2);''',
     r'''if (ordered) (void)yamd_md_buf_append(&buf, "1. ", 3);
                else (void)yamd_md_buf_append(&buf, "* ", 2);''',
     C39, 'bullet list marker is an asterisk'),
    ('tx_inline_emphasis', TX,
     r'''                (void)yamd_md_buf_append(out, c == '*' ? "**" : "*", c == '*' ? 2 : 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_append(out, c == '*' ? "**" : "*", c == '*' ? 2 : 1);''',
     r'''                (void)yamd_md_buf_append(out, c == '*' ? "*" : "**", c == '*' ? 1 : 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_append(out, c == '*' ? "*" : "**", c == '*' ? 1 : 2);''',
     C39, 'bold and italic output markers are swapped'),
    ('tx_block_space', TX,
     r'''    if (p < tl && (t[p] == ' ' || t[p] == '\t')) {
        while (p < tl && (t[p] == ' ' || t[p] == '\t')) p++;
    } else if (p < tl) {''',
     r'''    if (p < tl && (t[p] == ' ' || t[p] == '\t')) {
    } else if (p < tl) {''',
     C39, 'block content keeps the separator space'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
