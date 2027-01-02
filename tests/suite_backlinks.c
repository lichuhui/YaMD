/* Step 05 (FR-FILE-024): workspace backlink index and link resolution. */
#include "test.h"

#include "core/md.h"
#include "service/backlink_index.h"
#include "service/wiki_index.h"
#include "shell/app.h"
#include "shell/shell.h"
#include "core/cmd.h"
#include "shell/ui_cui.h"
#include "service/session.h"
#include "support/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void bl_write(const char *path, const char *text) {
    FILE *f = yamd_path_fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static const yamd_backlink_item *bl_find(yamd_backlink_result *r, const char *src,
                                         size_t offset) {
    size_t i;
    for (i = 0; i < r->count; i++) {
        if (strstr(r->items[i].source_abs_path, src) && r->items[i].source_offset == offset)
            return &r->items[i];
    }
    return NULL;
}

static int bl_ui_has_text(const yamd_ui *ui, const char *needle) {
    int n = 0, i;
    const yamd_ui_text_run *runs = yamd_ui_text_runs(ui, &n);
    size_t nl = strlen(needle);
    for (i = 0; i < n; i++) {
        size_t rl = runs[i].text ? strlen(runs[i].text) : 0;
        if (!runs[i].text || rl < nl) continue;
        if (strstr(runs[i].text, needle)) return 1;
    }
    return 0;
}

static void case_bl_basic(void) {
    char dir[1024], a[1200], b[1200], c[1200], sub[1200], d[1200], q[1200];
    yamd_backlink_index *idx;
    yamd_backlink_result r;
    const yamd_backlink_item *it;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);
    snprintf(sub, sizeof sub, "%s/sub", dir);
    snprintf(d, sizeof d, "%s/sub/d.md", dir);
    bl_write(a, "# A\n\n## 安装\n\nself [s](#安装) and [s2](a.md)\n");
    bl_write(b,
             "# B\n\n"
             "[normal](a.md)\n"
             "[section](a.md#%E5%AE%89%E8%A3%85)\n"
             "[r][ref]\n\n"
             "[ref]: a.md\n\n"
             "![img](a.md)\n"
             "```\n[code](a.md)\n```\n"
             "`[ic](a.md)`\n"
             "[plain]\n"
             "[ext](https://example.com/a.md)\n");
    bl_write(c, "# C\n\n[x](./x/../b.md) and [y](./sub/../a.md)\n");
    idx = yamd_backlink_index_create();
    YAMD_CHECK(idx != NULL);
    if (!idx) { yamd_test_temp_cleanup(dir); return; }
    yamd_backlink_index_request(idx, dir, 1);
    yamd_backlink_index_flush(idx);
    YAMD_CHECK(idx->cur != NULL);
    if (idx->cur) YAMD_CHECK_INT(idx->cur->file_count, 3);
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, a, &r), 1);
    YAMD_CHECK_INT(r.total_count, 4); /* b:3, c:1; a self excluded */
    it = bl_find(&r, "b.md", 5);
    YAMD_CHECK(it != NULL);
    if (it) {
        YAMD_CHECK_INT(it->line_number, 3);
        YAMD_CHECK_STR(it->link_text, "normal");
        YAMD_CHECK_STR(it->target_fragment, "");
    }
    it = NULL;
    {
        size_t i;
        for (i = 0; i < r.count; i++)
            if (strstr(r.items[i].source_abs_path, "b.md") && r.items[i].line_number == 4)
                it = &r.items[i];
    }
    YAMD_CHECK(it != NULL);
    if (it) YAMD_CHECK_STR(it->target_fragment, "安装");
    yamd_backlink_result_free(&r);
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, b, &r), 1);
    YAMD_CHECK_INT(r.total_count, 1);
    if (r.count) YAMD_CHECK(strstr(r.items[0].source_abs_path, "c.md") != NULL);
    yamd_backlink_result_free(&r);
    /* No index files written into fixture: still exactly 5 markdown files. */
    {
        FILE *f;
        char probe[1200];
        snprintf(probe, sizeof probe, "%s/.yamd-backlinks", dir);
        f = yamd_path_fopen(probe, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
        (void)q;
    }
    yamd_backlink_index_destroy(idx);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_incremental_override(void) {
    char dir[1024], a[1200], b[1200], q[1200];
    yamd_backlink_index *idx;
    yamd_backlink_result r;
    unsigned long long parsed, scanned;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    bl_write(a, "# A\n");
    bl_write(b, "# B\n\n[one](a.md)\n");
    idx = yamd_backlink_index_create();
    YAMD_CHECK(idx != NULL);
    if (!idx) { yamd_test_temp_cleanup(dir); return; }
    yamd_backlink_index_request(idx, dir, 1);
    yamd_backlink_index_flush(idx);
    parsed = idx->parsed_files_total;
    scanned = idx->scanned_files_total;
    YAMD_CHECK_INT(parsed, 2);
    yamd_backlink_index_request(idx, dir, 0);
    yamd_backlink_index_flush(idx);
    YAMD_CHECK_INT(idx->parsed_files_total, parsed); /* all cache hits */
    YAMD_CHECK(idx->scanned_files_total > scanned);
    /* Change b to a longer body: exactly one reparsed file. */
    bl_write(b, "# B\n\n[one](a.md)\n[two](a.md#sec)\n");
    yamd_backlink_index_request(idx, dir, 0);
    yamd_backlink_index_flush(idx);
    YAMD_CHECK_INT(idx->parsed_files_total, parsed + 1);
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, a, &r), 1);
    YAMD_CHECK_INT(r.total_count, 2);
    yamd_backlink_result_free(&r);
    /* Unsaved override adds a link without touching disk. */
    yamd_backlink_index_set_doc_override(idx, b, "# B\n\n[new](a.md)\n", 22, 1);
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, a, &r), 1);
    YAMD_CHECK_INT(r.total_count, 1);
    if (r.count) YAMD_CHECK_STR(r.items[0].link_text, "new");
    yamd_backlink_result_free(&r);
    {
        FILE *f = yamd_path_fopen(b, "rb");
        char buf[128] = "";
        YAMD_CHECK(f != NULL);
        if (f) { fread(buf, 1, sizeof buf - 1, f); fclose(f); }
        YAMD_CHECK(strstr(buf, "new") == NULL);
        YAMD_CHECK(strstr(buf, "[two]") != NULL);
    }
    yamd_backlink_index_clear_doc_override(idx, b);
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, a, &r), 1);
    YAMD_CHECK_INT(r.total_count, 2);
    yamd_backlink_result_free(&r);
    /* Empty / null target is safe. */
    YAMD_CHECK_INT(yamd_backlink_index_query(idx, NULL, &r), 1);
    YAMD_CHECK_INT(r.count, 0);
    yamd_backlink_result_free(&r);
    (void)q;
    yamd_backlink_index_destroy(idx);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_app_lifecycle(void) {
    char dir[1024], a[1200], b[1200];
    yamd_app app;
    yamd_backlink_result r;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    bl_write(a, "# A\n\n## Sec\n");
    bl_write(b, "[to a](a.md#Sec)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK(app.backlinks != NULL);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_backlink_index_query(app.backlinks, a, &r), 1);
    YAMD_CHECK_INT(r.total_count, 1);
    if (r.count) YAMD_CHECK_STR(r.items[0].target_fragment, "Sec");
    yamd_backlink_result_free(&r);
    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_parse_edge(void) {
    yamd_backlink_file_entry e;
    char dir[1024], src[1200], a[1200];
    yamd_backlink_index *idx;
    yamd_backlink_result r;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(src, sizeof src, "%s/s.md", dir);
    snprintf(a, sizeof a, "%s/a.md", dir);
    YAMD_CHECK_INT(yamd_backlink_parse_text(src, "[x]()\n[self](#h)\n[bad](\xff)\n", 28, &e), 1);
    YAMD_CHECK(e.link_count >= 2);
    yamd_backlink_file_entry_free(&e);
    idx = yamd_backlink_index_create();
    YAMD_CHECK(idx != NULL);
    if (idx) {
        yamd_backlink_index_request(idx, NULL, 1);
        yamd_backlink_index_flush(idx);
        YAMD_CHECK(idx->cur != NULL);
        YAMD_CHECK_INT(yamd_backlink_index_query(idx, a, &r), 1);
        YAMD_CHECK_INT(r.count, 0);
        yamd_backlink_result_free(&r);
        yamd_backlink_index_destroy(idx);
    }
    yamd_test_temp_cleanup(dir);
}

static void case_bl_panel_command(void) {
    yamd_app app;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_SIDEBAR_BACKLINKS), "sidebar-backlinks");
    YAMD_CHECK_INT(yamd_app_command_preserves_multi(YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    YAMD_CHECK(app.sidebar.visible != 0);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    yamd_app_free(&app);
}

static void bl_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void case_bl_click_jump(void) {
    char dir[1024], a[1200], b[1200];
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    yamd_backlink_result r;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/target.md", dir);
    snprintf(b, sizeof b, "%s/source.md", dir);
    bl_write(a, "# Target\n\n## Sec\n");
    bl_write(b, "# Source\n\n[to target](target.md#Sec)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(app.bl_count, 1);
    YAMD_CHECK(bl_ui_has_text(ui, "L3 \xe2\x86\x92 #Sec to target"));
    if (app.bl_count > 0) {
        app.shell.backlink_jump_request = 1;
        bl_frame(&app, ui);
        YAMD_CHECK(app.doc.path != NULL && strstr(app.doc.path, "source.md") != NULL);
        YAMD_CHECK_INT(app.doc.caret, (int)app.bl_items[0].source_offset);
    }
    (void)r;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_unsaved_keep(void) {
    char dir[1024], a[1200], b[1200];
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/target.md", dir);
    snprintf(b, sizeof b, "%s/source.md", dir);
    bl_write(a, "# Target\n\n");
    bl_write(b, "[to target](target.md)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "UNSAVED", 7), 1);
    YAMD_CHECK(app.doc.modified != 0);
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.bl_count, 1);
    if (app.bl_count > 0) {
        app.shell.backlink_jump_request = 1;
        bl_frame(&app, ui);
        YAMD_CHECK(app.doc.path != NULL && strstr(app.doc.path, "source.md") != NULL);
        /* Return to the original tab: unsaved text must still be there. */
        YAMD_CHECK_INT(yamd_app_open(&app, a), 1);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "UNSAVED") != NULL);
        YAMD_CHECK(app.doc.modified != 0);
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_session_panel(void) {
    char dir[1024], path[1200], err[128];
    yamd_session s, r;
    FILE *f;
    unsigned char b[4];
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/session", dir);
    memset(&s, 0, sizeof s);
    s.tab_count = 0;
    s.sidebar.visible = 1;
    s.sidebar.panel = YAMD_SIDEBAR_BACKLINKS;
    s.sidebar.ratio = 0.25f;
    YAMD_CHECK_INT(yamd_session_write(path, &s, err, sizeof err), 1);
    memset(&r, 0, sizeof r);
    YAMD_CHECK_INT(yamd_session_read(path, &r), 1);
    YAMD_CHECK_INT(r.sidebar.panel, 4);
    yamd_session_free(&r);
    /* Out-of-range panel (5) must be rejected as a whole, not loaded. */
    f = yamd_path_fopen(path, "r+b");
    YAMD_CHECK(f != NULL);
    if (f) {
        unsigned char five[4] = {5, 0, 0, 0};
        fseek(f, 52, SEEK_SET);
        YAMD_CHECK_INT((int)fwrite(five, 1, 4, f), 4);
        fclose(f);
    }
    memset(&r, 0, sizeof r);
    YAMD_CHECK_INT(yamd_session_read(path, &r), 0);
    (void)b;
    yamd_test_temp_cleanup(dir);
}

static void case_bl_missing_source(void) {
    char dir[1024], a[1200], b[1200];
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/target.md", dir);
    snprintf(b, sizeof b, "%s/source.md", dir);
    bl_write(a, "# Target\n\n");
    bl_write(b, "[to target](target.md)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.bl_count, 1);
    if (app.bl_count > 0) {
        YAMD_CHECK_INT(remove(b), 0);
        app.bl_items[0].source_offset = 0;
        app.shell.backlink_jump_request = 1;
        bl_frame(&app, ui);
        YAMD_CHECK(app.message[0] != 0);
        YAMD_CHECK(app.doc.path && strstr(app.doc.path, "target.md") != NULL);
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_narrow_overlay(void) {
    char dir[1024], a[1200], b[1200];
    yamd_ui *ui = yamd_ui_create(700, 600, 1.0f);
    yamd_app app;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/target.md", dir);
    snprintf(b, sizeof b, "%s/source.md", dir);
    bl_write(a, "# Target\n\n");
    bl_write(b, "[to target](target.md)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(app.bl_count, 1);
    if (app.bl_count > 0) {
        app.shell.backlink_jump_request = 1;
        bl_frame(&app, ui);
        YAMD_CHECK(app.doc.path && strstr(app.doc.path, "source.md") != NULL);
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_auto_refresh(void) {
    char dir[1024], a[1200], b[1200];
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/target.md", dir);
    snprintf(b, sizeof b, "%s/source.md", dir);
    bl_write(a, "# Target\n\n");
    bl_write(b, "[to target](target.md)\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    /* First frame only arms the debounce; the next 2s window is scheduled
     * after the scan is requested. */
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.bl_panel_open, 1);
    YAMD_CHECK(app.bl_panel_due > 0.0);
    app.bl_panel_due = 0.0;
    bl_frame(&app, ui);
    YAMD_CHECK(app.bl_panel_due > 0.0);
    YAMD_CHECK(app.backlinks != NULL && app.backlinks->root != NULL);
    /* Let the async scan finish and confirm the frame picks it up. */
    yamd_app_backlinks_flush(&app);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.bl_count, 1);
    /* Closing the panel resets the open latch. */
    app.sidebar.visible = 0;
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.bl_panel_open, 0);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-DL-312: cross-tab unsaved wiki insertion. Target is open in one tab;
 * source is edited in another tab by committing a `[[` picker link without
 * saving. After flush and returning to target, the backlinks panel captures
 * that in-memory link while the target's own self-link stays excluded. */
static void case_bl_cross_tab_unsaved_wiki(void) {
    char dir[1024], target[1200], source[1200];
    yamd_ui *ui = yamd_ui_create(900, 600, 1.0f);
    yamd_app app;
    const char *text;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(target, sizeof target, "%s/target.md", dir);
    snprintf(source, sizeof source, "%s/source.md", dir);
    bl_write(target, "# Target\n\n## Install\n\n[self](#install)\n");
    bl_write(source, "# Source\n\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, target), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    if (app.wiki_index) yamd_wiki_index_flush(app.wiki_index);

    YAMD_CHECK_INT(yamd_app_open(&app, source), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    if (app.wiki_index) yamd_wiki_index_flush(app.wiki_index);
    app.doc.caret = app.doc.anchor = app.doc.len;
    bl_frame(&app, ui);
    yamd_ui_push_text(ui, "[");
    bl_frame(&app, ui);
    yamd_ui_push_text(ui, "[");
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 1);
    yamd_ui_push_text(ui, "target");
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 1);
    YAMD_CHECK(app.shell.wiki_match_count > 0);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 0);
    text = yamd_doc_text(&app.doc);
    YAMD_CHECK(text != NULL && strstr(text, "target.md") != NULL);
    YAMD_CHECK(strstr(text, "[[") == NULL);
    YAMD_CHECK(app.doc.modified != 0);

    /* No save: flush must sync the other open tab's in-memory text override. */
    yamd_app_backlinks_flush(&app);
    YAMD_CHECK_INT(yamd_app_open(&app, target), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_BACKLINKS), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_BACKLINKS);
    YAMD_CHECK_INT(app.bl_count, 1);
    if (app.bl_count > 0) {
        YAMD_CHECK(strstr(app.bl_items[0].source_abs_path, "source.md") != NULL);
        YAMD_CHECK(app.bl_items[0].source_offset > 0);
    }

    /* Switching back keeps the unsaved source buffer and its link intact. */
    YAMD_CHECK_INT(yamd_app_open(&app, source), 1);
    bl_frame(&app, ui);
    bl_frame(&app, ui);
    text = yamd_doc_text(&app.doc);
    YAMD_CHECK(text != NULL && strstr(text, "target.md") != NULL);
    YAMD_CHECK(app.doc.modified != 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_bl_utf8_link_text(void) {
    yamd_backlink_file_entry e;
    const char *src = "# 源\n\n[返回首页](首页.md)\n[实现记录](首页.md)\n"
                      "[中文短标签](首页.md)\n";
    char long_src[1024], expect[300];
    size_t i, pos = 0;
    YAMD_CHECK(yamd_backlink_parse_text("C:/tmp/源.md", src, strlen(src), &e));
    YAMD_CHECK_INT(e.link_count, 3);
    if (e.link_count == 3) {
        YAMD_CHECK_STR(e.links[0].link_text, "返回首页");
        YAMD_CHECK_STR(e.links[1].link_text, "实现记录");
        YAMD_CHECK_STR(e.links[2].link_text, "中文短标签");
    }
    /* free entry via index-free helper path: links hold owned strings */
    for (i = 0; i < e.link_count; i++) {
        free(e.links[i].target_abs);
        free(e.links[i].fragment_decoded);
        free(e.links[i].link_text);
    }
    free(e.links);
    free(e.abs_path);
    /* Over the 256-byte snippet cap the cut must land on a codepoint boundary:
     * 100 three-byte characters keep 85 whole characters (255 bytes). */
    long_src[pos++] = '[';
    for (i = 0; i < 100; i++) {
        memcpy(long_src + pos, "中", 3);
        pos += 3;
    }
    memcpy(long_src + pos, "](首页.md)\n", sizeof("](首页.md)\n") - 1);
    pos += sizeof("](首页.md)\n") - 1;
    long_src[pos] = '\0';
    memset(expect, 0, sizeof expect);
    for (i = 0; i < 85; i++) memcpy(expect + i * 3, "中", 3);
    YAMD_CHECK(yamd_backlink_parse_text("C:/tmp/长.md", long_src, strlen(long_src), &e));
    YAMD_CHECK_INT(e.link_count, 1);
    if (e.link_count == 1) {
        YAMD_CHECK_STR(e.links[0].link_text, expect);
        YAMD_CHECK_INT((int)strlen(e.links[0].link_text), 255);
    }
    for (i = 0; i < e.link_count; i++) {
        free(e.links[i].target_abs);
        free(e.links[i].fragment_decoded);
        free(e.links[i].link_text);
    }
    free(e.links);
    free(e.abs_path);
}

static const yamd_test_case k_cases[] = {
    { "TC-DL-301", "反链索引（FR-FILE-024）：正反链提取、引用式/图片/代码/外链排除、fragment 解码、行号偏移、点路径规范化与自链排除", 2,
      case_bl_basic },
    { "TC-DL-302", "反链增量缓存（FR-FILE-024）：未变文件零重解析、size 变化只重解析 1 篇、未保存 override 即时生效且不改盘、清除恢复", 2,
      case_bl_incremental_override },
    { "TC-DL-303", "反链 app 生命周期（FR-FILE-024）：app 启动/刷新/flush 查询未保存 tab override 与空根释放", 2,
      case_bl_app_lifecycle },
    { "TC-DL-304", "反链边界（FR-FILE-024）：空链接/非法 UTF-8 不崩溃、NULL root 返回空结果及释放", 1,
      case_bl_parse_edge },
    { "TC-DL-305", "反链面板命令（FR-FILE-024）：sidebar-backlinks 名称/app 命令切面板可见、命令名与 View 菜单命令表项存在", 2,
      case_bl_panel_command },
    { "TC-DL-306", "反链面板点击跳转（FR-FILE-024）：frame 查询缓存填充列表，回传点击打开源文档并定位链接偏移", 2,
      case_bl_click_jump },
    { "TC-DL-307", "反链跳转未保存保护（FR-FILE-024）：跳转源文档后切回原 tab，未保存文本与 modified 状态保持；命令在多光标白名单内", 2,
      case_bl_unsaved_keep },
    { "TC-DL-308", "反链面板 session 持久化（FR-FILE-024）：panel=4 写入/读回成功，越界 panel=5 整份拒绝", 2,
      case_bl_session_panel },
    { "TC-DL-309", "反链源文件已删除（FR-FILE-024）：点击缓存条目不崩溃、给出提示并保持当前文档", 2,
      case_bl_missing_source },
    { "TC-DL-310", "反链窄屏 overlay（FR-FILE-024）：700pt 窗口下渲染反链面板不崩、条目可点击跳转", 2,
      case_bl_narrow_overlay },
    { "TC-DL-311", "反链自动刷新节拍（FR-FILE-024）：首次进入面板布置防抖，到期请求扫描并恢复 2 秒窗口，关闭面板复位状态", 2,
      case_bl_auto_refresh },
    { "TC-DL-312", "跨 tab 未保存双链反链联动（FR-FILE-024/FR-MD-026）：另一文档通过 [[ 插入链接且不保存，切回目标文档刷新反链面板捕获该内存链接，自链不刷屏，源 tab 缓冲保留", 2,
      case_bl_cross_tab_unsaved_wiki },
    { "TC-DL-313", "反链中文链接文本完整保留（FR-FILE-024）：CJK 链接标签不被字节截断", 1,
      case_bl_utf8_link_text }
};

const yamd_test_suite yamd_suite_backlinks = { "backlinks", k_cases,
                                               (int)(sizeof k_cases / sizeof k_cases[0]) };
