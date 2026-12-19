"""Mutations for round 132: export performance gate (TC-IO-014) --
PDF emission caches/formatting/page lookup, image source-range export and
app selection capture for image exports (TC-IO-040)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

PDF = "src/service/pdf.c"
IMG = "src/service/image_export.c"
APP = "src/shell/app.c"
FILES = [PDF, IMG, APP]
C3 = "TC-IO-003"
C4 = "TC-IO-004"
C5 = "TC-IO-005"
C21 = "TC-IO-021"
C40 = "TC-IO-040"

MUTATIONS = [
    # ---- PDF fixed-point command formatting ----
    ('pdfb_digit_mod', PDF,
     r'''digits[k++] = (char)('0' + (int)(v % 10ull));''',
     r'''digits[k++] = (char)('0' + (int)(v % 9ull));''',
     C3, 'decimal integer digits are reduced modulo 9'),
    ('pdfb_decimal_point', PDF,
     r'''if (!pdf_b_puts(buf, cap, n, ".")) return 0;''',
     r'''if (!pdf_b_puts(buf, cap, n, ",")) return 0;''',
     C4, 'fixed-point decimal separator becomes a comma'),
    ('pdf_text_open', PDF,
     r'''if (!pdf_b_puts(tmp, sizeof tmp, &n, embedded ? "<" : "(")) return 0;''',
     r'''if (!pdf_b_puts(tmp, sizeof tmp, &n, embedded ? "(" : "<")) return 0;''',
     C4, 'embedded and literal text delimiters are swapped'),
    ('pdf_italic_matrix', PDF,
     r'''if (!pdf_b_puts(tmp, sizeof tmp, &n, "1 0 0.21 1 ") ||''',
     r'''if (!pdf_b_puts(tmp, sizeof tmp, &n, "1 0 0.12 1 ") ||''',
     C3, 'synthetic italic shear factor is wrong'),

    # ---- PDF glyph cache and font maps ----
    ('pdf_glyph_hex_low', PDF,
     r'''out[3] = (unsigned char)"0123456789ABCDEF"[gid & 15u];''',
     r'''out[3] = (unsigned char)"0123456789ABCDEF"[gid & 7u];''',
     C4, 'glyph id low nibble drops its high bit'),
    ('pdf_chunk_append_len', PDF,
     r'''        memcpy(chunk + chunk_len, e->out, e->out_len);
        chunk_len += e->out_len;''',
     r'''        memcpy(chunk + chunk_len, e->out, e->out_len);
        chunk_len += 0;''',
     C4, 'encoded glyph bytes are never flushed from the chunk'),
    ('pdf_run_final_font', PDF,
     r'''    if (cur_font >= 0 && (seg.len > 0 || chunk_len > 0)) {
        if (chunk_len > 0 && !yamd_md_buf_append(&seg, chunk, chunk_len)) {''',
     r'''    if (cur_font > 0 && (seg.len > 0 || chunk_len > 0)) {
        if (chunk_len > 0 && !yamd_md_buf_append(&seg, chunk, chunk_len)) {''',
     C4, 'the last run in the first embedded font is dropped'),
    ('pdf_page_ret_zero', PDF,
     r'''    return lo < ctx->page_count ? lo : ctx->page_count - 1;''',
     r'''    return 0;''',
     C5, 'every item is assigned to page zero'),
    ('pdf_line_lo_page', PDF,
     r'''double lo_y = it->y < it->y2 ? it->y : it->y2;''',
     r'''double lo_y = it->y > it->y2 ? it->y : it->y2;''',
     C21, 'line clipping starts from the wrong endpoint'),
    ('pdf_image_xrange', PDF,
     r'''int last = pdf_page_for(ctx, hi_y);''',
     r'''int last = pdf_page_for(ctx, hi_y - 1e12);''',
     C21, 'line clipping stops on its first page'),

    # ---- image export source range (TC-IO-040) ----
    ('img_range_equal_allowed', IMG,
     r'''if (rs >= re || re > len) {''',
     r'''if (rs > re || re > len) {''',
     C40, 'an empty image range is accepted'),
    ('img_range_error_text', IMG,
     r'''img_error(err, err_cap, "invalid image range");''',
     r'''img_error(err, err_cap, "invalid range");''',
     C40, 'invalid image range reports the wrong error'),
    ('img_range_guard_and', IMG,
     r'''if (opt->range_start != 0 || opt->range_end != 0) {''',
     r'''if (opt->range_start != 0 && opt->range_end != 0) {''',
     C40, 'a range starting at byte zero is ignored'),
    ('img_range_line_start', IMG,
     r'''while (rs > 0 && markdown[rs - 1] != '\n') rs--;''',
     r'''while (rs > 0 && markdown[rs - 1] == '\r') rs--;''',
     C40, 'the range start is not expanded to the line start'),
    ('img_range_line_end', IMG,
     r'''while (re < len && markdown[re] != '\n') re++;''',
     r'''while (re < len && markdown[re] == '\r') re++;''',
     C40, 'the range end is not expanded past the line'),
    ('img_range_slice', IMG,
     r'''markdown += rs;
        len = re - rs;''',
     r'''markdown += rs + 1;
        len = re - rs - 1;''',
     C40, 'the slice starts one byte after the line start'),

    # ---- app selection capture for image exports (TC-040) ----
    ('app_range_format', APP,
     r'''if (o->format == YAMD_EXPORT_IMAGE && app->shell.view.sel_end > app->shell.view.sel_start &&''',
     r'''if (o->format == YAMD_EXPORT_HTML && app->shell.view.sel_end > app->shell.view.sel_start &&''',
     C40, 'selection is captured for HTML instead of image export'),
    ('app_range_start', APP,
     r'''job->range_start = app->shell.view.sel_start;''',
     r'''job->range_start = 0;''',
     C40, 'captured selection start is zeroed'),
    ('app_range_end', APP,
     r'''job->range_end = app->shell.view.sel_end;''',
     r'''job->range_end = job->range_start;''',
     C40, 'captured selection end equals its start'),
    ('app_worker_range_start', APP,
     r'''io.range_start = job->range_start;''',
     r'''io.range_start = 0;''',
     C40, 'worker drops the image range start'),
    ('app_worker_range_end', APP,
     r'''io.range_end = job->range_end;''',
     r'''io.range_end = 0;''',
     C40, 'worker drops the image range end'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
