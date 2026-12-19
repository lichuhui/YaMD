"""Mutations for round 133: shared zlib writer and PDF page-content
compression (TC-IO-041), paginated image export and app multi-file output
(TC-IO-042), plus PNG quality routing through the shared writer (TC-IO-007)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

ZLIB = "src/core/zlib.c"
PNG = "src/core/png.c"
PDF = "src/service/pdf.c"
IMG = "src/service/image_export.c"
APP = "src/shell/app.c"
FILES = [ZLIB, PNG, PDF, IMG, APP]
C7 = "TC-IO-007"
C40 = "TC-IO-040"
C41 = "TC-IO-041"
C42 = "TC-IO-042"

MUTATIONS = [
    # ---- shared zlib stream (core/zlib.c) ----
    ('z_fixed_header', ZLIB,
     r'''    zout_u8(out, 0x78);
    zout_u8(out, 0x9C);''',
     r'''    zout_u8(out, 0x79);
    zout_u8(out, 0x9C);''',
     C41, 'fixed-Huffman zlib header no longer starts with 0x78'),
    ('z_stored_header', ZLIB,
     r'''    zout_u8(out, 0x78);
    zout_u8(out, 0x01);''',
     r'''    zout_u8(out, 0x79);
    zout_u8(out, 0x01);''',
     C7, 'stored-block zlib header no longer starts with 0x78'),
    ('z_stored_nlen', ZLIB,
     r'''        nlen = (unsigned)(~chunk) & 0xFFFFu;''',
     r'''        nlen = (unsigned)(~chunk + 1u) & 0xFFFFu;''',
     C7, 'stored block one-complement length is wrong'),
    ('z_stored_len_swap', ZLIB,
     r'''        zout_u8(out, (unsigned)(chunk & 0xFFu));
        zout_u8(out, (unsigned)((chunk >> 8) & 0xFFu));''',
     r'''        zout_u8(out, (unsigned)((chunk >> 8) & 0xFFu));
        zout_u8(out, (unsigned)(chunk & 0xFFu));''',
     C7, 'stored block LEN bytes are swapped'),
    ('z_fixed_block_bits', ZLIB,
     r'''    zbits_put(&w, 3u, 3);''',
     r'''    zbits_put(&w, 2u, 3);''',
     C41, 'fixed-Huffman block header loses its final bit'),
    ('z_fixed_literal_code', ZLIB,
     r'''        code = 0x30u + (unsigned)sym;''',
     r'''        code = 0x31u + (unsigned)sym;''',
     C41, 'fixed-Huffman literal codes are shifted'),
    ('z_len_symbol', ZLIB,
     r'''            zlib_put_fixed(&w, 257 + i);''',
     r'''            zlib_put_fixed(&w, 258 + i);''',
     C41, 'match length symbol is off by one'),
    ('z_len_extra', ZLIB,
     r'''            zbits_put(&w, (unsigned)(best_len - k_len_base[i]), k_len_extra[i]);''',
     r'''            zbits_put(&w, (unsigned)(best_len - k_len_base[i] + 1), k_len_extra[i]);''',
     C41, 'match length extra bits are off by one'),
    ('z_dist_code_bits', ZLIB,
     r'''            zbits_put(&w, zlib_rev_bits((unsigned)j, 5), 5);''',
     r'''            zbits_put(&w, zlib_rev_bits((unsigned)j, 4), 4);''',
     C41, 'distance code is written with four bits'),
    ('z_dist_extra', ZLIB,
     r'''            zbits_put(&w, (unsigned)(best_dist - k_dist_base[j]), k_dist_extra[j]);''',
     r'''            zbits_put(&w, (unsigned)(best_dist - k_dist_base[j] + 1), k_dist_extra[j]);''',
     C41, 'match distance extra bits are off by one'),
    ('z_fixed_adler', ZLIB,
     r'''    zbits_flush(&w);
    zout_be32(out, adler);''',
     r'''    zbits_flush(&w);
    zout_be32(out, adler ^ 1u);''',
     C7, 'fixed-Huffman stream carries a wrong Adler-32'),
    ('z_adler_second_sum', ZLIB,
     r'''        b = (b + a) % 65521u;''',
     r'''        b = (b + a) % 65520u;''',
     C7, 'Adler-32 second sum uses a wrong modulus'),
    ('z_effort_dispatch', ZLIB,
     r'''    if (effort == 0)''',
     r'''    if (effort != 0)''',
     C41, 'effort dispatch swaps stored and fixed-Huffman paths'),
    # ---- PNG quality routing (core/png.c) ----
    ('png_quality_effort', PNG,
     r'''    ok = yamd_zlib_compress(raw, raw_len, quality > 50 ? quality : 0, &zdata, &zlen) == 0;''',
     r'''    ok = yamd_zlib_compress(raw, raw_len, 0, &zdata, &zlen) == 0;''',
     C7, 'PNG high quality no longer uses the compressed writer'),
    # ---- PDF page content compression (service/pdf.c) ----
    ('pdf_compress_threshold', PDF,
     r'''#define PDF_CONTENT_COMPRESS_MIN 256u''',
     r'''#define PDF_CONTENT_COMPRESS_MIN 4000000000u''',
     C41, 'PDF content streams are never considered for compression'),
    ('pdf_filter_name', PDF,
     r'''                filter = " /Filter /FlateDecode";''',
     r'''                filter = " /Filter /ASCIIHexDecode";''',
     C41, 'compressed stream is labelled with the wrong filter'),
    ('pdf_shrink_condition', PDF,
     r'''            if (packed_len + 16 < stream_len) {''',
     r'''            if (packed_len > stream_len) {''',
     C41, 'only streams that grow are adopted as compressed'),
    ('pdf_stream_pointer', PDF,
     r'''                stream = packed;
                stream_len = packed_len;''',
     r'''                stream = pg->content.data;
                stream_len = packed_len;''',
     C41, 'compressed length is paired with the raw stream bytes'),
    ('pdf_stream_length', PDF,
     r'''                stream = packed;
                stream_len = packed_len;''',
     r'''                stream = packed;
                stream_len = packed_len / 2;''',
     C41, 'compressed stream is written truncated to half length'),
    ('pdf_write_filter', PDF,
     r'''        if (!pdf_write_stream(&ctx->doc, pg->obj_content, stream, stream_len, filter)) {''',
     r'''        if (!pdf_write_stream(&ctx->doc, pg->obj_content, stream, stream_len, NULL)) {''',
     C41, 'FlateDecode filter is omitted from the content stream dictionary'),
    # ---- image export pagination (service/image_export.c) ----
    ('img_min_height_check', IMG,
     r'''    if (opt->max_height != 0 &&
        (opt->max_height < YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN ||
         opt->max_height > YAMD_IMAGE_EXPORT_MAX_HEIGHT)) {''',
     r'''    if (opt->max_height != 0 &&
        (opt->max_height > YAMD_IMAGE_EXPORT_MAX_HEIGHT ||
         opt->max_height < 1)) {''',
     C42, 'slice heights below the minimum are accepted'),
    ('img_max_height_limit', IMG,
     r'''    if (opt->max_height != 0 &&
        (opt->max_height < YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN ||
         opt->max_height > YAMD_IMAGE_EXPORT_MAX_HEIGHT)) {''',
     r'''    if (opt->max_height != 0 &&
        (opt->max_height < YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN ||
         opt->max_height > YAMD_IMAGE_EXPORT_MAX_HEIGHT + 1)) {''',
     C42, 'slice heights above the cap are accepted'),
    ('img_max_height_default', IMG,
     r'''    max_h = opt->max_height ? opt->max_height : YAMD_IMAGE_EXPORT_MAX_HEIGHT;''',
     r'''    max_h = YAMD_IMAGE_EXPORT_MAX_HEIGHT;''',
     C42, 'explicit slice height is ignored'),
    ('img_page_count_floor', IMG,
     r'''    page_count = (height + max_h - 1) / max_h;''',
     r'''    page_count = height / max_h;''',
     C42, 'page count rounds down and drops the last partial slice'),
    ('img_slice_top', IMG,
     r'''        int top = page_index * max_h;''',
     r'''        int top = 0;''',
     C42, 'every slice renders from the top of the document'),
    ('img_slice_clamp', IMG,
     r'''        if (ph > max_h) ph = max_h;''',
     r'''        if (ph > max_h) ph = max_h + 1;''',
     C42, 'first slices exceed the requested slice height'),
    ('img_origin_y', IMG,
     r'''        ropts.origin_y = (double)top;''',
     r'''        ropts.origin_y = 0.0;''',
     C42, 'slice render origin stays at the document top'),
    ('img_format_branch', IMG,
     r'''        if (opt->format == YAMD_IMAGE_FORMAT_JPEG) {
            if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)ph, opt->quality,''',
     r'''        if (opt->format != YAMD_IMAGE_FORMAT_JPEG) {
            if (yamd_jpeg_encode(canvas.pixels, (uint32_t)width, (uint32_t)ph, opt->quality,''',
     C42, 'PNG slices go through the JPEG encoder'),
    ('img_slice_encode_height', IMG,
     r'''        } else if (yamd_png_encode(canvas.pixels, (uint32_t)width, (uint32_t)ph, opt->quality,''',
     r'''        } else if (yamd_png_encode(canvas.pixels, (uint32_t)width, (uint32_t)width, opt->quality,''',
     C42, 'PNG slice encodes width rows instead of the slice height'),
    ('img_wrapper_multi', IMG,
     r'''    if (page_count != 1) {
        yamd_image_pages_free(pages, page_count);
        img_error(err, err_cap, "image is too tall");''',
     r'''    if (page_count < 1) {
        yamd_image_pages_free(pages, page_count);
        img_error(err, err_cap, "image is too tall");''',
     C42, 'single-buffer export returns the first page of a tall document'),
    ('img_pages_out_reset', IMG,
     r'''    *pages_out = pages;
    *page_count_out = page_count;''',
     r'''    *pages_out = NULL;
    *page_count_out = page_count;''',
     C42, 'page array is not returned to the caller'),
    ('img_page_path_single', IMG,
     r'''    if (count == 1) {
        if (dir_len + 1 > cap) return 0;''',
     r'''    if (count != 1) {
        if (dir_len + 1 > cap) return 0;''',
     C42, 'single-page path naming swaps the single and multi branches'),
    ('img_page_path_index', IMG,
     r'''    written = snprintf(out, cap, "%.*s%.*s-%d%s", (int)(base - path), path, (int)stem_len, base,
                       index + 1, ext);''',
     r'''    written = snprintf(out, cap, "%.*s%.*s-%d%s", (int)(base - path), path, (int)stem_len, base,
                       index, ext);''',
     C42, 'slice file indices start at zero'),
    ('img_page_path_ext', IMG,
     r'''    ext = dot ? dot : "";''',
     r'''    ext = "";''',
     C42, 'page file path drops the extension'),
    # ---- app image worker multi-file output (shell/app.c) ----
    ('app_slice_paths', APP,
     r'''            if (!yamd_image_page_path(job->path, pi, page_count, dest, sizeof dest)) {''',
     r'''            if (!yamd_image_page_path(job->path, 0, 1, dest, sizeof dest)) {''',
     C42, 'every slice is written to the unsuffixed picker path'),
    ('app_slice_loop', APP,
     r'''        for (pi = 0; pi < page_count; pi++) {
            char dest[1400];''',
     r'''        for (pi = 0; pi < page_count - 1; pi++) {
            char dest[1400];''',
     C42, 'the last slice is never written'),
    ('app_slice_name', APP,
     r'''                snprintf(job->name, sizeof job->name, "%s (+%d more)", b, page_count - 1);''',
     r'''                snprintf(job->name, sizeof job->name, "%s", b);''',
     C42, 'multi-slice completion message omits the extra count'),
    ('app_slice_data', APP,
     r'''            if (!yamd_export_write_file((const char *)pages[pi].data, pages[pi].len, dest,''',
     r'''            if (!yamd_export_write_file((const char *)pages[0].data, pages[0].len, dest,''',
     C42, 'every slice file receives the first slice bytes'),
    ('app_slice_message_gate', APP,
     r'''        if (page_count > 1) {
            char first[1400];''',
     r'''        if (page_count > 2) {
            char first[1400];''',
     C42, 'two-slice export does not rename the completion message'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
