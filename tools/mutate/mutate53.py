"""Mutations for the sidebar panel content (TC-FILE-012 / 012b / 013 / 017).

Each mutation breaks one property the cases pin down: workspace scanning order
and filters, expansion retention, the two-second refresh, outline extraction /
cache invalidation / source-mode sync / jump scrolling, and search options,
result cap and result jump.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

WS = "src/service/workspace.c"
SEARCH = "src/service/search.c"
SHELL = "src/shell/shell.c"
APP = "src/shell/app.c"
FILES = [WS, SEARCH, SHELL, APP]

MUTATIONS = [
    (
        "natural_order_wrong",
        WS,
        "            if (na != nb) return na < nb ? -1 : 1;\n",
        "            if (na != nb) return na < nb ? 1 : -1;\n",
        "TC-FILE-012",
        "natural order compares digit runs in the wrong direction",
    ),
    (
        "modified_order_reversed",
        WS,
        "        r = a->modified == b->modified ? 0 : (a->modified > b->modified ? -1 : 1);\n",
        "        r = a->modified == b->modified ? 0 : (a->modified > b->modified ? 1 : -1);\n",
        "TC-FILE-012",
        "modified-time order is oldest first instead of newest first",
    ),
    (
        "filter_ignored",
        WS,
        "    if (ws->filter[0] && !glob_match_ci(ws->filter, raw->name)) return 0;\n",
        "",
        "TC-FILE-012",
        "the wildcard filter is ignored",
    ),
    (
        "hidden_shown_dropped",
        WS,
        "    if (raw->hidden && !ws->show_hidden) return 0;\n",
        "    if (raw->hidden && ws->show_hidden) return 0;\n",
        "TC-FILE-012",
        "Show hidden hides hidden files instead of showing them",
    ),
    (
        "non_markdown_always_shown",
        WS,
        "    if (!ws->show_non_markdown && !yamd_workspace_is_markdown_name(raw->name)) return 0;\n",
        "    if (!ws->show_non_markdown && !yamd_workspace_is_markdown_name(raw->name) && 0) return 0;\n",
        "TC-FILE-012",
        "non-Markdown files are shown without All files",
    ),
    (
        "empty_folders_kept",
        WS,
        "            if (ws->count == before) {\n",
        "            if (ws->count == before && 0) {\n",
        "TC-FILE-012",
        "folders with no visible file stay in the tree",
    ),
    (
        "expanded_not_loaded",
        WS,
        "    e->expanded = is_dir ? yamd_workspace_is_expanded(ws, rel) : 0;\n",
        "    e->expanded = 0;\n",
        "TC-FILE-012",
        "a rescan forgets that a folder is expanded",
    ),
    (
        "root_from_bare_name",
        WS,
        "        snprintf(out, cap, \".\");\n        return 1;\n",
        "        snprintf(out, cap, \"/\");\n        return 1;\n",
        "TC-FILE-012",
        "a bare file name resolves to the root instead of the current folder",
    ),
    (
        "walk_includes_hidden",
        WS,
        "        if (raw->hidden) continue;\n",
        "",
        "TC-FILE-012",
        "the Markdown walk includes hidden files and folders",
    ),
    (
        "tree_click_dropped",
        SHELL,
        "    if (cui_tree_clicked(ctx) && !entry->is_dir) {\n",
        "    if (cui_tree_clicked(ctx) && !entry->is_dir && 0) {\n",
        "TC-FILE-012",
        "clicking a file in the tree does not open it",
    ),
    (
        "folder_expand_unsaved",
        SHELL,
        "        entry->expanded = open ? 1 : 0;\n",
        "        entry->expanded = 0;\n",
        "TC-FILE-012",
        "clicking a folder does not keep the folder expanded",
    ),
    (
        "sort_select_unwired",
        SHELL,
        "        yamd_workspace_set_sort(ws, (yamd_ws_sort)sort_idx);\n",
        "        (void)sort_idx;\n",
        "TC-FILE-012",
        "the Sort select changes nothing in the workspace",
    ),
    (
        "filter_not_refreshed",
        SHELL,
        "    if (ev & CUI_CHANGED) (void)yamd_workspace_refresh(ws);\n",
        "    if (ev & CUI_CHANGED) { }\n",
        "TC-FILE-012",
        "typing a filter does not rebuild the file panel",
    ),
    (
        "hidden_checkbox_unwired",
        SHELL,
        "        yamd_workspace_set_show_hidden(ws, v ? 1 : 0);\n",
        "        yamd_workspace_set_show_hidden(ws, 0);\n",
        "TC-FILE-012",
        "the Hidden checkbox does not turn hidden files on",
    ),
    (
        "tick_refresh_missing",
        APP,
        "    if (now >= app->workspace_check_at) {\n"
        "        app->workspace_check_at = now + 2.0;\n"
        "        (void)yamd_workspace_refresh(&app->workspace);\n"
        "    }\n",
        "    if (now >= app->workspace_check_at) {\n"
        "        app->workspace_check_at = now + 2.0;\n"
        "    }\n",
        "TC-FILE-012b",
        "the two-second file-tree refresh never rescans",
    ),
    (
        "refresh_every_frame",
        APP,
        "    if (now >= app->workspace_check_at) {\n",
        "    if (now >= 0.0) {\n",
        "TC-FILE-012b",
        "the file tree rescans on every frame instead of every two seconds",
    ),
    (
        "outline_skips_headings",
        SHELL,
        "    if (node->type == YAMD_MD_HEADING) {\n",
        "    if (node->type == 999) {\n",
        "TC-FILE-013",
        "headings are never collected for the outline",
    ),
    (
        "outline_level_flat",
        SHELL,
        "        outline_cache_add(c, node->level, off, title);\n",
        "        outline_cache_add(c, 1, off, title);\n",
        "TC-FILE-013",
        "every outline entry is drawn at the same indentation level",
    ),
    (
        "outline_cache_stale",
        SHELL,
        "    if (c->valid && c->tab_id == frame->active_tab_id && c->revision == frame->doc->revision &&\n",
        "    if (c->valid && c->tab_id == frame->active_tab_id && 1 &&\n",
        "TC-FILE-013",
        "the outline cache ignores document revisions after an edit",
    ),
    (
        "outline_source_no_sync",
        SHELL,
        "    if (shell->render || need_outline) {\n",
        "    if (shell->render || (need_outline && 0)) {\n",
        "TC-FILE-013",
        "source mode never syncs the parse the outline extracts from",
    ),
    (
        "outline_jump_no_scroll",
        APP,
        "        return yamd_doc_view_scroll_to_offset(&app->shell.view, offset) == 0;\n",
        "        return 1;\n",
        "TC-FILE-013",
        "an outline click moves the caret without scrolling the view",
    ),
    (
        "search_case_ignored",
        SEARCH,
        "        if (!ctx->case_sensitive) {\n",
        "        if (0) {\n",
        "TC-FILE-017",
        "the search comparison ignores the Case sensitive option",
    ),
    (
        "search_whole_word_ignored",
        SEARCH,
        "                    if (ctx->whole_word) {\n",
        "                    if (0) {\n",
        "TC-FILE-017",
        "the search boundary check ignores the Whole word option",
    ),
    (
        "search_limit_removed",
        SEARCH,
        "                        if (ctx->out->total >= YAMD_SEARCH_MAX_MATCHES) {\n",
        "                        if (ctx->out->total >= 100000) {\n",
        "TC-FILE-017",
        "the search result cap is no longer enforced",
    ),
    (
        "search_result_offset_zero",
        SHELL,
        "    shell->file_open_offset = m->offset;\n",
        "    shell->file_open_offset = m->offset * 0;\n",
        "TC-FILE-017",
        "clicking a search result forgets the match offset",
    ),
    (
        "search_walk_includes_nonmarkdown",
        WS,
        "        } else if (yamd_workspace_is_markdown_name(raw->name)) {\n",
        "        } else {\n",
        "TC-FILE-017",
        "the Markdown walk includes non-Markdown files",
    ),
    (
        "search_case_checkbox_unwired",
        SHELL,
        "        sp->case_sensitive = v ? 1 : 0;\n",
        "        sp->case_sensitive = 0;\n",
        "TC-FILE-017",
        "the Case sensitive checkbox never sets the option",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
