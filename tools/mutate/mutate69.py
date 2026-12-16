"""Mutations for M6 code highlighting (TC-CODE-001..005): lexical classes and
scanner state, the data-driven language registry and user grammars, the
incremental session's stopping rule, the layout's syntax runs and the theme's
code tokens."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

SYNTAX = "src/core/syntax.c"
LAYOUT = "src/core/layout.c"
THEME = "src/core/theme.c"
FILES = [SYNTAX, LAYOUT, THEME]

MUTATIONS = [
    (
        "keyword_not_colored",
        SYNTAX,
        "                else if (def->keywords &&\n"
        "                         syn_list_has(def->keywords, strlen(def->keywords), word, wlen, ci))\n"
        "                    kind = YAMD_SYNTAX_KEYWORD;\n",
        "                else if (def->keywords &&\n"
        "                         syn_list_has(def->keywords, strlen(def->keywords), word, wlen, ci))\n"
        "                    kind = YAMD_SYNTAX_TEXT;\n",
        "TC-CODE-001",
        "keywords are emitted as plain text",
    ),
    (
        "literal_not_colored",
        SYNTAX,
        "                    kind = YAMD_SYNTAX_LITERAL;\n",
        "                    kind = YAMD_SYNTAX_TEXT;\n",
        "TC-CODE-001",
        "literals (true/false/null) are emitted as plain text",
    ),
    (
        "type_not_colored",
        SYNTAX,
        "                else if (def->types && syn_list_has(def->types, strlen(def->types), word, wlen, ci))\n"
        "                    kind = YAMD_SYNTAX_TYPE;\n",
        "                else if (def->types && syn_list_has(def->types, strlen(def->types), word, wlen, ci))\n"
        "                    kind = YAMD_SYNTAX_TEXT;\n",
        "TC-CODE-001",
        "type names are emitted as plain text",
    ),
    (
        "line_comment_plain",
        SYNTAX,
        "                if (syn_push(out, i, len - i, YAMD_SYNTAX_COMMENT) != 0) return -1;\n",
        "                if (syn_push(out, i, len - i, YAMD_SYNTAX_TEXT) != 0) return -1;\n",
        "TC-CODE-001",
        "line comments are emitted as plain text",
    ),
    (
        "block_comment_left_open",
        SYNTAX,
        "                if (!closed) st.block_comment = 1;\n",
        "                st.block_comment = 1;\n",
        "TC-CODE-001",
        "a block comment closed on its line still swallows the next line",
    ),
    (
        "string_drops_closing_quote",
        SYNTAX,
        "            char q = line[i];\n"
        "            int multi = (q == '`' && (def->flags & SYN_F_BACKTICK));\n"
        "            size_t j = i + 1;\n"
        "            int closed = 0;\n"
        "            while (j < len) {\n"
        "                if (line[j] == '\\\\' && j + 1 < len) {\n"
        "                    j += 2;\n"
        "                    continue;\n"
        "                }\n"
        "                if (line[j] == q) {\n"
        "                    j++;\n"
        "                    closed = 1;\n"
        "                    break;\n"
        "                }\n"
        "                j++;\n"
        "            }\n"
        "            if (!closed) j = len;\n"
        "            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;\n",
        "            char q = line[i];\n"
        "            int multi = (q == '`' && (def->flags & SYN_F_BACKTICK));\n"
        "            size_t j = i + 1;\n"
        "            int closed = 0;\n"
        "            while (j < len) {\n"
        "                if (line[j] == '\\\\' && j + 1 < len) {\n"
        "                    j += 2;\n"
        "                    continue;\n"
        "                }\n"
        "                if (line[j] == q) {\n"
        "                    closed = 1;\n"
        "                    break;\n"
        "                }\n"
        "                j++;\n"
        "            }\n"
        "            if (!closed) j = len;\n"
        "            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;\n",
        "TC-CODE-001",
        "a string token stops before its closing quote",
    ),
    (
        "number_suffix_dropped",
        SYNTAX,
        "    while (i < len && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') ||\n"
        "                       s[i] == '_'))\n"
        "        i++;\n"
        "    return i - at;\n",
        "    while (i < len && ((s[i] >= 'A' && s[i] <= 'Z') || s[i] == '_')) i++;\n"
        "    return i - at;\n",
        "TC-CODE-001",
        "a number's lowercase suffix (10px) is left outside the number token",
    ),
    (
        "backtick_string_plain",
        SYNTAX,
        "        if (line[i] == '\"' || line[i] == '\\'' ||\n"
        "            ((def->flags & SYN_F_BACKTICK) && line[i] == '`')) {\n",
        "        if (line[i] == '\"' || line[i] == '\\'') {\n",
        "TC-CODE-001",
        "JavaScript template strings are not scanned as strings",
    ),
    (
        "triple_state_dropped",
        SYNTAX,
        "            if (!closed) st.triple = which;\n",
        "            if (!closed) st.triple = which >> 1;\n",
        "TC-CODE-001",
        "an open triple-quoted string does not carry to the next line",
    ),
    (
        "case_insensitive_off",
        SYNTAX,
        "                int ci = (def->flags & SYN_F_CI) != 0;\n",
        "                int ci = 0;\n",
        "TC-CODE-001",
        "SQL keywords are matched case-sensitively",
    ),
    (
        "php_flag_removed",
        SYNTAX,
        "    B(\"php\", \"php5 php7 php8\", KW_PHP, KW_PHP_LIT, TY_PHP, \"// #\", \"/*\", \"*/\", SYN_F_PHP, 0),\n",
        "    B(\"php\", \"php5 php7 php8\", KW_PHP, KW_PHP_LIT, TY_PHP, \"// #\", \"/*\", \"*/\", 0, 0),\n",
        "TC-CODE-001",
        "PHP's <?php and ?> markers are not highlighted as PHP tags",
    ),
    (
        "markdown_heading_off",
        SYNTAX,
        "    if (line_start && a < len && s[a] == '#') {\n",
        "    if (line_start && a < len && s[a] == '@') {\n",
        "TC-CODE-001",
        "Markdown headings are not highlighted",
    ),
    (
        "markup_tag_kind_type",
        SYNTAX,
        "                if (syn_push(out, name_start, j - name_start, YAMD_SYNTAX_KEYWORD) != 0) return -1;\n",
        "                if (syn_push(out, name_start, j - name_start, YAMD_SYNTAX_TYPE) != 0) return -1;\n",
        "TC-CODE-001",
        "HTML/XML tag names are emitted as type tokens",
    ),
    (
        "markup_attr_kind_keyword",
        SYNTAX,
        "                if (syn_push(out, i, j - i, YAMD_SYNTAX_TYPE) != 0) return -1;\n",
        "                if (syn_push(out, i, j - i, YAMD_SYNTAX_KEYWORD) != 0) return -1;\n",
        "TC-CODE-001",
        "HTML attributes are emitted as keywords",
    ),
    (
        "prop_colon_off",
        SYNTAX,
        "                    if (k < len && line[k] == ':' && !(k + 1 < len && line[k + 1] == ':'))\n",
        "                    if (k < len && line[k] == ';' && !(k + 1 < len && line[k + 1] == ':'))\n",
        "TC-CODE-001",
        "CSS properties and YAML/TOML keys before ':' are not type tokens",
    ),
    (
        "lookup_lang_prefix_broken",
        SYNTAX,
        "    if (end > 5 && syn_ci_equal(name, 5, \"lang-\", 5)) {\n",
        "    if (end > 100 && syn_ci_equal(name, 5, \"lang-\", 5)) {\n",
        "TC-CODE-003",
        "the lang- prefix is not stripped from language names",
    ),
    (
        "lookup_case_sensitive",
        SYNTAX,
        "    for (i = 0; i < alen; i++)\n"
        "        if (syn_ascii_lower((unsigned char)a[i]) != syn_ascii_lower((unsigned char)b[i])) return 0;\n",
        "    for (i = 0; i < alen; i++)\n"
        "        if (a[i] != b[i]) return 0;\n",
        "TC-CODE-003",
        "language names and aliases are compared case-sensitively",
    ),
    (
        "extends_not_inherited",
        SYNTAX,
        "        if (base) syn_copy_from(def, base);\n",
        "        if (base) (void)base;\n",
        "TC-CODE-002",
        "a grammar's extends base contributes none of its rules",
    ),
    (
        "clear_user_retains",
        SYNTAX,
        "void yamd_syntax_clear_user(void) {\n",
        "void yamd_syntax_clear_user(void) {\n"
        "    if (g_user_head) return;\n",
        "TC-CODE-002",
        "clearing user definitions leaves the old custom language registered",
    ),
    (
        "session_state_not_inherited",
        SYNTAX,
        "        state = s->end_state[start - 1];\n",
        "        yamd_syntax_state_init(&state);\n",
        "TC-CODE-004",
        "an incremental update starts with a fresh state instead of the previous line's",
    ),
    (
        "session_state_equal_always",
        SYNTAX,
        "static int syn_state_equal(const yamd_syntax_state *a, const yamd_syntax_state *b) {\n"
        "    return a->block_comment == b->block_comment && a->triple == b->triple &&\n"
        "           a->quote == b->quote && a->in_tag == b->in_tag && a->tag_name == b->tag_name &&\n"
        "           a->depth == b->depth;\n"
        "}\n",
        "static int syn_state_equal(const yamd_syntax_state *a, const yamd_syntax_state *b) {\n"
        "    (void)a;\n"
        "    (void)b;\n"
        "    return 1;\n"
        "}\n",
        "TC-CODE-004",
        "incremental scanning stops after every line regardless of state",
    ),
    (
        "session_never_stops",
        SYNTAX,
        "        if (had_old && old_complete && count == old_lines && i >= changed_line &&\n"
        "            syn_state_equal(&state, &old_end)) {\n"
        "            stopped = 1;\n"
        "            break;\n"
        "        }\n",
        "        if (had_old && old_complete && count == old_lines && i > count &&\n"
        "            syn_state_equal(&state, &old_end)) {\n"
        "            stopped = 1;\n"
        "            break;\n"
        "        }\n",
        "TC-CODE-004",
        "an incremental update re-scans all following lines even when the state matches",
    ),
    (
        "session_shift_stops_early",
        SYNTAX,
        "        if (had_old && old_complete && count == old_lines && i >= changed_line &&\n"
        "            syn_state_equal(&state, &old_end)) {\n"
        "            stopped = 1;\n"
        "            break;\n"
        "        }\n",
        "        if (had_old && old_complete && i >= changed_line &&\n"
        "            syn_state_equal(&state, &old_end)) {\n"
        "            stopped = 1;\n"
        "            break;\n"
        "        }\n",
        "TC-CODE-004",
        "inserting a line stops early and leaves shifted lines with stale tokens",
    ),
    (
        "layout_highlight_flag_inverted",
        LAYOUT,
        "    if (ctx->options->highlight_code && node->info && node->info_len) {\n",
        "    if (!ctx->options->highlight_code && node->info && node->info_len) {\n",
        "TC-CODE-001",
        "turning highlighting on lays the block out plain and vice versa",
    ),
    (
        "layout_run_syntax_cleared",
        LAYOUT,
        "                run->syntax = sp->kind;\n",
        "                run->syntax = YAMD_SYNTAX_TEXT;\n",
        "TC-CODE-001",
        "highlight runs do not carry their lexical class to the theme",
    ),
    (
        "layout_run_positions_not_advanced",
        LAYOUT,
        "                yamd_box_append(line, run);\n"
        "                x += w;\n",
        "                yamd_box_append(line, run);\n"
        "                x += 0.0;\n",
        "TC-CODE-001",
        "highlight runs all start at the code column instead of tiling the line",
    ),
    (
        "theme_keyword_as_code_text",
        THEME,
        "        case YAMD_SYNTAX_KEYWORD: return theme->token[YAMD_THEME_CODE_KEYWORD];\n",
        "        case YAMD_SYNTAX_KEYWORD: return theme->token[YAMD_THEME_CODE_TEXT];\n",
        "TC-CODE-001",
        "a keyword run resolves to the plain code ink",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
