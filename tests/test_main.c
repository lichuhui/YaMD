/* Registers the suites and runs them, or writes the reviewable reference data
 * (docs/06 §6.3.4: a reference file is generated once and looked at before it
 * is committed).
 */
#include "test.h"

#include <stdio.h>
#include <string.h>

#include "fixtures/fixture_metrics.h"
#include "shell/ui_cui.h"

extern const yamd_test_suite yamd_suite_infra;
extern const yamd_test_suite yamd_suite_text;
extern const yamd_test_suite yamd_suite_file;
extern const yamd_test_suite yamd_suite_cli;
extern const yamd_test_suite yamd_suite_shell;
extern const yamd_test_suite yamd_suite_tools;
extern const yamd_test_suite yamd_suite_md;
extern const yamd_test_suite yamd_suite_inc;
extern const yamd_test_suite yamd_suite_vis;
extern const yamd_test_suite yamd_suite_layout;
extern const yamd_test_suite yamd_suite_image;
extern const yamd_test_suite yamd_suite_settings;
extern const yamd_test_suite yamd_suite_render;
extern const yamd_test_suite yamd_suite_view;
extern const yamd_test_suite yamd_suite_perf;
extern const yamd_test_suite yamd_suite_wys;
extern const yamd_test_suite yamd_suite_table;
extern const yamd_test_suite yamd_suite_code;
extern const yamd_test_suite yamd_suite_imgm6;
extern const yamd_test_suite yamd_suite_io;
extern const yamd_test_suite yamd_suite_update;
extern const yamd_test_suite yamd_suite_m11_edit;
extern const yamd_test_suite yamd_suite_m11_md;
extern const yamd_test_suite yamd_suite_m11_math;
extern const yamd_test_suite yamd_suite_m11_diag;
extern const yamd_test_suite yamd_suite_m11_clip;
extern const yamd_test_suite yamd_suite_m11_pagebreak;
extern const yamd_test_suite yamd_suite_m11_log;
extern const yamd_test_suite yamd_suite_m11_sys;
extern const yamd_test_suite yamd_suite_m11_recent;
extern const yamd_test_suite yamd_suite_m11_theme;
extern const yamd_test_suite yamd_suite_m11_app;
extern const yamd_test_suite yamd_suite_enlarge_an;
extern const yamd_test_suite yamd_suite_caret;
extern const yamd_test_suite yamd_suite_links;
extern const yamd_test_suite yamd_suite_backlinks;
extern const yamd_test_suite yamd_suite_slash;
extern const yamd_test_suite yamd_suite_palette;

static const yamd_test_suite *const k_suites[] = {
    &yamd_suite_infra,
    &yamd_suite_text,
    &yamd_suite_file,
    &yamd_suite_cli,
    &yamd_suite_shell,
    &yamd_suite_tools,
    &yamd_suite_md,
    &yamd_suite_inc,
    &yamd_suite_vis,
    &yamd_suite_layout,
    &yamd_suite_image,
    &yamd_suite_settings,
    &yamd_suite_render,
    &yamd_suite_view,
    &yamd_suite_perf,
    &yamd_suite_wys,
    &yamd_suite_table,
    &yamd_suite_code,
    &yamd_suite_imgm6,
    &yamd_suite_io,
    &yamd_suite_update,
    &yamd_suite_m11_edit,
    &yamd_suite_m11_md,
    &yamd_suite_m11_math,
    &yamd_suite_m11_diag,
    &yamd_suite_m11_clip,
    &yamd_suite_m11_pagebreak,
    &yamd_suite_m11_log,
    &yamd_suite_m11_sys,
    &yamd_suite_m11_recent,
    &yamd_suite_m11_theme,
    &yamd_suite_m11_app,
    &yamd_suite_enlarge_an,
    &yamd_suite_caret,
    &yamd_suite_links,
    &yamd_suite_backlinks,
    &yamd_suite_slash,
    &yamd_suite_palette
};

int main(int argc, char **argv) {
    int count = (int)(sizeof k_suites / sizeof k_suites[0]);
    if (argc == 3 && strcmp(argv[1], "--write-metrics") == 0) {
        yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
        int ok;
        if (!ui) {
            fprintf(stderr, "cannot create a measurement context\n");
            return 1;
        }
        yamd_ui_begin(ui, 1.0f / 60.0f);
        yamd_ui_end(ui);
        ok = yamd_fixture_metrics_write(yamd_ui_ctx(ui), argv[2]);
        yamd_ui_destroy(ui);
        if (!ok) {
            fprintf(stderr, "cannot write %s\n", argv[2]);
            return 1;
        }
        printf("wrote %s\n", argv[2]);
        return 0;
    }
    return yamd_test_run_all(k_suites, count, argc, argv);
}
