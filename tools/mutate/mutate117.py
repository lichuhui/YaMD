"""Mutations for round 139: UTF-8 path I/O on Windows (TC-FILE-031), view
font/DPI scale and glyph gamma (TC-VIEW-007 / TC-LAY-016 / TC-REN-006), TTC
collection extraction, and caret blinking (TC-WYS-037)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PATH = "src/support/path.c"
UI = "src/shell/ui_cui.c"
LAYOUT = "src/core/layout.c"
FONT = "src/core/font_file.c"
CANVAS = "src/core/canvas.c"
SHELL = "src/shell/shell.c"
FILES = [PATH, UI, LAYOUT, FONT, CANVAS, SHELL]
CP = "TC-FILE-031"
CV = "TC-VIEW-007"
CL = "TC-LAY-016"
CR = "TC-REN-006"
CW = "TC-WYS-037"

MUTATIONS = [
    # ---- UTF-8 path wrappers: ANSI/narrow fallback breaks Chinese paths ----
    ('path_fopen_ansi', PATH,
     '    if (wp && wm) f = _wfopen(wp, wm);',
     '    if (wp && wm) f = fopen(path, mode);',
     CP, 'opening a Chinese path falls back to the ANSI code page'),
    ('path_mkdir_ansi', PATH,
     '    rc = _wmkdir(w);',
     '    rc = _mkdir(path);',
     CP, 'creating a Chinese folder falls back to the ANSI code page'),
    ('path_replace_ansi', PATH,
     '        if (MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) rc = 0;',
     '        if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) rc = 0;',
     CP, 'atomic replace of a Chinese target uses the ANSI API'),
    ('path_move_ansi', PATH,
     '        if (MoveFileExW(wf, wt, MOVEFILE_WRITE_THROUGH)) rc = 0;',
     '        if (MoveFileA(from, to)) rc = 0;',
     CP, 'moving a Chinese entry uses the ANSI API'),
    ('path_exists_dead', PATH,
     '''int yamd_path_exists(const char *path) {
    wchar_t *w = path_wide(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    return a != INVALID_FILE_ATTRIBUTES;
}''',
     '''int yamd_path_exists(const char *path) {
    (void)path;
    return 0;
}''',
     CP, 'path existence check always fails'),
    ('path_stat_ansi', PATH,
     '    if (!GetFileAttributesExW(w, GetFileExInfoStandard, &d)) {',
     '    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d)) {',
     CP, 'stat of a Chinese path uses the ANSI API'),
    ('path_create_new_ansi', PATH,
     '    h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);',
     '    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);',
     CP, 'exclusive creation of a Chinese file uses the ANSI API'),
    ('path_remove_ansi', PATH,
     '    rc = _wremove(w);',
     '    rc = remove(path);',
     CP, 'removing a Chinese file uses the ANSI API'),
    ('path_find_name_ansi', PATH,
     '    n = WideCharToMultiByte(CP_UTF8, 0, src, -1, out, (int)cap, NULL, NULL);',
     '    n = WideCharToMultiByte(CP_ACP, 0, src, -1, out, (int)cap, NULL, NULL);',
     CP, 'listed Chinese names are returned in the ANSI code page'),

    # ---- view adapter scale ----
    ('scale_ignores_context', UI,
     '        if (s > 0.0f) return s;',
     '        if (s != s) return s;',
     CV, 'yamd_ui_scale ignores the context DPI and uses the cached adapter scale'),
    ('scale_reads_one', UI,
     '        float s = cui_dpi_scale(ui->ctx);',
     '        float s = 1.0f;',
     CV, 'yamd_ui_scale reports 1.0 regardless of the window DPI'),

    # ---- run font size ----
    ('run_size_zero', LAYOUT,
     '        run->size = options->font_size;\n        run->x = (line->last_child ?',
     '        run->size = 0.0;\n        run->x = (line->last_child ?',
     CL, 'inline runs leave their font size at zero (renderer falls back to box height)'),

    # ---- TTC collection extraction ----
    ('ttc_not_detected', FONT,
     "    if (len >= 4 && face_tag((const unsigned char *)bytes, 0) == FACE_TAG('t', 't', 'c', 'f')) {",
     "    if (len >= 4 && face_tag((const unsigned char *)bytes, 0) == FACE_TAG('t', 't', 'c', 'x')) {",
     CL, 'ttcf files are rejected instead of extracting their first face'),
    ('ttc_dir_wrong', FONT,
     '    dir = (size_t)base + 12u;',
     '    dir = 12u;',
     CL, 'collection table directory is read from the TTC header instead of the face'),
    ('ttc_offset_not_relocated', FONT,
     '            face_put_u32(dst + out_rec + 8, (uint32_t)at);',
     '            face_put_u32(dst + out_rec + 8, off);',
     CL, 'extracted tables keep file-absolute offsets instead of relocated ones'),
    ('ttc_truncated_status', FONT,
     '''        if (face_u32(src, len, rec + 8, &off) || face_u32(src, len, rec + 12, &n) ||
            (size_t)off > len || (size_t)n > len - (size_t)off) {
            *why = YAMD_FACE_TABLE_TRUNCATED;
            return -1;
        }''',
     '''        if (face_u32(src, len, rec + 8, &off) || face_u32(src, len, rec + 12, &n) ||
            (size_t)off > len || (size_t)n > len - (size_t)off) {
            *why = YAMD_FACE_NOT_SFNT;
            return -1;
        }''',
     CL, 'truncated collection table reports not-sfnt'),

    # ---- glyph gamma correction ----
    ('gamma_normal_linear', CANVAS,
     '            if (cov) canvas_blend(canvas, ox + px, oy + py, color, k_glyph_gamma[cov]);',
     '            if (cov) canvas_blend(canvas, ox + px, oy + py, color, cov);',
     CR, 'upright glyph blit composites linear coverage'),
    ('gamma_sheared_linear', CANVAS,
     '            if (cov) canvas_blend(canvas, ox + px + shift, oy + py, color, k_glyph_gamma[cov]);',
     '            if (cov) canvas_blend(canvas, ox + shift + px, oy + py, color, cov);',
     CR, 'sheared glyph blit composites linear coverage'),

    # ---- caret blink ----
    ('blink_half_too_long', SHELL,
     '#define SHELL_CARET_BLINK_HALF 0.53',
     '#define SHELL_CARET_BLINK_HALF 0.80',
     CW, 'caret stays solid longer than half a second'),
    ('blink_parity_inverted', SHELL,
     '        shell->caret_blink_on = (phase % 2 == 0) ? 1 : 0;',
     '        shell->caret_blink_on = (phase % 2 == 0) ? 0 : 1;',
     CW, 'caret starts in the dark half'),
    ('blink_reset_epoch_lost', SHELL,
     '        shell->caret_blink_epoch = now;\n        shell->caret_blink_on = 1;',
     '        shell->caret_blink_on = 1;\n        (void)now;',
     CW, 'activity turns the caret on but does not restart its cycle'),
    ('blink_state_ignored', SHELL,
     '        shell->caret_blink_ready || ',
     '        shell->caret_blink_ready || shell->caret_blink_doc == doc || ',
     CW, 'placeholder'),
    ('paint_caret_always', SHELL,
     '    if (!shell->caret_blink_on) return;',
     '    (void)0;',
     CW, 'rendered view draws the caret in its dark half'),
    ('editor_caret_always', SHELL,
     '    p->shell->editor.caret_visible = p->shell->caret_blink_on ? 1 : 0;',
     '    p->shell->editor.caret_visible = 1;',
     CW, 'source view draws the caret in its dark half'),
    ('blink_no_wakeup', SHELL,
     '    cui_request_wakeup(ctx, (float)rem);',
     '    (void)rem;',
     CW, 'idle blink never schedules the frame at its next toggle'),
]
# drop the deliberately malformed placeholder entry
MUTATIONS = [m for m in MUTATIONS if m[0] != 'blink_state_ignored']

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
