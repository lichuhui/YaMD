"""Mutations for the sidebar control (TC-FILE-011c).

Each mutation breaks one property the case pins down: the sidebar being built
for a visible app, the nav click reporting a panel, the toggle and panel
commands, the shortcut mapping, the borrowed ratio written by CUI's split
divider, the narrow-window overlay decision and its opaque hit area, and the
session carrying the sidebar state across starts.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
WIDGETS = "third_party/cui/src/cui_widgets.c"
FILES = [APP, SHELL, WIDGETS]

MUTATIONS = [
    (
        "sidebar_never_built",
        SHELL,
        "    int show_sidebar = sb && sb->visible ? 1 : 0;\n",
        "    int show_sidebar = 0;\n",
        "TC-FILE-011c",
        "a visible sidebar is never built or given space",
    ),
    (
        "nav_click_dropped",
        SHELL,
        "        if (cui_nav_item_ex(ctx, k_sidebar_titles[i], &opts))\n"
        "            shell->sidebar_panel_request = i;\n",
        "        if (cui_nav_item_ex(ctx, k_sidebar_titles[i], &opts))\n"
        "            shell->sidebar_panel_request = -1;\n",
        "TC-FILE-011c",
        "clicking a sidebar nav item does not report the panel",
    ),
    (
        "toggle_never_shows",
        APP,
        "    case YAMD_CMD_SIDEBAR_TOGGLE:\n"
        "        app->sidebar.visible = !app->sidebar.visible;\n"
        "        return 1;\n",
        "    case YAMD_CMD_SIDEBAR_TOGGLE:\n"
        "        app->sidebar.visible = 0;\n"
        "        return 1;\n",
        "TC-FILE-011c",
        "the sidebar toggle never makes the sidebar visible",
    ),
    (
        "panel_command_hidden",
        APP,
        "    case YAMD_CMD_SIDEBAR_SEARCH:\n"
        "        app->sidebar.visible = 1;\n",
        "    case YAMD_CMD_SIDEBAR_SEARCH:\n",
        "TC-FILE-011c",
        "a panel command changes the panel without showing the sidebar",
    ),
    (
        "search_shortcut_wrong_panel",
        SHELL,
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_F, YAMD_CMD_SIDEBAR_SEARCH },\n",
        "    { CUI_MOD_PRIMARY | CUI_MOD_SHIFT, CUI_KEY_F, YAMD_CMD_SIDEBAR_FILES },\n",
        "TC-FILE-011c",
        "Ctrl+Shift+F opens the wrong sidebar panel",
    ),
    (
        "drag_ratio_not_borrowed",
        SHELL,
        "        float *ratio = sb->ratio ? sb->ratio : &shell->sidebar_ratio_fallback;\n",
        "        float *ratio = &shell->sidebar_ratio_fallback;\n",
        "TC-FILE-011c",
        "the split divider writes a copy instead of the app's width ratio",
    ),
    (
        "narrow_never_overlays",
        SHELL,
        "    int sidebar_overlay = show_sidebar && viewport.x < 900.0f;\n",
        "    int sidebar_overlay = show_sidebar && viewport.x < 1.0f;\n",
        "TC-FILE-011c",
        "a narrow window squeezes the canvas instead of overlaying the sidebar",
    ),
    (
        "overlay_blocks_outside",
        SHELL,
        "    opts.transparent = true;\n",
        "    opts.transparent = false;\n",
        "TC-FILE-011c",
        "the overlay root blocks clicks beside the sidebar from reaching the canvas",
    ),
    (
        "overlay_click_through",
        SHELL,
        "    split_opts.first_hit_opaque = true;\n",
        "    split_opts.first_hit_opaque = false;\n",
        "TC-FILE-011c",
        "the sidebar pane lets blank-area clicks fall through to the canvas",
    ),
    (
        "cui_split_ignores_opaque",
        WIDGETS,
        "    if (o->first_hit_opaque) pn->flags |= CUI_NF_HIT_OPAQUE;\n",
        "",
        "TC-FILE-011c",
        "the CUI split ignores the opaque first-pane option",
    ),
    (
        "session_drops_ratio",
        APP,
        "    sess->sidebar.ratio = app->sidebar.ratio;\n",
        "    sess->sidebar.ratio = 0.25f;\n",
        "TC-FILE-011c",
        "the session snapshot always writes the default sidebar width",
    ),
    (
        "session_drops_visible",
        APP,
        "    sess->sidebar.visible = app->sidebar.visible;\n",
        "    sess->sidebar.visible = 0;\n",
        "TC-FILE-011c",
        "the session snapshot forgets that the sidebar was visible",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
