"""Mutations for round 134: selection pixel crop (TC-IO-043/040) and visible
range export (TC-IO-044), including doc_view viewport range, command metadata
and dialog flag lifecycle."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IMG = "src/service/image_export.c"
VIEW = "src/shell/doc_view.c"
APP = "src/shell/app.c"
SHELL = "src/shell/shell.c"
CMD = "src/core/cmd.c"
FILES = [IMG, VIEW, APP, SHELL, CMD]
C40 = "TC-IO-040"
C43 = "TC-IO-043"
C44 = "TC-IO-044"

MUTATIONS = [
    # ---- selection pixel crop (service/image_export.c) ----
    ('crop_sel_start', IMG,
     r'''            sel_start = opt->range_start - rs;
            sel_end = opt->range_end - rs;
            have_selection = 1;''',
     r'''            sel_start = 0;
            sel_end = opt->range_end - rs;
            have_selection = 1;''',
     C43, 'crop range starts at the slice start instead of the selection'),
    ('crop_sel_end', IMG,
     r'''            sel_start = opt->range_start - rs;
            sel_end = opt->range_end - rs;
            have_selection = 1;''',
     r'''            sel_start = opt->range_start - rs;
            sel_end = sel_start;
            have_selection = 1;''',
     C43, 'crop range ends where it starts'),
    ('crop_flag_capture', IMG,
     r'''            have_selection = 1;''',
     r'''            have_selection = 0;''',
     C43, 'the crop selection is never remembered'),
    ('crop_bounds_min_x', IMG,
     r'''    if (x0 < b->x0) b->x0 = x0;''',
     r'''    if (x0 > b->x0) b->x0 = x0;''',
     C43, 'horizontal bounds keep the larger left edge'),
    ('crop_bounds_max_x', IMG,
     r'''    if (x1 > b->x1) b->x1 = x1;''',
     r'''    if (x1 < b->x1) b->x1 = x1;''',
     C43, 'horizontal bounds keep the smaller right edge'),
    ('crop_span_ts', IMG,
     r'''        if (src_len == len) {
            ts = a;
            te = b;''',
     r'''        if (src_len == len) {
            ts = 0;
            te = b;''',
     C43, 'equal-length run selection starts at the run start'),
    ('crop_span_te', IMG,
     r'''        if (src_len == len) {
            ts = a;
            te = b;''',
     r'''        if (src_len == len) {
            ts = a;
            te = len;''',
     C43, 'equal-length run selection runs to the run end'),
    ('crop_span_advance', IMG,
     r'''        adv = yamd_font_char_advance(fonts, cp, run->style, size);''',
     r'''        adv = yamd_font_char_advance(fonts, cp, run->style, size * 2.0);''',
     C43, 'glyph advances are measured at twice the font size'),
    ('crop_span_pick', IMG,
     r'''        if (at < te && next > ts) {''',
     r'''        if (at < te && next >= ts) {''',
     C43, 'selection includes the cluster just before its start'),
    ('crop_walk_run_only', IMG,
     r'''    if (box->type == YAMD_BOX_RUN) {''',
     r'''    if (box->type == YAMD_BOX_TEXT) {''',
     C43, 'text runs are not collected for the crop bounds'),
    ('crop_walk_image', IMG,
     r'''    if (box->type == YAMD_BOX_IMAGE || box->type == YAMD_BOX_CHECKBOX ||
        box->type == YAMD_BOX_TEXT) {''',
     r'''    if (box->type == YAMD_BOX_CHECKBOX || box->type == YAMD_BOX_TEXT) {''',
     C43, 'image boxes are ignored by the crop bounds'),
    ('crop_walk_ax', IMG,
     r'''    ax = ox + box->x;
    ay = oy + box->y;''',
     r'''    ax = ox;
    ay = oy + box->y;''',
     C43, 'crop walk drops each box horizontal offset'),
    ('crop_walk_ay', IMG,
     r'''    ax = ox + box->x;
    ay = oy + box->y;''',
     r'''    ax = ox + box->x;
    ay = oy;''',
     C43, 'crop walk drops each box vertical offset'),
    ('crop_region_w', IMG,
     r'''                region_x = x0;
                region_y = y0;
                region_w = x1 - x0;
                region_h = y1 - y0;''',
     r'''                region_x = x0;
                region_y = y0;
                region_w = width;
                region_h = y1 - y0;''',
     C43, 'cropped output keeps the full page width'),
    ('crop_region_h', IMG,
     r'''                region_x = x0;
                region_y = y0;
                region_w = x1 - x0;
                region_h = y1 - y0;''',
     r'''                region_x = x0;
                region_y = y0;
                region_w = x1 - x0;
                region_h = height;''',
     C43, 'cropped output keeps the full slice height'),
    ('crop_region_x', IMG,
     r'''                region_x = x0;
                region_y = y0;''',
     r'''                region_x = 0;
                region_y = y0;''',
     C43, 'crop rectangle starts at the left page edge'),
    ('crop_region_y', IMG,
     r'''                region_x = x0;
                region_y = y0;''',
     r'''                region_x = x0;
                region_y = 0;''',
     C43, 'crop rectangle starts at the top of the slice'),
    ('crop_origin_y', IMG,
     r'''        ropts.origin_y = (double)source_top;''',
     r'''        ropts.origin_y = (double)(source_top + 1);''',
     C43, 'crop render starts one pixel below the crop top'),
    ('crop_render_x', IMG,
     r'''            yamd_render_block(&theme, column,
                              (double)YAMD_IMAGE_EXPORT_PADDING - (double)region_x, 0.0, fonts,
                              &ropts, &canvas) != 0) {''',
     r'''            yamd_render_block(&theme, column,
                              (double)YAMD_IMAGE_EXPORT_PADDING, 0.0, fonts,
                              &ropts, &canvas) != 0) {''',
     C43, 'crop render ignores the crop left offset'),
    ('crop_condition_default', IMG,
     r'''    if (opt->crop_selection && have_selection) {''',
     r'''    if (!opt->crop_selection || !have_selection) {''',
     C40, 'uncropped ranges get cropped while crop selections do not'),

    # ---- app crop flag (shell/app.c) ----
    ('app_crop_capture', APP,
     r'''            job->range_start = app->shell.view.sel_start;
            job->range_end = app->shell.view.sel_end;
            job->crop_selection = 1;''',
     r'''            job->range_start = app->shell.view.sel_start;
            job->range_end = app->shell.view.sel_end;
            job->crop_selection = 0;''',
     C40, 'selection export does not request pixel crop'),
    ('app_crop_pass', APP,
     r'''        io.crop_selection = job->crop_selection;''',
     r'''        io.crop_selection = 0;''',
     C40, 'worker drops the crop flag'),

    # ---- doc_view visible source range (shell/doc_view.c) ----
    ('view_band_bottom', VIEW,
     r'''    band_bottom = band_top + (view->viewport > 0.0 ? view->viewport : 0.0);''',
     r'''    band_bottom = band_top + yamd_lazy_total_height(view->lazy);''',
     C44, 'visible band extends to the whole document height'),
    ('view_first_zero', VIEW,
     r'''    first = lo;''',
     r'''    first = 0;''',
     C44, 'visible range starts from the first block'),
    ('view_last_all', VIEW,
     r'''    last = lo;''',
     r'''    last = count;''',
     C44, 'visible range runs to the last block'),
    ('view_range_start_min', VIEW,
     r'''        if (!have || bs < s) s = bs;''',
     r'''        s = bs;''',
     C44, 'range start keeps the last visible block start'),
    ('view_range_end_max', VIEW,
     r'''        if (!have || be > e) e = be;''',
     r'''        e = bs;''',
     C44, 'range end collapses to the block start'),
    ('cmd_visible_label', CMD,
     r'''    { YAMD_CMD_EXPORT_VISIBLE, "Export visible range...", NULL, YAMD_CMD_MENU_FILE,''',
     r'''    { YAMD_CMD_EXPORT_VISIBLE, "Export...", NULL, YAMD_CMD_MENU_FILE,''',
     C44, 'visible-range menu label is not distinct'),
    ('cmd_visible_name', CMD,
     r'''    case YAMD_CMD_EXPORT_VISIBLE: return "export-visible";''',
     r'''    case YAMD_CMD_EXPORT_VISIBLE: return "export";''',
     C44, 'visible-range command shares the export key name'),

    # ---- shell dialog flag lifecycle (shell/shell.c) ----
    ('shell_close_clear', SHELL,
     r'''    if (cui_button_ex(ctx, "Close", &cb)) {
        shell->export_dialog_open = false;
        shell->export_visible = 0;
    }''',
     r'''    if (cui_button_ex(ctx, "Close", &cb)) {
        shell->export_dialog_open = false;
    }''',
     C44, 'closing the dialog keeps visible mode armed'),
    ('shell_esc_clear', SHELL,
     r'''        if (shell->export_visible && !shell->export_request_pending && !shell->export_pending &&
            !shell->export_picker_open)
            shell->export_visible = 0;''',
     r'''        (void)shell;''',
     C44, 'Esc leaving the dialog keeps visible mode armed'),
    ('shell_after_begin_clear', SHELL,
     r'''        if (!shell->export_request_pending && !shell->export_pending && !shell->export_picker_open)
            shell->export_visible = 0;
        cui_dialog_end(ctx);''',
     r'''        cui_dialog_end(ctx);''',
     C44, 'dialog closed during begin keeps visible mode armed'),

    # ---- app command and visible snapshot (shell/app.c) ----
    ('app_cmd_visible_flag', APP,
     r'''        app->shell.export_visible = cmd == YAMD_CMD_EXPORT_VISIBLE ? 1 : 0;''',
     r'''        app->shell.export_visible = 0;''',
     C44, 'visible command never arms visible mode'),
    ('app_normal_flag', APP,
     r'''        app->shell.export_visible = cmd == YAMD_CMD_EXPORT_VISIBLE ? 1 : 0;''',
     r'''        app->shell.export_visible = 1;''',
     C44, 'normal export is also armed as visible'),
    ('app_visible_consume', APP,
     r'''        int visible = app->shell.export_visible;''',
     r'''        int visible = 0;''',
     C44, 'job creation ignores the visible flag'),
    ('app_visible_copy_start', APP,
     r'''            copy_start = vs;''',
     r'''            copy_start = 0;''',
     C44, 'visible job starts at the document start'),
    ('app_visible_copy_len', APP,
     r'''            copy_len = ve - vs;''',
     r'''            copy_len = len;
            (void)vs;''',
     C44, 'visible job keeps the whole document length'),
    ('app_visible_error_message', APP,
     r'''                snprintf(app->message, sizeof app->message, "No visible range to export");''',
     r'''                snprintf(app->message, sizeof app->message, "empty");''',
     C44, 'empty visible range reports the wrong message'),
    ('app_visible_selection_guard', APP,
     r'''        if (!visible && o->format == YAMD_EXPORT_IMAGE &&''',
     r'''        if (o->format == YAMD_EXPORT_IMAGE &&''',
     C44, 'visible-range image export also captures a document selection'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
