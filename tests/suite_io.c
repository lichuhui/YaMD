/* Import/export cases (docs/06 §6.5.10): TC-IO-001 HTML export covers every
 * block type, the complete document shell, optional theme CSS, outline,
 * head/body additions and image embedding; TC-IO-002 proves document content
 * is escaped and never becomes executable, unsafe URL schemes are neutralised,
 * and the file writer is atomic. */
#include "test.h"

#include "core/font_chain.h"
#include "service/image_jpeg.h"
#include "core/font_file.h"
#include "core/canvas.h"
#include "core/md.h"
#include "core/inflate.h"
#include "core/lazy.h"
#include "core/png.h"
#include "core/zip.h"
#include "font_fixture.h"
#include "png_fixture.h"
#include "service/export_docx.h"
#include "service/export_epub.h"
#include "service/export_external.h"
#include "service/import.h"
#include "service/import_docx.h"
#include "service/import_epub.h"
#include "service/import_html.h"
#include "service/import_latex.h"
#include "service/import_mediawiki.h"
#include "service/import_opml.h"
#include "service/export_latex.h"
#include "service/export_mediawiki.h"
#include "service/export_odt.h"
#include "service/export_rtf.h"
#include "service/file.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/image_jpeg.h"
#include "service/image_manage.h"
#include "service/io.h"
#include "service/pdf.h"
#include "service/theme.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "support/clock.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define io_mkdir_one(path) _mkdir(path)
#else
#  include <sys/stat.h>
#  define io_mkdir_one(path) mkdir((path), 0700)
#endif

static int io_write_bytes(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");
    size_t wrote;
    if (!f) return 0;
    wrote = len ? fwrite(data, 1, len, f) : 0;
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

static char *io_read_bytes(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    long n;
    char *buf;
    size_t got;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    got = n ? fread(buf, 1, (size_t)n, f) : 0;
    fclose(f);
    if (got != (size_t)n) {
        free(buf);
        return NULL;
    }
    buf[got] = '\0';
    if (len) *len = got;
    return buf;
}

static void io_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void io_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) io_frame(app, ui);
}

static void io_key(yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    cui_input_key(ctx, key, false, 0);
}

static void io_key_mods(yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    cui_input_key(ctx, key, false, mods);
}

static void io_release_mods(yamd_ui *ui) {
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_NONE, false, 0);
}

static void io_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    io_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    io_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    io_frame_n(app, ui, 2);
}

static cui_rect io_picker_rect(yamd_ui *ui, const char *picker, const char *title,
                               const char *id_str, unsigned xor_mask) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, picker);
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ (cui_id)xor_mask);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* Locates a control inside the Export dialog (title "Export", scope "export"):
 * buttons by label (xor 0), switches by label with CUI's switch salt, inputs by
 * their explicit id string. */
static cui_rect io_export_rect(yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Export") ^ 0xD1A106u));
    cui_push_id(ctx, "export");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ (cui_id)xor_salt);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static int io_export_click(yamd_app *app, yamd_ui *ui, const char *label) {
    cui_rect r = io_export_rect(ui, label, 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    return 1;
}

static int io_export_toggle(yamd_app *app, yamd_ui *ui, const char *label) {
    cui_rect r = io_export_rect(ui, label, 0x5D17C002u);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    return 1;
}

static int io_export_input(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = io_export_rect(ui, id_str, 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(ctx, text);
    io_frame_n(app, ui, 2);
    return 1;
}

/* Types `name` into the export save picker's name field and presses Enter
 * without waiting for the background export to finish. */
static int io_picker_enter(yamd_app *app, yamd_ui *ui, const char *name) {
    cui_rect r = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(yamd_ui_ctx(ui), name);
    io_frame_n(app, ui, 2);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(app, ui, 2);
    return 1;
}

/* Types `name` into the named export picker and presses Enter, without
 * waiting for any background job (the external command first shows its
 * confirmation dialog). */
static int io_picker_type_title(yamd_app *app, yamd_ui *ui, const char *title,
                                const char *name) {
    cui_rect r = io_picker_rect(ui, "export-picker", title, "name", 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(yamd_ui_ctx(ui), name);
    io_frame_n(app, ui, 2);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(app, ui, 2);
    return 1;
}

/* Types `name` into the export save picker with the given title, presses
 * Enter and waits for the background export result. */
static int io_picker_save_title(yamd_app *app, yamd_ui *ui, const char *title,
                                const char *name) {
    cui_rect r = io_picker_rect(ui, "export-picker", title, "name", 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(yamd_ui_ctx(ui), name);
    io_frame_n(app, ui, 2);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(app, ui, 2);
    yamd_app_flush_export(app);
    io_frame_n(app, ui, 2);
    return 1;
}

/* Types `name` into the HTML export save picker, presses Enter and waits for
 * the background export result. */
static int io_picker_save(yamd_app *app, yamd_ui *ui, const char *name) {
    return io_picker_save_title(app, ui, "Export HTML", name);
}

/* Clears an input inside the Export dialog. */
static int io_export_clear_input(yamd_app *app, yamd_ui *ui, const char *id_str) {
    cui_rect r = io_export_rect(ui, id_str, 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    io_key(ui, CUI_KEY_BACKSPACE);
    io_frame_n(app, ui, 2);
    return 1;
}

/* A control inside the Preferences dialog (title "Preferences", scope
 * "preferences"). */
static cui_rect io_pref_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* A button (by label) inside a modal dialog identified by its title. */
static cui_rect io_dialog_rect(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    return r;
}

static int io_file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static cui_rect io_pref_rect(yamd_ui *ui, const char *id_str);
static int io_pref_input(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = io_pref_rect(ui, id_str);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(ctx, text);
    io_frame_n(app, ui, 2);
    return 1;
}

/* The status bar's named item (e.g. "Cancel export") while a job runs. */
static cui_rect io_status_item_rect(yamd_ui *ui, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, "status");
    r = cui_get_rect(ctx, cui_make_id(ctx, label));
    cui_pop_id(ctx);
    return r;
}

/* A blocking export gate: the worker sets `started` and spins until the test
 * sets `release` (or returns cancel when `cancel` is set). */
typedef struct io_export_gate {
    volatile int started;
    volatile int release;
    volatile int cancel;
    volatile int calls;
} io_export_gate;

static void io_spin_wait(volatile int *flag) {
    double deadline = yamd_clock_system() + 5.0;
    while (!*flag && yamd_clock_system() < deadline) {
    }
}

/* A cancel callback that lets the first poll pass and cancels the second
 * (after the temporary file was written). */
static int io_cancel_second(void *user) {
    int *calls = (int *)user;
    (*calls)++;
    return *calls >= 2;
}

static int io_export_gate_fn(void *user) {
    io_export_gate *g = (io_export_gate *)user;
    g->calls++;
    g->started = 1;
    if (g->cancel) return 1;
    while (!g->release) {
    }
    return 0;
}

static int io_has(const char *hay, const char *needle) {
    return hay && needle && strstr(hay, needle) != NULL;
}


/* ---- PDF inspection helpers (TC-IO-003..006) ----------------------------- */

#define IO_PDF_MAX_OBJS 256

typedef struct io_pdf {
    unsigned char *data;
    size_t len;
    unsigned long offsets[IO_PDF_MAX_OBJS];
    int count;
    unsigned long xref_off;
    /* Per-object payloads with FlateDecode streams inflated so the helpers
     * can inspect the logical operators whatever the on-disk filter is. */
    unsigned char *objs[IO_PDF_MAX_OBJS];
    size_t obj_lens[IO_PDF_MAX_OBJS];
    unsigned char *logical;
    size_t logical_len;
} io_pdf;

static size_t io_mem_find(const unsigned char *data, size_t len, const char *needle, size_t from) {
    size_t n = strlen(needle), i;
    if (!data || n == 0 || len < n) return (size_t)-1;
    for (i = from; i + n <= len; i++) {
        if (memcmp(data + i, needle, n) == 0) return i;
    }
    return (size_t)-1;
}

static void io_pdf_free(io_pdf *pdf) {
    int i;
    if (!pdf) return;
    for (i = 0; i < IO_PDF_MAX_OBJS; i++) free(pdf->objs[i]);
    free(pdf->logical);
    pdf->logical = NULL;
    pdf->logical_len = 0;
    free(pdf->data);
    pdf->data = NULL;
    pdf->len = 0;
    pdf->count = 0;
}

/* Copies one object payload, inflating a /Filter /FlateDecode stream in
 * place when present (the stream payload is replaced by its decoded bytes;
 * the surrounding dictionary and endstream stay). */
static int io_pdf_decode_obj(const unsigned char *raw, size_t len, unsigned char **out,
                             size_t *out_len) {
    size_t sp, fl, lp, data_st, n = 0, tail, total, i;
    unsigned char *dec = NULL;
    size_t dec_len = 0;
    *out = NULL;
    *out_len = 0;
    sp = io_mem_find(raw, len, "\nstream\n", 0);
    if (sp != (size_t)-1) {
        fl = io_mem_find(raw, sp, "/Filter /FlateDecode", 0);
        lp = io_mem_find(raw, sp, "/Length ", 0);
        if (fl != (size_t)-1 && lp != (size_t)-1) {
            size_t p = lp + 8;
            while (p < sp && raw[p] >= '0' && raw[p] <= '9') {
                n = n * 10 + (size_t)(raw[p] - '0');
                p++;
            }
            data_st = sp + 8;
            if (n >= 6 && data_st + n <= len && raw[data_st] == 0x78 &&
                yamd_inflate_raw(raw + data_st + 2, n - 2, &dec, &dec_len)) {
                tail = len - (data_st + n);
                total = data_st + dec_len + tail;
                *out = (unsigned char *)malloc(total + 1);
                if (*out) {
                    memcpy(*out, raw, data_st);
                    memcpy(*out + data_st, dec, dec_len);
                    memcpy(*out + data_st + dec_len, raw + data_st + n, tail);
                    (*out)[total] = '\0';
                    *out_len = total;
                }
                free(dec);
                return *out != NULL;
            }
            free(dec);
        }
    }
    *out = (unsigned char *)malloc(len + 1);
    if (!*out) return 0;
    for (i = 0; i < len; i++) (*out)[i] = raw[i];
    (*out)[len] = '\0';
    *out_len = len;
    return 1;
}

/* Parses the header, the classic xref table and the trailer offsets. */
static int io_pdf_load(io_pdf *pdf, const unsigned char *data, size_t len) {
    size_t pos, x;
    int i;
    memset(pdf, 0, sizeof *pdf);
    if (!data || len < 20) return 0;
    if (memcmp(data, "%PDF-1.", 7) != 0) return 0;
    pos = io_mem_find(data, len, "startxref\n", 0);
    if (pos == (size_t)-1) return 0;
    pos += 10;
    pdf->xref_off = (unsigned long)strtoul((const char *)data + pos, NULL, 10);
    x = (size_t)pdf->xref_off;
    if (x >= len || memcmp(data + x, "xref\n0 ", 7) != 0) return 0;
    pdf->count = (int)strtol((const char *)data + x + 7, NULL, 10) - 1;
    if (pdf->count <= 0 || pdf->count >= IO_PDF_MAX_OBJS) return 0;
    pos = x + 7;
    while (pos < len && data[pos] != '\n') pos++;
    if (pos >= len) return 0;
    pos++;
    if (pos + 20 > len) return 0;
    pos += 20; /* free entry 0 */
    for (i = 1; i <= pdf->count; i++) {
        char tmp[11];
        if (pos + 20 > len) return 0;
        memcpy(tmp, data + pos, 10);
        tmp[10] = '\0';
        pdf->offsets[i] = (unsigned long)strtoul(tmp, NULL, 10);
        if (data[pos + 17] != 'n') return 0;
        pos += 20;
    }
    pdf->data = (unsigned char *)malloc(len + 1);
    if (!pdf->data) return 0;
    memcpy(pdf->data, data, len);
    pdf->data[len] = '\0';
    pdf->len = len;
    {
        size_t total = len;
        for (i = 1; i <= pdf->count; i++) {
            size_t start = (size_t)pdf->offsets[i], end;
            char header[32];
            int hn = snprintf(header, sizeof header, "%d 0 obj\n", i);
            if (start + (size_t)hn > len) {
                io_pdf_free(pdf);
                return 0;
            }
            start += (size_t)hn;
            end = i < pdf->count ? (size_t)pdf->offsets[i + 1] : (size_t)pdf->xref_off;
            if (end > len) end = len;
            if (end > start && end - start >= 8 &&
                memcmp(pdf->data + end - 8, "\nendobj\n", 8) == 0)
                end -= 8;
            if (end < start ||
                !io_pdf_decode_obj(pdf->data + start, end - start, &pdf->objs[i],
                                   &pdf->obj_lens[i])) {
                io_pdf_free(pdf);
                return 0;
            }
            total = total - (end - start) + pdf->obj_lens[i];
        }
        pdf->logical = (unsigned char *)malloc(total + 1);
        if (!pdf->logical) {
            io_pdf_free(pdf);
            return 0;
        }
        {
            size_t at = 0, prev = 0;
            for (i = 1; i <= pdf->count; i++) {
                size_t start = (size_t)pdf->offsets[i], end;
                char header[32];
                int hn = snprintf(header, sizeof header, "%d 0 obj\n", i);
                start += (size_t)hn;
                end = i < pdf->count ? (size_t)pdf->offsets[i + 1] : (size_t)pdf->xref_off;
                if (end > len) end = len;
                if (end > start && end - start >= 8 &&
                    memcmp(pdf->data + end - 8, "\nendobj\n", 8) == 0)
                    end -= 8;
                memcpy(pdf->logical + at, pdf->data + prev, start - prev);
                at += start - prev;
                memcpy(pdf->logical + at, pdf->objs[i], pdf->obj_lens[i]);
                at += pdf->obj_lens[i];
                prev = end;
            }
            memcpy(pdf->logical + at, pdf->data + prev, len - prev);
            at += len - prev;
            pdf->logical[at] = '\0';
            pdf->logical_len = at;
        }
    }
    return 1;
}

/* Payload of object `id`: between "id 0 obj\n" and the next object's offset. */
static const unsigned char *io_pdf_obj(const io_pdf *pdf, int id, size_t *out_len) {
    if (id <= 0 || id > pdf->count || !pdf->objs[id]) return NULL;
    if (out_len) *out_len = pdf->obj_lens[id];
    return pdf->objs[id];
}

static char *io_pdf_obj_str(const io_pdf *pdf, int id) {
    size_t len = 0;
    const unsigned char *p = io_pdf_obj(pdf, id, &len);
    char *s;
    if (!p) return NULL;
    s = (char *)malloc(len + 1);
    if (!s) return NULL;
    memcpy(s, p, len);
    s[len] = '\0';
    return s;
}

static int io_pdf_obj_has(const io_pdf *pdf, int id, const char *needle) {
    size_t len = 0;
    const unsigned char *p = io_pdf_obj(pdf, id, &len);
    if (!p) return 0;
    return io_mem_find(p, len, needle, 0) != (size_t)-1;
}

static int io_pdf_find_obj(const io_pdf *pdf, const char *needle) {
    int i;
    for (i = 1; i <= pdf->count; i++) {
        if (io_pdf_obj_has(pdf, i, needle)) return i;
    }
    return 0;
}

static int io_pdf_page_ids(const io_pdf *pdf, int *ids, int cap) {
    int pages = io_pdf_find_obj(pdf, "/Type /Pages");
    char *s;
    char *p;
    int n = 0;
    if (!pages) return 0;
    s = io_pdf_obj_str(pdf, pages);
    if (!s) return 0;
    p = strstr(s, "/Kids [");
    if (!p) {
        free(s);
        return 0;
    }
    p += 7;
    while (*p && *p != ']' && n < cap) {
        char *end = NULL;
        long id;
        while (*p == ' ') p++;
        if (*p == ']' || !*p) break;
        id = strtol(p, &end, 10);
        if (end == p) break;
        p = end;
        while (*p == ' ') p++;
        if (strncmp(p, "0 R", 3) != 0) break;
        p += 3;
        ids[n++] = (int)id;
    }
    free(s);
    return n;
}

static int io_pdf_page_count(const io_pdf *pdf) {
    int ids[64];
    return io_pdf_page_ids(pdf, ids, 64);
}

static int io_pdf_has(const io_pdf *pdf, const char *needle) {
    return io_mem_find(pdf->logical, pdf->logical_len, needle, 0) != (size_t)-1;
}

/* Minimum text-matrix y among normal text runs in the PDF, for page-bounds
 * checks. Returns 0 when no normal text matrix is found. */
static int io_pdf_min_text_y(const io_pdf *pdf, double *out_min) {
    size_t at = 0;
    int found = 0;
    double min_y = 1.0e30;
    if (!pdf || !out_min) return 0;
    while (at + 8 <= pdf->logical_len) {
        size_t hit = io_mem_find(pdf->logical, pdf->logical_len, "1 0 0 1 ", at);
        char buf[128];
        size_t n;
        double x = 0.0, y = 0.0;
        if (hit == (size_t)-1) break;
        n = pdf->logical_len - hit;
        if (n > sizeof buf - 1) n = sizeof buf - 1;
        memcpy(buf, pdf->logical + hit, n);
        buf[n] = '\0';
        if (sscanf(buf, "1 0 0 1 %lf %lf Tm", &x, &y) == 2) {
            if (y < min_y) min_y = y;
            found = 1;
        }
        at = hit + 8;
    }
    if (found) *out_min = min_y;
    return found;
}

static int io_pdf_count(const io_pdf *pdf, const char *needle) {
    size_t at = 0, n = strlen(needle);
    int count = 0;
    if (!pdf || !needle || n == 0) return 0;
    while (at + n <= pdf->logical_len) {
        size_t hit = io_mem_find(pdf->logical, pdf->logical_len, needle, at);
        if (hit == (size_t)-1) break;
        count++;
        at = hit + n;
    }
    return count;
}

/* Content stream of one page, borrowed from `pdf`. */
static int io_pdf_page_content(const io_pdf *pdf, int page_index, const char **out,
                               size_t *out_len) {
    int ids[64];
    int pages = io_pdf_page_ids(pdf, ids, 64);
    char *dict;
    int content = 0;
    const unsigned char *cp;
    size_t clen = 0, st;
    if (!pdf || !out || !out_len || page_index < 0 || page_index >= pages) return 0;
    dict = io_pdf_obj_str(pdf, ids[page_index]);
    if (!dict) return 0;
    {
        char *q = strstr(dict, "/Contents ");
        if (q) content = (int)strtol(q + 10, NULL, 10);
    }
    free(dict);
    if (!content) return 0;
    cp = io_pdf_obj(pdf, content, &clen);
    if (!cp) return 0;
    st = io_mem_find(cp, clen, "\nstream\n", 0);
    if (st == (size_t)-1) return 0;
    st += 8;
    *out = (const char *)(cp + st);
    *out_len = clen - st;
    return 1;
}

static int io_pdf_page_count_str(const io_pdf *pdf, int page_index, const char *needle) {
    const char *p = NULL;
    size_t len = 0, at = 0, n;
    int count = 0;
    if (!needle || !io_pdf_page_content(pdf, page_index, &p, &len)) return 0;
    n = strlen(needle);
    if (n == 0) return 0;
    while (at + n <= len) {
        size_t hit = io_mem_find((const unsigned char *)p, len, needle, at);
        if (hit == (size_t)-1) break;
        count++;
        at = hit + n;
    }
    return count;
}

/* One ToUnicode mapping entry. */
typedef struct io_pdf_map {
    unsigned gid;
    char utf8[8];
} io_pdf_map;

typedef struct io_pdf_font_res {
    int res_no;
    int obj;
    io_pdf_map map[64];
    int map_count;
    int has_map;
} io_pdf_font_res;

static int io_hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void io_utf16_to_utf8(unsigned cp, char out[8], size_t *used) {
    *used = 0;
    if (cp < 0x80) {
        out[(*used)++] = (char)cp;
    } else if (cp < 0x800) {
        out[(*used)++] = (char)(0xC0 | (cp >> 6));
        out[(*used)++] = (char)(0x80 | (cp & 0x3F));
    } else {
        out[(*used)++] = (char)(0xE0 | (cp >> 12));
        out[(*used)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[(*used)++] = (char)(0x80 | (cp & 0x3F));
    }
    out[*used] = '\0';
}

/* Parses the ToUnicode stream of font object `font_obj` into `res`. */
static void io_pdf_load_cmap(const io_pdf *pdf, io_pdf_font_res *res) {
    char *dict = io_pdf_obj_str(pdf, res->obj);
    int tu = 0;
    size_t len = 0;
    const unsigned char *p;
    size_t at = 0;
    if (!dict) return;
    {
        char *q = strstr(dict, "/ToUnicode ");
        if (q) tu = (int)strtol(q + 11, NULL, 10);
    }
    free(dict);
    if (!tu) return;
    p = io_pdf_obj(pdf, tu, &len);
    if (!p) return;
    res->has_map = 1;
    while (at < len && res->map_count < 64) {
        size_t b = io_mem_find(p, len, "beginbfchar", at);
        size_t e;
        if (b == (size_t)-1) break;
        e = io_mem_find(p, len, "endbfchar", b);
        if (e == (size_t)-1) break;
        {
            size_t i = b + 11;
            while (i < e && res->map_count < 64) {
                size_t open1, close1, open2, close2;
                unsigned gid = 0, cp = 0;
                int k;
                while (i < e && p[i] != '<') i++;
                if (i >= e) break;
                open1 = i++;
                close1 = io_mem_find(p + i, e - i, ">", 0);
                if (close1 == (size_t)-1) break;
                close1 += i;
                for (k = 0; k < 4 && (size_t)k < close1 - open1 - 1; k++) {
                    int h = io_hexval(p[open1 + 1 + (size_t)k]);
                    if (h < 0) break;
                    gid = (gid << 4) | (unsigned)h;
                }
                i = close1 + 1;
                open2 = io_mem_find(p + i, e - i, "<", 0);
                if (open2 == (size_t)-1) break;
                open2 += i;
                i = open2 + 1;
                close2 = io_mem_find(p + i, e - i, ">", 0);
                if (close2 == (size_t)-1) break;
                close2 += i;
                for (k = 0; k < 4 && (size_t)k < close2 - open2 - 1; k++) {
                    int h = io_hexval(p[open2 + 1 + (size_t)k]);
                    if (h < 0) break;
                    cp = (cp << 4) | (unsigned)h;
                }
                res->map[res->map_count].gid = gid;
                {
                    size_t used = 0;
                    io_utf16_to_utf8(cp, res->map[res->map_count].utf8, &used);
                }
                res->map_count++;
                i = close2 + 1;
            }
        }
        at = e + 9;
    }
}

static void io_pdf_load_fonts(const io_pdf *pdf, int resources, io_pdf_font_res *fonts, int *count,
                              int cap) {
    char *dict = io_pdf_obj_str(pdf, resources);
    char *p;
    *count = 0;
    if (!dict) return;
    p = strstr(dict, "/Font <<");
    if (!p) {
        free(dict);
        return;
    }
    p += 8;
    while (*p && *p != '>' && *count < cap) {
        while (*p && *p != '/' && *p != '>') p++;
        if (*p != '/') break;
        if (p[1] == 'F') {
            char *end = NULL;
            long res_no = strtol(p + 2, &end, 10);
            long obj;
            while (*end == ' ') end++;
            obj = strtol(end, &end, 10);
            while (*end == ' ') end++;
            if (strncmp(end, "0 R", 3) == 0) {
                fonts[*count].res_no = (int)res_no;
                fonts[*count].obj = (int)obj;
                fonts[*count].map_count = 0;
                fonts[*count].has_map = 0;
                io_pdf_load_cmap(pdf, &fonts[*count]);
                (*count)++;
                p = end + 3;
                continue;
            }
        }
        p++;
    }
    free(dict);
}

/* Extracts the text drawn by page `page_index`, one line per Tj operation. */
static int io_pdf_page_text(const io_pdf *pdf, int page_index, char *out, size_t cap) {
    int ids[64];
    int pages = io_pdf_page_ids(pdf, ids, 64);
    char *page_dict;
    int content = 0, resources = 0;
    const unsigned char *cp;
    size_t clen = 0;
    io_pdf_font_res fonts[16];
    int font_count = 0;
    size_t at = 0, used = 0;
    int cur_font = 0;

    if (page_index < 0 || page_index >= pages || cap == 0 || !out) return 0;
    out[0] = '\0';
    page_dict = io_pdf_obj_str(pdf, ids[page_index]);
    if (!page_dict) return 0;
    {
        char *q = strstr(page_dict, "/Contents ");
        if (q) content = (int)strtol(q + 10, NULL, 10);
        q = strstr(page_dict, "/Resources ");
        if (q) resources = (int)strtol(q + 11, NULL, 10);
    }
    free(page_dict);
    if (!content || !resources) return 0;
    cp = io_pdf_obj(pdf, content, &clen);
    if (!cp) return 0;
    {
        size_t st = io_mem_find(cp, clen, "\nstream\n", 0);
        if (st == (size_t)-1) return 0;
        st += 8;
        cp += st;
        clen -= st;
    }
    io_pdf_load_fonts(pdf, resources, fonts, &font_count, 16);
    while (at < clen) {
        unsigned char c = cp[at];
        if (c == '/' && at + 2 < clen && cp[at + 1] == 'F' && cp[at + 2] >= '0' &&
            cp[at + 2] <= '9') {
            cur_font = 0;
            at += 2;
            while (at < clen && cp[at] >= '0' && cp[at] <= '9') {
                cur_font = cur_font * 10 + (cp[at] - '0');
                at++;
            }
            continue;
        }
        if (c == '<' && !(at + 1 < clen && cp[at + 1] == '<')) {
            size_t close = io_mem_find(cp + at + 1, clen - at - 1, ">", 0);
            if (close == (size_t)-1) break;
            close += at + 1;
            {
                size_t k = at + 1;
                int fi, j;
                int found_font = -1;
                for (fi = 0; fi < font_count; fi++) {
                    if (fonts[fi].res_no == cur_font) found_font = fi;
                }
                while (k + 4 <= close) {
                    unsigned gid = 0;
                    int h;
                    for (j = 0; j < 4; j++) {
                        h = io_hexval(cp[k + (size_t)j]);
                        if (h < 0) break;
                        gid = (gid << 4) | (unsigned)h;
                    }
                    k += 4;
                    if (found_font >= 0 && fonts[found_font].has_map) {
                        for (j = 0; j < fonts[found_font].map_count; j++) {
                            if (fonts[found_font].map[j].gid == gid) {
                                const char *u = fonts[found_font].map[j].utf8;
                                size_t ul = strlen(u);
                                if (used + ul + 1 < cap) {
                                    memcpy(out + used, u, ul);
                                    used += ul;
                                }
                                break;
                            }
                        }
                    }
                }
            }
            at = close + 1;
            {
                size_t t = at;
                while (t < clen && cp[t] == ' ') t++;
                if (t + 2 <= clen && cp[t] == 'T' && cp[t + 1] == 'j') {
                    if (used + 1 < cap) out[used++] = '\n';
                    at = t + 2;
                }
            }
            out[used] = '\0';
            continue;
        }
        if (c == '(') {
            size_t k = at + 1;
            int closed = 0;
            while (k < clen) {
                if (cp[k] == '\\' && k + 1 < clen) {
                    if (k + 3 < clen && cp[k + 1] >= '0' && cp[k + 1] <= '7') {
                        unsigned v = (unsigned)(cp[k + 1] - '0') * 64u +
                                     (unsigned)(cp[k + 2] - '0') * 8u +
                                     (unsigned)(cp[k + 3] - '0');
                        if (used + 1 < cap) out[used++] = (char)v;
                        k += 4;
                        continue;
                    }
                    if (used + 1 < cap) out[used++] = cp[k + 1];
                    k += 2;
                    continue;
                }
                if (cp[k] == ')') {
                    closed = 1;
                    break;
                }
                if (used + 1 < cap) out[used++] = cp[k];
                k++;
            }
            if (closed) {
                at = k + 1;
                {
                    size_t t = at;
                    while (t < clen && cp[t] == ' ') t++;
                    if (t + 2 <= clen && cp[t] == 'T' && cp[t + 1] == 'j') {
                        if (used + 1 < cap) out[used++] = '\n';
                        at = t + 2;
                    }
                }
                out[used] = '\0';
                continue;
            }
        }
        at++;
    }
    out[used] = '\0';
    return 1;
}

/* A tiny TrueType face for PDF text: every needed ASCII letter plus space. */
static const font_fixture_glyph k_pdf_glyphs[] = {
    {0, 1024, FONT_FIXTURE_EMPTY}, {' ', 256, FONT_FIXTURE_EMPTY},
    {'A', 512, FONT_FIXTURE_BOX},  {'B', 512, FONT_FIXTURE_HOLE},
    {'C', 512, FONT_FIXTURE_TRIANGLE}, {'D', 256, FONT_FIXTURE_BOX},
    {'F', 512, FONT_FIXTURE_BOX},  {'H', 512, FONT_FIXTURE_BOX},
    {'P', 512, FONT_FIXTURE_BOX},  {'e', 512, FONT_FIXTURE_BOX},
    {'l', 256, FONT_FIXTURE_BOX},  {'o', 512, FONT_FIXTURE_BOX},
};

static yamd_face *io_pdf_make_face(void) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    if (font_fixture_build("YaMD PDF", k_pdf_glyphs,
                           (int)(sizeof k_pdf_glyphs / sizeof k_pdf_glyphs[0]), 0, &bytes,
                           &len) != 0)
        return NULL;
    if (yamd_face_load_memory(bytes, len, &face, NULL) != 0) face = NULL;
    free(bytes);
    return face;
}

static int io_pdf_test_cancel(void *user) {
    int *calls = (int *)user;
    (*calls)++;
    return *calls >= 1;
}

static int io_pdf_count_cancel(void *user) {
    int *calls = (int *)user;
    (*calls)++;
    return *calls >= 2;
}

static int io_pdf_count_cancel4(void *user) {
    int *calls = (int *)user;
    (*calls)++;
    return *calls >= 4;
}

static int io_has_ci(const char *hay, const char *needle) {
    size_t n = strlen(needle), i;
    if (!hay || !n) return 0;
    for (i = 0; hay[i]; i++) {
        size_t k;
        for (k = 0; k < n; k++) {
            char a = hay[i + k];
            char b = needle[k];
            if (a >= 'A' && a <= 'Z') a = (char)(a + ('a' - 'A'));
            if (b >= 'A' && b <= 'Z') b = (char)(b + ('a' - 'A'));
            if (a != b) break;
        }
        if (k == n) return 1;
    }
    return 0;
}

/* True when `a` occurs before `b` in `hay` (both present). */
static int io_before(const char *hay, const char *a, const char *b) {
    const char *pa = hay ? strstr(hay, a) : NULL;
    const char *pb = hay ? strstr(hay, b) : NULL;
    return pa && pb && pa < pb;
}

/* A tiny file-system stand-in to force the atomic writer's replace step to
 * fail and prove the temporary file is discarded. */
typedef struct io_fake_fs {
    int write_fail;
    int replace_fail;
    int discard_count;
    char temp[1200];
} io_fake_fs;

static yamd_fs_result io_fake_read(void *user, const char *path, char **out, size_t *len) {
    (void)user;
    (void)path;
    (void)out;
    (void)len;
    return YAMD_FS_IO;
}

static yamd_fs_result io_fake_write_temp(void *user, const char *path, const char *data,
                                         size_t len, char *temp_path, size_t cap) {
    io_fake_fs *st = (io_fake_fs *)user;
    (void)path;
    (void)data;
    (void)len;
    if (st->write_fail) return YAMD_FS_IO;
    if (cap < 8) return YAMD_FS_IO;
    snprintf(st->temp, sizeof st->temp, "fake.tmp");
    snprintf(temp_path, cap, "%s", st->temp);
    return YAMD_FS_OK;
}

static yamd_fs_result io_fake_replace(void *user, const char *temp_path, const char *path) {
    io_fake_fs *st = (io_fake_fs *)user;
    (void)temp_path;
    (void)path;
    return st->replace_fail ? YAMD_FS_IO : YAMD_FS_OK;
}

static void io_fake_discard(void *user, const char *temp_path) {
    io_fake_fs *st = (io_fake_fs *)user;
    (void)temp_path;
    st->discard_count++;
}

static yamd_fs_result io_fake_stat(void *user, const char *path, uint64_t *size,
                                   int64_t *mtime) {
    (void)user;
    (void)path;
    (void)size;
    (void)mtime;
    return YAMD_FS_IO;
}

static void case_html_export(void) {
    /* FR-IO-002 */
    static const char *const k_md =
        "---\n"
        "title: ignored front matter\n"
        "---\n"
        "\n"
        "# Main Title\n"
        "\n"
        "A paragraph with *em*, **strong**, ~~del~~, `code`, ==mark==, H~2~O, "
        "x^2^, [link](https://example.com \"t\"), ![alt](pic.png), a footnote[^note].\n"
        "\n"
        "> A quote.\n"
        "\n"
        "> [!NOTE]\n"
        "> An admonition.\n"
        "\n"
        "- item one\n"
        "- item two\n"
        "\n"
        "1. first\n"
        "2. second\n"
        "\n"
        "- [ ] todo\n"
        "- [x] done\n"
        "\n"
        "```c\n"
        "int main(void) { return 0; }\n"
        "```\n"
        "\n"
        "| Left | Center | Right |\n"
        "|:-----|:------:|------:|\n"
        "| a | b | c |\n"
        "\n"
        "---\n"
        "\n"
        "$$\n"
        "x^2\n"
        "$$\n"
        "\n"
        "```mermaid\n"
        "graph TD; A-->B;\n"
        "```\n"
        "\n"
        "[^note]: Footnote text.\n"
        "\n"
        "## Section Two\n"
        "\n"
        "### Sub Three\n";
    yamd_html_export_options opts;
    char *out = NULL;
    size_t out_len = 0;
    char err[256];

    yamd_html_export_options_init(&opts);
    YAMD_CHECK_INT(opts.title == NULL, 1);
    YAMD_CHECK_INT(opts.css == NULL, 1);
    YAMD_CHECK_INT(opts.outline, 0);
    YAMD_CHECK_INT(opts.head_extra == NULL, 1);
    YAMD_CHECK_INT(opts.body_extra == NULL, 1);
    YAMD_CHECK_INT(opts.embed_images, 0);
    YAMD_CHECK_INT(opts.base_dir == NULL, 1);
    YAMD_CHECK_INT(opts.strict, 0);

    opts.title = "My Doc";
    opts.css = "body { color: red; }";
    opts.outline = 1;
    opts.head_extra = "<meta name=\"x\" content=\"y\">";
    opts.body_extra = "<footer>end</footer>";
    err[0] = 'x';
    YAMD_CHECK_INT(yamd_export_html(k_md, strlen(k_md), &opts, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL);
    YAMD_CHECK_STR(err, "");
    if (out) {
        YAMD_CHECK_INT(out_len, strlen(out));
        {
            static const char prefix[] =
                "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n";
            YAMD_CHECK(strncmp(out, prefix, sizeof prefix - 1) == 0);
        }
        YAMD_CHECK(io_has(out, "<meta name=\"viewport\" content=\"width=device-width, "
                               "initial-scale=1\">"));
        YAMD_CHECK(io_has(out, "<title>My Doc</title>\n"));
        YAMD_CHECK(io_has(out, "<style>\nbody { color: red; }\n</style>\n"));
        YAMD_CHECK(io_has(out, "<meta name=\"x\" content=\"y\">\n</head>\n<body>\n"));
        YAMD_CHECK(io_has(out, "<footer>end</footer>\n</body>\n</html>\n"));
        YAMD_CHECK(io_before(out, "<title>My Doc</title>", "<style>"));
        YAMD_CHECK(io_before(out, "<style>", "<meta name=\"x\""));
        YAMD_CHECK(io_before(out, "<meta name=\"x\"", "</head>"));
        YAMD_CHECK(io_before(out, "</head>", "<nav class=\"outline\">"));
        YAMD_CHECK(io_before(out, "<nav class=\"outline\">", "<h1 id=\"main-title\">"));
        YAMD_CHECK(io_before(out, "<h3 id=\"sub-three\">", "<footer>end</footer>"));
        YAMD_CHECK(io_has(out, "<nav class=\"outline\">\n<ul>\n"));
        YAMD_CHECK(io_has(out, "<a href=\"#main-title\">Main Title</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#section-two\">Section Two</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#sub-three\">Sub Three</a>"));
        YAMD_CHECK(io_has(out, "</nav>\n<h1 id=\"main-title\">Main Title</h1>"));
        YAMD_CHECK(io_has(out, "<h2 id=\"section-two\">Section Two</h2>"));
        YAMD_CHECK(io_has(out, "<h3 id=\"sub-three\">Sub Three</h3>"));
        YAMD_CHECK(io_has(out, "<p>A paragraph with <em>em</em>, <strong>strong</strong>, "
                               "<del>del</del>, <code>code</code>, <mark>mark</mark>, "
                               "H<sub>2</sub>O, x<sup>2</sup>,"));
        YAMD_CHECK(io_has(out, "<a href=\"https://example.com\" title=\"t\">link</a>"));
        YAMD_CHECK(io_has(out, "<img src=\"pic.png\" alt=\"alt\" />"));
        YAMD_CHECK(io_has(out, "<sup><a href=\"#fn:note\" id=\"fnref:note\">1</a></sup>"));
        YAMD_CHECK(io_has(out, "<li id=\"fn:note\">Footnote text. "
                               "<a href=\"#fnref:note\">↩</a></li>"));
        YAMD_CHECK(io_has(out, "<blockquote>\n<p>A quote.</p>\n</blockquote>"));
        YAMD_CHECK(io_has(out, "<div class=\"admonition note\">\n"
                               "<p class=\"admonition-title\">Note</p>\n"
                               "<p>An admonition.</p>\n</div>"));
        YAMD_CHECK(io_has(out, "<ul>\n<li>item one</li>\n<li>item two</li>\n</ul>"));
        YAMD_CHECK(io_has(out, "<ol>\n<li>first</li>\n<li>second</li>\n</ol>"));
        YAMD_CHECK(io_has(out, "<input disabled=\"\" type=\"checkbox\"> todo"));
        YAMD_CHECK(io_has(out, "<input checked=\"\" disabled=\"\" type=\"checkbox\"> done"));
        YAMD_CHECK(io_has(out, "<pre><code class=\"language-c\">"
                               "int main(void) { return 0; }\n</code></pre>"));
        YAMD_CHECK(io_has(out, "<table>\n<thead>\n<tr>\n"
                               "<th align=\"left\">Left</th>\n"
                               "<th align=\"center\">Center</th>\n"
                               "<th align=\"right\">Right</th>\n"));
        YAMD_CHECK(io_has(out, "<td align=\"left\">a</td>\n"
                               "<td align=\"center\">b</td>\n"
                               "<td align=\"right\">c</td>"));
        YAMD_CHECK(io_has(out, "<hr />\n"));
        YAMD_CHECK(io_has(out, "<div class=\"math\">"));
        YAMD_CHECK(io_has(out, "<div class=\"diagram mermaid\">"));
        YAMD_CHECK(io_has(out, "graph TD; A--&gt;B;"));
        YAMD_CHECK_FALSE(io_has(out, "title: ignored front matter"));
        YAMD_CHECK_FALSE(io_has(out, "<p>---</p>"));
    }
    free(out);

    /* Minimal options: no style, no outline, default title; headings still
     * carry ids in export mode. */
    out = NULL;
    out_len = 0;
    yamd_html_export_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_html("# Hi\n", 5, &opts, &out, &out_len, err, sizeof err), 1);
    if (out) {
        YAMD_CHECK(io_has(out, "<title>Document</title>\n"));
        YAMD_CHECK_FALSE(io_has(out, "<style>"));
        YAMD_CHECK_FALSE(io_has(out, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(out, "</head>\n<body>\n<h1 id=\"hi\">Hi</h1>\n</body>\n</html>\n"));
    }
    free(out);

    /* Empty CSS string omits the style block; non-empty CSS embeds it. */
    out = NULL;
    yamd_html_export_options_init(&opts);
    opts.css = "";
    YAMD_CHECK_INT(yamd_export_html("text", 4, &opts, &out, &out_len, err, sizeof err), 1);
    if (out) YAMD_CHECK_FALSE(io_has(out, "<style>"));
    free(out);
    out = NULL;
    yamd_html_export_options_init(&opts);
    opts.css = "p { color: blue; }";
    YAMD_CHECK_INT(yamd_export_html("text", 4, &opts, &out, &out_len, err, sizeof err), 1);
    if (out) {
        YAMD_CHECK(io_has(out, "<style>\np { color: blue; }\n</style>\n"));
        YAMD_CHECK_FALSE(io_has(out, "<nav class=\"outline\">"));
    }
    free(out);

    /* Strict mode turns off the Typora admonition extension. */
    out = NULL;
    yamd_html_export_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_html("> [!NOTE]\n> body\n", 18, &opts, &out, &out_len, err,
                                    sizeof err),
                   1);
    if (out) YAMD_CHECK(io_has(out, "<div class=\"admonition note\">"));
    free(out);
    out = NULL;
    yamd_html_export_options_init(&opts);
    opts.strict = 1;
    YAMD_CHECK_INT(yamd_export_html("> [!NOTE]\n> body\n", 18, &opts, &out, &out_len, err,
                                    sizeof err),
                   1);
    if (out) {
        YAMD_CHECK_FALSE(io_has(out, "admonition"));
        YAMD_CHECK(io_has(out, "<blockquote>"));
    }
    free(out);

    /* Export headings still get ids without the TOC option (strict mode). */
    out = NULL;
    yamd_html_export_options_init(&opts);
    opts.strict = 1;
    YAMD_CHECK_INT(yamd_export_html("# Strict Heading\n", 16, &opts, &out, &out_len, err,
                                    sizeof err),
                   1);
    if (out) YAMD_CHECK(io_has(out, "<h1 id=\"strict-heading\">Strict Heading</h1>"));
    free(out);

    /* Empty document and argument errors. */
    out = NULL;
    yamd_html_export_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_html("", 0, &opts, &out, &out_len, err, sizeof err), 1);
    if (out) {
        YAMD_CHECK(io_has(out, "<title>Document</title>"));
        YAMD_CHECK(io_has(out, "</head>\n<body>\n</body>\n</html>\n"));
    }
    free(out);
    YAMD_CHECK_INT(yamd_export_html("x", 1, &opts, NULL, &out_len, err, sizeof err), 0);
    YAMD_CHECK(err[0] != '\0');
    YAMD_CHECK_INT(yamd_export_html("x", 1, &opts, &out, NULL, err, sizeof err), 0);
    YAMD_CHECK(err[0] != '\0');
    out = NULL;
    YAMD_CHECK_INT(yamd_export_html(NULL, 5, &opts, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK(err[0] != '\0');
    YAMD_CHECK(out == NULL);
    YAMD_CHECK_INT(yamd_export_html(NULL, 0, &opts, &out, &out_len, err, sizeof err), 1);
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_export_html("x", 1, NULL, &out, &out_len, NULL, 0), 1);
    free(out);

    /* Export mode does not leak into the normal reference renderer. */
    {
        yamd_md_options mopts;
        yamd_md_document *md;
        yamd_md_buf buf;
        yamd_md_options_typora(&mopts);
        md = yamd_md_parse("<b>raw</b>\n", 12, &mopts);
        YAMD_CHECK(md != NULL);
        if (md) {
            yamd_md_buf_init(&buf);
            yamd_md_render_html(md, &buf);
            YAMD_CHECK(buf.data && strstr(buf.data, "<b>raw</b>") != NULL);
            yamd_md_buf_free(&buf);
            yamd_md_free(md);
        }
    }

    /* Image embedding: PNG and JPEG by content, percent-decoded local name,
     * missing/remote/non-image/SVG fall back to the original URL. */
    {
        char dir[1024], png[1100], jpg[1100], fake[1100], svg[1100], html_path[1100], bad[1100];
        char gif[1100], webp[1100], bmp[1100], avif[1100];
        static const unsigned char k_png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                                              0x00, 0x01, 0x02};
        static const unsigned char k_jpg[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F'};
        static const unsigned char k_gif[] = {'G', 'I', 'F', '8', '9', 'a'};
        static const unsigned char k_webp[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
        static const unsigned char k_bmp[] = {'B', 'M'};
        static const unsigned char k_avif[] = {0, 0, 0, 0, 'f', 't', 'y', 'p', 'a', 'v', 'i', 'f'};
        const char *img_md =
            "![png](pic.png)\n\n"
            "![space](my%20pic.jpg)\n\n"
            "![missing](nope.png)\n\n"
            "![remote](https://example.com/a.png)\n\n"
            "![data](data:image/png;base64,iVBORw0KGgo=)\n\n"
            "![fake](fake.png)\n\n"
            "![svg](icon.svg)\n\n"
            "![gif](a.gif)\n\n"
            "![webp](a.webp)\n\n"
            "![bmp](a.bmp)\n\n"
            "![avif](a.avif)\n";
        char *on_disk = NULL;
        size_t disk_len = 0;

        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        snprintf(png, sizeof png, "%s/pic.png", dir);
        snprintf(jpg, sizeof jpg, "%s/my pic.jpg", dir);
        snprintf(fake, sizeof fake, "%s/fake.png", dir);
        snprintf(svg, sizeof svg, "%s/icon.svg", dir);
        snprintf(gif, sizeof gif, "%s/a.gif", dir);
        snprintf(webp, sizeof webp, "%s/a.webp", dir);
        snprintf(bmp, sizeof bmp, "%s/a.bmp", dir);
        snprintf(avif, sizeof avif, "%s/a.avif", dir);
        snprintf(html_path, sizeof html_path, "%s/out.html", dir);
        snprintf(bad, sizeof bad, "%s/no_such_dir/out.html", dir);
        YAMD_CHECK_INT(io_write_bytes(png, k_png, sizeof k_png), 1);
        YAMD_CHECK_INT(io_write_bytes(jpg, k_jpg, sizeof k_jpg), 1);
        YAMD_CHECK_INT(io_write_bytes(fake, "not an image", 12), 1);
        YAMD_CHECK_INT(io_write_bytes(svg, "<svg xmlns=\"http://www.w3.org/2000/svg\"/>", 39), 1);
        YAMD_CHECK_INT(io_write_bytes(gif, k_gif, sizeof k_gif), 1);
        YAMD_CHECK_INT(io_write_bytes(webp, k_webp, sizeof k_webp), 1);
        YAMD_CHECK_INT(io_write_bytes(bmp, k_bmp, sizeof k_bmp), 1);
        YAMD_CHECK_INT(io_write_bytes(avif, k_avif, sizeof k_avif), 1);

        out = NULL;
        yamd_html_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_html(img_md, strlen(img_md), &opts, &out, &out_len, err,
                                        sizeof err),
                       1);
        if (out) {
            YAMD_CHECK(io_has(out, "<img src=\"pic.png\" alt=\"png\" />"));
            YAMD_CHECK(io_has(out, "src=\"my%20pic.jpg\""));
            YAMD_CHECK_FALSE(io_has(out, "src=\"data:image/png;base64,iVBORw0KGgoAAQI=\""));
        }
        free(out);

        out = NULL;
        yamd_html_export_options_init(&opts);
        opts.embed_images = 1;
        opts.base_dir = dir;
        YAMD_CHECK_INT(yamd_export_html(img_md, strlen(img_md), &opts, &out, &out_len, err,
                                        sizeof err),
                       1);
        if (out) {
            YAMD_CHECK(io_has(out, "<img src=\"data:image/png;base64,iVBORw0KGgoAAQI=\" "
                                   "alt=\"png\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/jpeg;base64,/9j/4AAQSkZJRg==\" "
                                   "alt=\"space\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"nope.png\" alt=\"missing\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"https://example.com/a.png\" alt=\"remote\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/png;base64,iVBORw0KGgo=\" "
                                   "alt=\"data\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"fake.png\" alt=\"fake\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"icon.svg\" alt=\"svg\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/gif;base64,R0lGODlh\" "
                                   "alt=\"gif\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/webp;base64,UklGRgAAAABXRUJQ\" "
                                   "alt=\"webp\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/bmp;base64,Qk0=\" "
                                   "alt=\"bmp\" />"));
            YAMD_CHECK(io_has(out, "<img src=\"data:image/avif;base64,AAAAAGZ0eXBhdmlm\" "
                                   "alt=\"avif\" />"));
        }

        /* File export writes the same bytes atomically, replacing an old file. */
        YAMD_CHECK_INT(io_write_bytes(html_path, "old", 3), 1);
        YAMD_CHECK_INT(yamd_export_html_file(img_md, strlen(img_md), &opts, html_path, err,
                                             sizeof err),
                       1);
        YAMD_CHECK_STR(err, "");
        on_disk = io_read_bytes(html_path, &disk_len);
        YAMD_CHECK(on_disk != NULL);
        if (out && on_disk) {
            YAMD_CHECK_INT(disk_len, out_len);
            YAMD_CHECK_INT(memcmp(on_disk, out, out_len), 0);
        }
        free(on_disk);
        free(out);
        out = NULL;

        /* Unwritable target: fails, reports, leaves no file behind. */
        YAMD_CHECK_INT(yamd_export_html_file("text", 4, &opts, bad, err, sizeof err), 0);
        YAMD_CHECK(err[0] != '\0');
        {
            FILE *f = fopen(bad, "rb");
            YAMD_CHECK(f == NULL);
            if (f) fclose(f);
        }
        YAMD_CHECK_INT(yamd_export_html_file("text", 4, &opts, "", err, sizeof err), 0);
        YAMD_CHECK(err[0] != '\0');
        YAMD_CHECK_INT(yamd_export_html_file("text", 4, &opts, NULL, err, sizeof err), 0);
        YAMD_CHECK(err[0] != '\0');

        /* Replace failure discards the temporary file and reports an error. */
        {
            io_fake_fs st;
            yamd_fs fake_fs;
            const yamd_fs *old_fs;
            memset(&st, 0, sizeof st);
            st.replace_fail = 1;
            memset(&fake_fs, 0, sizeof fake_fs);
            fake_fs.user = &st;
            fake_fs.read_file = io_fake_read;
            fake_fs.write_temp = io_fake_write_temp;
            fake_fs.replace = io_fake_replace;
            fake_fs.discard = io_fake_discard;
            fake_fs.stat_file = io_fake_stat;
            old_fs = yamd_fs_set(&fake_fs);
            YAMD_CHECK_INT(yamd_export_html_file("text", 4, NULL, html_path, err, sizeof err), 0);
            YAMD_CHECK(err[0] != '\0');
            YAMD_CHECK_INT(st.discard_count, 1);
            st.replace_fail = 0;
            st.write_fail = 1;
            YAMD_CHECK_INT(yamd_export_html_file("text", 4, NULL, html_path, err, sizeof err), 0);
            YAMD_CHECK(err[0] != '\0');
            st.write_fail = 0;
            YAMD_CHECK_INT(yamd_export_html_file("text", 4, NULL, html_path, err, sizeof err), 1);
            yamd_fs_set(old_fs);
        }
        yamd_test_temp_cleanup(dir);
    }
}

static void case_html_escape(void) {
    static const char *const k_md =
        "# Title <script>alert(1)</script>\n"
        "\n"
        "Text with <, >, &, \"quotes\" and 'apostrophe' plus <b>raw inline</b>.\n"
        "\n"
        "<script>\n"
        "alert(\"block\");\n"
        "</script>\n"
        "\n"
        "[good](https://example.com/a?x=1&y=2)\n"
        "[rel](docs/page.html)\n"
        "[anchor](#title)\n"
        "[mail](mailto:a@b.com)\n"
        "[js](javascript:alert(1))\n"
        "[js2](JaVaScRiPt:alert(2))\n"
        "[vb](vbscript:msgbox(1))\n"
        "[data](data:text/html,<script>alert(3)</script>)\n"
        "[dataimg](data:image/png;base64,iVBORw0KGgo=)\n"
        "[plain](page.html)\n"
        "\n"
        "![okimg](https://example.com/p.png)\n"
        "![jsimg](javascript:alert(5))\n"
        "![dataimg](data:image/png;base64,iVBORw0KGgo=)\n"
        "![jpgdata](data:image/jpeg;base64,/9j/4AAQSkZJRg==)\n"
        "![svgimg](data:image/svg+xml;base64,PHN2Zz4=)\n"
        "\n"
        "<div onclick=\"alert(7)\">raw block</div>\n";
    yamd_html_export_options opts;
    char *out = NULL;
    size_t out_len = 0;
    char err[256];
    yamd_html_export_options_init(&opts);
    opts.title = "A & <B> \"C\" 'D'";
    opts.outline = 1;
    YAMD_CHECK_INT(yamd_export_html(k_md, strlen(k_md), &opts, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL);
    YAMD_CHECK_STR(err, "");
    if (out) {
        YAMD_CHECK(io_has(out, "<title>A &amp; &lt;B&gt; &quot;C&quot; &#39;D&#39;</title>\n"));
        YAMD_CHECK(io_has(out, "<h1 id=\"title-alert1\">Title "
                               "&lt;script&gt;alert(1)&lt;/script&gt;</h1>"));
        YAMD_CHECK(io_has(out, "Text with &lt;, &gt;, &amp;, &quot;quotes&quot; and "
                               "'apostrophe' plus &lt;b&gt;raw inline&lt;/b&gt;."));
        YAMD_CHECK(io_has(out, "&lt;script&gt;\nalert(&quot;block&quot;);\n&lt;/script&gt;"));
        YAMD_CHECK(io_has(out, "&lt;div onclick=&quot;alert(7)&quot;&gt;raw block&lt;/div&gt;"));
        YAMD_CHECK_FALSE(io_has_ci(out, "<script"));
        YAMD_CHECK_FALSE(io_has_ci(out, "</script"));
        YAMD_CHECK_FALSE(io_has(out, "<b>raw inline"));
        YAMD_CHECK_FALSE(io_has(out, "<div onclick"));
        /* Safe links keep their URL (with & escaped) and safe images stay. */
        YAMD_CHECK(io_has(out, "<a href=\"https://example.com/a?x=1&amp;y=2\">good</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"docs/page.html\">rel</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#title\">anchor</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"mailto:a@b.com\">mail</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"page.html\">plain</a>"));
        YAMD_CHECK(io_has(out, "<img src=\"https://example.com/p.png\" alt=\"okimg\" />"));
        YAMD_CHECK(io_has(out, "<img src=\"data:image/png;base64,iVBORw0KGgo=\" "
                               "alt=\"dataimg\" />"));
        YAMD_CHECK(io_has(out, "<img src=\"data:image/jpeg;base64,/9j/4AAQSkZJRg==\" "
                               "alt=\"jpgdata\" />"));
        /* Every unsafe link becomes "#"; unsafe images too. */
        YAMD_CHECK(io_has(out, "<a href=\"#\">js</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#\">js2</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#\">vb</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#\">data</a>"));
        YAMD_CHECK(io_has(out, "<a href=\"#\">dataimg</a>"));
        YAMD_CHECK(io_has(out, "<img src=\"#\" alt=\"jsimg\" />"));
        YAMD_CHECK(io_has(out, "<img src=\"#\" alt=\"svgimg\" />"));
        YAMD_CHECK_INT(io_has_ci(out, "javascript:"), 0);
        YAMD_CHECK_INT(io_has_ci(out, "vbscript:"), 0);
        YAMD_CHECK_INT(io_has_ci(out, "data:text/html"), 0);
        YAMD_CHECK_INT(io_has_ci(out, "svg+xml"), 0);
        YAMD_CHECK_INT(io_has_ci(out, "alert(1))"), 0);
        /* Outline link text omits raw tags and stays escaped. */
        YAMD_CHECK(io_has(out, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(out, "Title alert(1)</a>"));
    }
    free(out);

    /* Heading text with '&' is escaped in both body and outline. */
    out = NULL;
    yamd_html_export_options_init(&opts);
    opts.outline = 1;
    YAMD_CHECK_INT(yamd_export_html("# A & B\n", 8, &opts, &out, &out_len, err, sizeof err), 1);
    if (out) {
        YAMD_CHECK(io_has(out, "<h1 id=\"a-b\">A &amp; B</h1>"));
        YAMD_CHECK(io_has(out, "<a href=\"#a-b\">A &amp; B</a>"));
    }
    free(out);
}

/* TC-IO-015: File > Export menu command. The command row is in the File menu
 * (label Export..., name export, always available) and opens the Export
 * dialog; the dialog's Export button opens the HTML save picker with a sibling
 * .html default name, Esc cancels either dialog without writing, the chosen
 * file receives the exported HTML without touching the document, an existing
 * target asks for Replace first, export works in read-only mode, and an
 * untitled document defaults to Untitled.html. */
static void case_export_command(void) {
    char dir[1024], note[1100], cfg[1100], out[1100], bad[1100];
    static const char *const k_note = "# Exported Title\n\nHello **world**.\n";
    const yamd_cmd_entry *entry;
    yamd_app app;
    yamd_ui *ui;
    char *html;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out, sizeof out, "%s/out.html", dir);
    snprintf(bad, sizeof bad, "%s/no_such_dir/out.html", dir);
    YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);

    entry = yamd_cmd_find(YAMD_CMD_EXPORT);
    YAMD_CHECK(entry != NULL);
    if (entry) {
        YAMD_CHECK_STR(entry->label, "Export...");
        YAMD_CHECK_INT(entry->menu, YAMD_CMD_MENU_FILE);
        YAMD_CHECK(entry->place & YAMD_CMD_IN_MENU);
        YAMD_CHECK_INT(entry->avail, YAMD_CMD_AVAIL_ALWAYS);
    }
    YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_EXPORT), "export");
    YAMD_CHECK_INT(yamd_cmd_from_name("export"), YAMD_CMD_EXPORT);

    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    /* Command opens the Export dialog with the saved options; nothing is
     * edited and the picker is not opened yet. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK(app.shell.export_dialog_open);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 0);
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    /* A second Export while the dialog is open is refused. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 0);
    YAMD_CHECK(app.shell.export_dialog_open);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_rect(ui, "Export", 0).w > 0.0f);
    /* Esc closes the dialog without opening the picker or writing a file. */
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_dialog_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);

    /* Export in the dialog opens the save picker with the sibling HTML name. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_start, dir);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export HTML", "name", 0).w > 0.0f);
    YAMD_CHECK_FALSE(io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0).w > 0.0f);
    /* Esc cancels the picker: it closes and no file is created. */
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    {
        FILE *f = fopen(out, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }

    /* Choose out.html in the real picker: the app writes the HTML export. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_save(&app, ui, "out.html"));
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_FALSE(app.shell.export_pending != 0);
    YAMD_CHECK_STR(app.message, "Exported out.html");
    html = io_read_bytes(out, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "<!DOCTYPE html>"));
        YAMD_CHECK(io_has(html, "<title>note</title>"));
        YAMD_CHECK(io_has(html, "<h1 id=\"exported-title\">Exported Title</h1>"));
        YAMD_CHECK(io_has(html, "<strong>world</strong>"));
    }
    free(html);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    {
        char *orig = io_read_bytes(note, NULL);
        YAMD_CHECK(orig != NULL);
        if (orig) YAMD_CHECK_STR(orig, k_note);
        free(orig);
    }

    /* Overwriting an existing file asks first: the file is untouched until
     * Replace is pressed. */
    YAMD_CHECK_INT(io_write_bytes(out, "OLD", 3), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    {
        cui_rect r = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(yamd_ui_ctx(ui), "out.html");
        io_frame_n(&app, ui, 2);
        io_key(ui, CUI_KEY_ENTER);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK(app.shell.export_picker_open);
    {
        char *still = io_read_bytes(out, NULL);
        YAMD_CHECK(still != NULL);
        if (still) YAMD_CHECK_STR(still, "OLD");
        free(still);
    }
    {
        cui_rect r = io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0);
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 3);
        yamd_app_flush_export(&app);
        io_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    html = io_read_bytes(out, NULL);
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "<title>note</title>"));
    free(html);

    /* Read-only documents can still be exported (the command does not edit). */
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK(app.shell.export_dialog_open);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    app.doc.readonly_user = 0;

    /* Direct export errors leave the document alone and report the reason. */
    YAMD_CHECK_INT(yamd_app_export_html(&app, bad), 0);
    YAMD_CHECK(app.message[0] != '\0');
    YAMD_CHECK_INT(yamd_app_export_html(&app, ""), 0);
    YAMD_CHECK_STR(app.message, "no file name given");
    YAMD_CHECK_INT(yamd_app_export_html(&app, NULL), 0);
    YAMD_CHECK_STR(app.message, "no file name given");
    YAMD_CHECK_INT(yamd_app_export_html(NULL, out), 0);

    /* Untitled document: default file name is Untitled.html. */
    YAMD_CHECK(yamd_doc_set_path(&app.doc, NULL));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_name, "Untitled.html");
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_INT(yamd_app_export_html(&app, out), 1);
    {
        char *untitled = io_read_bytes(out, NULL);
        YAMD_CHECK(untitled != NULL);
        if (untitled) YAMD_CHECK(io_has(untitled, "<title>Untitled</title>"));
        free(untitled);
    }

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IO-016: the multi-format Export dialog (FR-IO-002/008, docs/03 §3.9.11).
 * Left side lists every export format (all available). HTML options (theme CSS, outline, embedded
 * images, strict GFM, extra head/body) reach the exported file; the active
 * theme's cascade files follow light/dark mode; the last successful export is
 * saved to config.jsonc and restored by the dialog and after a restart;
 * "Export with last settings" ignores the dialog's edits; cancelling the
 * picker does not remember the options; unavailable formats are refused by
 * the app. */
static void case_export_dialog(void) {
    /* FR-IO-002, FR-IO-008 */
    char dir[1024], themes[1100], note[1100], cfg[1100], pic[1100];
    char out1[1100], out3[1100], out4[1100], out5[1100], out_bad[1100];
    static const char *const k_doc =
        "# Doc Heading\n"
        "\n"
        "![pic](pic.png)\n"
        "\n"
        "> [!NOTE]\n"
        "> Callout body.\n";
    static const unsigned char k_png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                                          0x00, 0x01, 0x02};
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    char *html;
    int i;

    /* Format table and option defaults. */
    {
        yamd_export_options o;
        yamd_export_options_defaults(&o);
        YAMD_CHECK_INT(o.format, YAMD_EXPORT_HTML);
        YAMD_CHECK_INT(o.include_theme, 1);
        YAMD_CHECK_INT(o.outline, 0);
        YAMD_CHECK_INT(o.embed_images, 0);
        YAMD_CHECK_INT(o.strict, 0);
        YAMD_CHECK_STR(o.head_extra, "");
        YAMD_CHECK_STR(o.body_extra, "");
        YAMD_CHECK_INT(o.image_width, 640);
        YAMD_CHECK_INT(o.image_font_size, 16);
        YAMD_CHECK_INT(o.image_quality, 90);
        YAMD_CHECK_INT(o.image_format, YAMD_IMAGE_FORMAT_PNG);
        yamd_export_options_defaults(NULL);
        YAMD_CHECK_INT(YAMD_EXPORT_FORMAT_COUNT, 9);
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_HTML), "html");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_HTML), "HTML");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_HTML), "html");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_PDF), "pdf");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_PDF), "PDF");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_PDF), "pdf");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_IMAGE), "image");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_IMAGE), "Image");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_IMAGE), "png");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_DOCX), "docx");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_DOCX), "Word (DOCX)");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_DOCX), "docx");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_ODT), "odt");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_ODT), "OpenDocument (ODT)");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_ODT), "odt");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_RTF), "rtf");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_RTF), "RTF");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_RTF), "rtf");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_EPUB), "epub");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_EPUB), "ePub");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_EPUB), "epub");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_LATEX), "latex");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_LATEX), "LaTeX");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_LATEX), "tex");
        YAMD_CHECK_STR(yamd_export_format_name(YAMD_EXPORT_MEDIAWIKI), "mediawiki");
        YAMD_CHECK_STR(yamd_export_format_label(YAMD_EXPORT_MEDIAWIKI), "MediaWiki");
        YAMD_CHECK_STR(yamd_export_format_extension(YAMD_EXPORT_MEDIAWIKI), "mediawiki");
        for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
            YAMD_CHECK_INT(yamd_export_format_from_name(yamd_export_format_name(i)), i);
            YAMD_CHECK_INT(yamd_export_format_available(i), 1);
        }
        YAMD_CHECK_INT(yamd_export_format_from_name("bogus"), -1);
        YAMD_CHECK_INT(yamd_export_format_from_name(NULL), -1);
        YAMD_CHECK(yamd_export_format_name(-1) == NULL);
        YAMD_CHECK(yamd_export_format_name(YAMD_EXPORT_FORMAT_COUNT) == NULL);
        YAMD_CHECK(yamd_export_format_label(YAMD_EXPORT_FORMAT_COUNT) == NULL);
        YAMD_CHECK(yamd_export_format_extension(-1) == NULL);
        YAMD_CHECK(yamd_export_format_extension(YAMD_EXPORT_FORMAT_COUNT) == NULL);
        YAMD_CHECK_INT(yamd_export_format_available(-1), 0);
        YAMD_CHECK_INT(yamd_export_format_available(YAMD_EXPORT_FORMAT_COUNT), 0);
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(themes, sizeof themes, "%s/themes", dir);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(pic, sizeof pic, "%s/pic.png", dir);
    snprintf(out1, sizeof out1, "%s/out1.html", dir);
    snprintf(out3, sizeof out3, "%s/out3.html", dir);
    snprintf(out4, sizeof out4, "%s/out4.html", dir);
    snprintf(out5, sizeof out5, "%s/out5.html", dir);
    snprintf(out_bad, sizeof out_bad, "%s/out_bad.html", dir);
    YAMD_CHECK_INT(io_mkdir_one(themes), 0);
    {
        char path[1200];
        static const char k_github[] = "body { color: #112233; } /* github-theme */\n";
        static const char k_base[] = "p { margin: 0; } /* base-user */\n";
        static const char k_github_user[] = "h1 { color: #445566; } /* github-user */\n";
        static const char k_night[] = "body { color: #eeeeee; } /* night-theme */\n";
        snprintf(path, sizeof path, "%s/github.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_github, strlen(k_github)), 1);
        snprintf(path, sizeof path, "%s/base.user.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_base, strlen(k_base)), 1);
        snprintf(path, sizeof path, "%s/github.user.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_github_user, strlen(k_github_user)), 1);
        snprintf(path, sizeof path, "%s/night.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_night, strlen(k_night)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(pic, k_png, sizeof k_png), 1);
    YAMD_CHECK_INT(io_write_bytes(note, k_doc, strlen(k_doc)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);

    /* Theme cascade reader: existing files in order, missing/unsafe names
     * refused. */
    {
        char *css = NULL;
        size_t css_len = 0;
        YAMD_CHECK_INT(yamd_theme_read_cascade(NULL, "github", &css, &css_len), 0);
        YAMD_CHECK(css == NULL);
        YAMD_CHECK_INT(yamd_theme_read_cascade(dir, "github", &css, &css_len), 0);
        YAMD_CHECK_INT(yamd_theme_read_cascade(themes, "github", &css, &css_len), 1);
        YAMD_CHECK(css != NULL);
        if (css) {
            YAMD_CHECK(io_has(css, "github-theme"));
            YAMD_CHECK(io_has(css, "base-user"));
            YAMD_CHECK(io_has(css, "github-user"));
            YAMD_CHECK(io_before(css, "github-theme", "base-user"));
            YAMD_CHECK(io_before(css, "base-user", "github-user"));
            YAMD_CHECK(io_has(css, "*/\n\np { margin"));
            YAMD_CHECK_INT(css_len, strlen(css));
        }
        free(css);
        css = NULL;
        css_len = 0;
        /* A theme with no CSS file still gets base.user.css, which applies
         * to every theme; no theme-specific file is read. */
        YAMD_CHECK_INT(yamd_theme_read_cascade(themes, "missing", &css, &css_len), 1);
        YAMD_CHECK(css != NULL);
        if (css) {
            YAMD_CHECK(io_has(css, "base-user"));
            YAMD_CHECK_FALSE(io_has(css, "github-theme"));
        }
        free(css);
        css = NULL;
        css_len = 0;
        YAMD_CHECK_INT(yamd_theme_read_cascade(themes, "bad/name", &css, &css_len), 0);
        YAMD_CHECK_INT(yamd_theme_read_cascade(themes, "", &css, &css_len), 0);
        YAMD_CHECK_INT(yamd_theme_read_cascade(themes, "night", &css, &css_len), 1);
        if (css) {
            YAMD_CHECK(io_has(css, "night-theme"));
            YAMD_CHECK_FALSE(io_has(css, "github-theme"));
        }
        free(css);
    }

    ui = yamd_ui_create(1000, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(app.settings.export_opts.include_theme, 1);
    io_frame_n(&app, ui, 3);

    /* Dialog layout: every format on the left, HTML options and the three
     * footer buttons on the right. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        YAMD_CHECK(io_export_rect(ui, yamd_export_format_label(i), 0).w > 0.0f);
    }
    YAMD_CHECK(io_export_rect(ui, "Include theme styles", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Outline sidebar", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Embed local images", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Strict GFM", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-theme", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-head-extra", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-body-extra", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Export", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Export with last settings", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Close", 0).w > 0.0f);

    /* Choosing an unavailable format keeps the dialog open and Export
     * disabled; HTML comes back. PDF and Image are available and covered
     * separately. */
    for (i = 2; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        if (yamd_export_format_available(i)) continue;
        YAMD_CHECK(io_export_click(&app, ui, yamd_export_format_label(i)));
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.export_work.format, i);
        YAMD_CHECK(io_export_click(&app, ui, "Export"));
        io_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.export_dialog_open);
        YAMD_CHECK_FALSE(app.shell.export_picker_open);
        YAMD_CHECK_INT(app.shell.export_request_pending, 0);
    }
    YAMD_CHECK(io_export_click(&app, ui, "HTML"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);

    /* HTML options toggle independently and reach the working copy; the
     * extra fragments are typed into the dialog's inputs. */
    YAMD_CHECK(io_export_toggle(&app, ui, "Outline sidebar"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 1);
    YAMD_CHECK_INT(app.shell.export_work.embed_images, 0);
    YAMD_CHECK_INT(app.shell.export_work.strict, 0);
    YAMD_CHECK(io_export_toggle(&app, ui, "Embed local images"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.embed_images, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK(io_export_toggle(&app, ui, "Strict GFM"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.strict, 1);
    YAMD_CHECK(io_export_input(&app, ui, "export-head-extra", "<meta name=\"x\" content=\"1\">"));
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "<meta name=\"x\" content=\"1\">");
    YAMD_CHECK(io_export_input(&app, ui, "export-body-extra", "<footer>end</footer>"));
    YAMD_CHECK_STR(app.shell.export_work.body_extra, "<footer>end</footer>");

    /* Export -> picker -> out1.html: every HTML option is reflected in the
     * file and remembered in config.jsonc. */
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    YAMD_CHECK(io_picker_save(&app, ui, "out1.html"));
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "Exported out1.html");
    html = io_read_bytes(out1, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "<title>note</title>"));
        YAMD_CHECK(io_has(html, "<style>"));
        YAMD_CHECK(io_has(html, "github-theme"));
        YAMD_CHECK(io_has(html, "base-user"));
        YAMD_CHECK(io_has(html, "github-user"));
        YAMD_CHECK(io_before(html, "github-theme", "base-user"));
        YAMD_CHECK(io_before(html, "base-user", "github-user"));
        YAMD_CHECK(io_has(html, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(html, "<a href=\"#doc-heading\">Doc Heading</a>"));
        YAMD_CHECK(io_has(html, "src=\"data:image/png;base64,iVBORw0KGgoAAQI=\""));
        YAMD_CHECK_FALSE(io_has(html, "admonition"));
        YAMD_CHECK(io_has(html, "<blockquote>"));
        YAMD_CHECK(io_has(html, "<meta name=\"x\" content=\"1\">"));
        YAMD_CHECK(io_before(html, "<meta name=\"x\" content=\"1\">", "</head>"));
        YAMD_CHECK(io_has(html, "<footer>end</footer>"));
        YAMD_CHECK(io_before(html, "<footer>end</footer>", "</body>"));
    }
    free(html);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_doc);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(app.settings.export_opts.include_theme, 1);
    YAMD_CHECK_INT(app.settings.export_opts.outline, 1);
    YAMD_CHECK_INT(app.settings.export_opts.embed_images, 1);
    YAMD_CHECK_INT(app.settings.export_opts.strict, 1);
    YAMD_CHECK_STR(app.settings.export_opts.head_extra, "<meta name=\"x\" content=\"1\">");
    YAMD_CHECK_STR(app.settings.export_opts.body_extra, "<footer>end</footer>");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(loaded.export_opts.include_theme, 1);
    YAMD_CHECK_INT(loaded.export_opts.outline, 1);
    YAMD_CHECK_INT(loaded.export_opts.embed_images, 1);
    YAMD_CHECK_INT(loaded.export_opts.strict, 1);
    YAMD_CHECK_STR(loaded.export_opts.head_extra, "<meta name=\"x\" content=\"1\">");
    YAMD_CHECK_STR(loaded.export_opts.body_extra, "<footer>end</footer>");

    /* Reopen: the dialog starts from the saved last export. Editing a switch
     * then pressing "Export with last settings" ignores the edit and exports
     * with the saved settings. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK_INT(app.shell.export_work.embed_images, 1);
    YAMD_CHECK_INT(app.shell.export_work.strict, 1);
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "<meta name=\"x\" content=\"1\">");
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_toggle(&app, ui, "Outline sidebar"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 0);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    /* Export with last settings writes straight to the document folder as
     * <base>.html: no picker, no extra dialog. */
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.html");
    {
        char direct[1200];
        snprintf(direct, sizeof direct, "%s/note.html", dir);
        html = io_read_bytes(direct, NULL);
    }
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(html, "<footer>end</footer>"));
    }
    free(html);
    YAMD_CHECK_INT(app.settings.export_opts.outline, 1);

    /* Cancelling the picker does not remember the edited options. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_toggle(&app, ui, "Outline sidebar"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 0);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.settings.export_opts.outline, 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.outline, 1);

    /* Dark mode selects the dark theme's CSS files for the export. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
    YAMD_CHECK_INT(app.shell.dark, 1);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save(&app, ui, "out3.html"));
    html = io_read_bytes(out3, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "night-theme"));
        YAMD_CHECK_FALSE(io_has(html, "github-theme"));
        YAMD_CHECK(io_has(html, "base-user"));
        YAMD_CHECK(io_before(html, "night-theme", "base-user"));
    }
    free(html);

    /* Turning theme styles off omits the style block and is remembered. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_toggle(&app, ui, "Include theme styles"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 0);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save(&app, ui, "out4.html"));
    html = io_read_bytes(out4, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK_FALSE(io_has(html, "<style>"));
        YAMD_CHECK_FALSE(io_has(html, "night-theme"));
    }
    free(html);
    YAMD_CHECK_INT(app.settings.export_opts.include_theme, 0);

    /* Close button closes the dialog without opening the picker; a saved
     * invalid format falls back to HTML when the dialog opens. */
    app.settings.export_opts.format = 99;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Close"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    app.settings.export_opts.format = YAMD_EXPORT_HTML;

    /* Restart: the saved last export loads from config.jsonc. */
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(app.settings.export_opts.include_theme, 0);
    YAMD_CHECK_INT(app.settings.export_opts.outline, 1);
    YAMD_CHECK_INT(app.settings.export_opts.embed_images, 1);
    YAMD_CHECK_INT(app.settings.export_opts.strict, 1);
    YAMD_CHECK_STR(app.settings.export_opts.head_extra, "<meta name=\"x\" content=\"1\">");
    YAMD_CHECK_STR(app.settings.export_opts.body_extra, "<footer>end</footer>");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 0);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "<meta name=\"x\" content=\"1\">");
    io_frame_n(&app, ui, 3);

    /* Per-format theme override and multi-line head fragment: the dialog
     * input wins over the active (dark) theme, and a newline typed in the
     * text area becomes part of the fragment. */
    YAMD_CHECK(io_export_rect(ui, "export-theme", 0).w > 0.0f);
    YAMD_CHECK(io_export_input(&app, ui, "export-theme", "github"));
    YAMD_CHECK_STR(app.shell.export_work.theme, "github");
    YAMD_CHECK(io_export_toggle(&app, ui, "Include theme styles"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 1);
    YAMD_CHECK(io_export_clear_input(&app, ui, "export-head-extra"));
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "");
    YAMD_CHECK(io_export_input(&app, ui, "export-head-extra", "<meta name=\"a\">"));
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(&app, ui, 2);
    cui_input_text(yamd_ui_ctx(ui), "<meta name=\"b\">");
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "<meta name=\"a\">\n<meta name=\"b\">");
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_save(&app, ui, "out5.html"));
    html = io_read_bytes(out5, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "github-theme"));
        YAMD_CHECK_FALSE(io_has(html, "night-theme"));
        YAMD_CHECK(io_has(html, "<meta name=\"a\">\n<meta name=\"b\">"));
    }
    free(html);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "github");
    YAMD_CHECK_INT(app.settings.export_opts.include_theme, 1);
    YAMD_CHECK_STR(app.settings.export_opts.head_extra, "<meta name=\"a\">\n<meta name=\"b\">");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_opts.theme, "github");
    YAMD_CHECK_STR(loaded.export_opts.head_extra, "<meta name=\"a\">\n<meta name=\"b\">");
    /* Clearing the theme input goes back to the active theme. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.shell.export_work.theme, "github");
    YAMD_CHECK(io_export_clear_input(&app, ui, "export-theme"));
    YAMD_CHECK_STR(app.shell.export_work.theme, "");
    /* An unsafe theme name is refused after the picker, without writing. */
    YAMD_CHECK(io_export_input(&app, ui, "export-theme", "bad/name"));
    YAMD_CHECK_STR(app.shell.export_work.theme, "bad/name");
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_save(&app, ui, "out_bad.html"));
    YAMD_CHECK_STR(app.message, "Invalid export theme name");
    {
        FILE *f = fopen(out_bad, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);

    /* Out-of-range formats are refused by the app's pending request path and
     * by the direct export helper (all nine listed formats are available). */
    app.shell.export_dialog_open = false;
    app.shell.export_work.format = -1;
    app.shell.export_request_pending = 1;
    io_frame(&app, ui);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "This export is not available yet");
    app.shell.export_work.format = YAMD_EXPORT_FORMAT_COUNT;
    app.shell.export_request_pending = 1;
    io_frame(&app, ui);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "This export is not available yet");
    app.shell.export_work.format = YAMD_EXPORT_HTML;
    app.settings.export_opts.format = YAMD_EXPORT_FORMAT_COUNT;
    YAMD_CHECK_INT(yamd_app_export_html(&app, out1), 0);
    YAMD_CHECK_STR(app.message, "This export is not available yet");
    app.settings.export_opts.format = YAMD_EXPORT_HTML;

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}


/* TC-IO-013: background export with progress and cancel (FR-IO-002, docs/03
 * §3.9.11, NFR-STAB-013). The dialog's export runs on a worker while frames
 * keep painting: the status bar shows "Exporting <name>" with a Cancel export
 * item, a second Export is refused while one runs, and releasing the gate
 * writes the file and reports "Exported <name>". Clicking Cancel export (or a
 * gate that cancels) leaves an existing target untouched and reports "Export
 * cancelled"; a failing target reports the write error asynchronously. */
static void case_export_background(void) {
    char dir[1024], note[1100], cfg[1100], out1[1100], out2[1100];
    static const char *const k_note = "# Async Title\n\nHello **worker**.\n";
    yamd_app app;
    yamd_ui *ui;
    io_export_gate gate;
    cui_rect r;
    char *html;
    int prog = -1;
    const char *name = NULL;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out1, sizeof out1, "%s/out1.html", dir);
    snprintf(out2, sizeof out2, "%s/out2.html", dir);
    YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);

    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    yamd_app_set_export_gate(&app, io_export_gate_fn, &gate);

    /* Idle: no progress and nothing to cancel. */
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 0);
    YAMD_CHECK_INT(yamd_app_cancel_export(&app), 0);

    /* Start an export from the dialog; the worker stops at the gate. */
    memset(&gate, 0, sizeof gate);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_enter(&app, ui, "out1.html"));
    io_spin_wait(&gate.started);
    YAMD_CHECK_INT(gate.calls, 1);
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 1);
    YAMD_CHECK(prog >= 50 && prog < 100);
    YAMD_CHECK_STR(name, "out1.html");
    YAMD_CHECK(strstr(app.message, "Exporting") != NULL);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 0);
    YAMD_CHECK(strstr(app.message, "already running") != NULL);
    io_frame_n(&app, ui, 2);
    r = io_status_item_rect(ui, "Cancel export");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    {
        FILE *f = fopen(out1, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }
    /* Release: the worker writes, the frame poll applies the result. */
    gate.release = 1;
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 0);
    YAMD_CHECK_STR(app.message, "Exported out1.html");
    html = io_read_bytes(out1, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "<title>note</title>"));
        YAMD_CHECK(io_has(html, "<strong>worker</strong>"));
    }
    free(html);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Cancel through the status bar's Cancel export item while the worker
     * waits at the gate: no target file is left behind. */
    memset(&gate, 0, sizeof gate);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_enter(&app, ui, "out2.html"));
    io_spin_wait(&gate.started);
    io_frame_n(&app, ui, 2);
    r = io_status_item_rect(ui, "Cancel export");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    gate.release = 1;
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 0);
    YAMD_CHECK_STR(app.message, "Export cancelled");
    {
        FILE *f = fopen(out2, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }

    /* The direct cancel API also stops the worker without writing. */
    memset(&gate, 0, sizeof gate);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_enter(&app, ui, "out2.html"));
    io_spin_wait(&gate.started);
    YAMD_CHECK_INT(yamd_app_cancel_export(&app), 1);
    gate.release = 1;
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Export cancelled");
    {
        FILE *f = fopen(out2, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }

    /* A gate returning non-zero cancels without writing. */
    memset(&gate, 0, sizeof gate);
    gate.cancel = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_enter(&app, ui, "out2.html"));
    io_spin_wait(&gate.started);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 0);
    YAMD_CHECK_STR(app.message, "Export cancelled");
    {
        FILE *f = fopen(out2, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }

    /* A failing target reports the write error asynchronously and leaves no
     * file behind (Export with last settings to a missing export folder). */
    memset(&gate, 0, sizeof gate);
    gate.release = 1;
    snprintf(app.settings.export_dir, sizeof app.settings.export_dir, "%.950s/no_such_dir", dir);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_export_progress(&app, &prog, &name), 0);
    YAMD_CHECK(app.message[0] != '\0');
    YAMD_CHECK(strstr(app.message, "Exported") == NULL);
    YAMD_CHECK(strstr(app.message, "cannot write") != NULL ||
               strstr(app.message, "cannot replace") != NULL);
    app.settings.export_dir[0] = '\0';

    /* The atomic writer polls cancel before writing and again before the
     * replace: a cancel after the temporary file exists discards it and
     * leaves the target absent. */
    {
        char cancel_path[1200], cerr[256];
        int calls = 0;
        snprintf(cancel_path, sizeof cancel_path, "%s/cancel.html", dir);
        YAMD_CHECK_INT(yamd_export_write_file("<p>x</p>", 8, cancel_path, io_cancel_second,
                                              &calls, cerr, sizeof cerr),
                       0);
        YAMD_CHECK_INT(calls, 2);
        YAMD_CHECK_STR(cerr, "cancelled");
        {
            FILE *f = fopen(cancel_path, "rb");
            YAMD_CHECK(f == NULL);
            if (f) fclose(f);
        }
    }

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IO-017: default export folder (Preferences Export page) and Export with
 * last settings writing without a picker. The Export page input prefills,
 * Close discards, Save trims and persists config.jsonc, an invalid folder is
 * rejected; the save picker starts in the export folder; Export with last
 * settings writes <folder>/<base>.html directly (document folder untouched),
 * falls back to the save picker when the target exists so Replace is
 * confirmed, and untitled documents open the picker unless an export folder
 * is set. */
static void case_export_dir_pref(void) {
    char dir[1024], docs[1100], outdir[1100], note[1200], cfg[1100], out[1300];
    char doc_out[1300], untitled[1300];
    static const char *const k_note = "# Dir Title\n\nBody text.\n";
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    cui_rect r;
    char *html;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(outdir, sizeof outdir, "%s/outdir", dir);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out, sizeof out, "%s/note.html", outdir);
    snprintf(doc_out, sizeof doc_out, "%s/note.html", docs);
    snprintf(untitled, sizeof untitled, "%s/Untitled.html", outdir);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    YAMD_CHECK_INT(io_mkdir_one(outdir), 0);
    snprintf(note, sizeof note, "%s/note.md", docs);
    YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);

    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    /* Preferences Export page: prefilled empty, Close discards edits. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    r = io_pref_rect(ui, "export-dir");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK_STR(app.shell.preferences_export_dir, "");
    YAMD_CHECK_STR(app.settings.export_dir, "");
    if (r.w > 0.0f && r.h > 0.0f) {
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(yamd_ui_ctx(ui), outdir);
        io_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_STR(app.shell.preferences_export_dir, outdir);
    r = io_pref_rect(ui, "Close");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.settings.export_dir, "");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_dir, "");

    /* Reopen, type a padded folder and Save: trimmed, stored and persisted. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    r = io_pref_rect(ui, "export-dir");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) {
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(yamd_ui_ctx(ui), "  ");
        cui_input_text(yamd_ui_ctx(ui), outdir);
        cui_input_text(yamd_ui_ctx(ui), "  ");
        io_frame_n(&app, ui, 2);
    }
    YAMD_CHECK(strstr(app.shell.preferences_export_dir, outdir) != NULL);
    r = io_pref_rect(ui, "Save");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.settings.export_dir, outdir);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_dir, outdir);

    /* A relative folder resolves against the config directory immediately,
     * not only after the next load. */
    {
        char rel[1300], typed[1300];
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        io_frame_n(&app, ui, 2);
        app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
        io_frame_n(&app, ui, 2);
        r = io_pref_rect(ui, "export-dir");
        if (r.w > 0.0f && r.h > 0.0f) {
            io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
            io_frame_n(&app, ui, 1);
            io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
            io_frame(&app, ui);
            io_release_mods(ui);
            cui_input_text(yamd_ui_ctx(ui), "relout");
            io_frame_n(&app, ui, 2);
        }
        r = io_pref_rect(ui, "Save");
        if (r.w > 0.0f && r.h > 0.0f)
            io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 2);
        snprintf(rel, sizeof rel, "%s/relout", dir);
        YAMD_CHECK_STR(app.message, "Preferences saved");
        YAMD_CHECK_STR(app.settings.export_dir, rel);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_STR(loaded.export_dir, rel);
        /* Restore the absolute folder for the rest of the case. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        io_frame_n(&app, ui, 2);
        app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
        io_frame_n(&app, ui, 2);
        do { char *dst_p = typed; size_t mn = strlen(outdir); if (mn >= sizeof typed) mn = sizeof typed - 1; memcpy(dst_p, outdir, mn); dst_p[mn] = '\0'; } while (0);
        r = io_pref_rect(ui, "export-dir");
        if (r.w > 0.0f && r.h > 0.0f) {
            io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
            io_frame_n(&app, ui, 1);
            io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
            io_frame(&app, ui);
            io_release_mods(ui);
            cui_input_text(yamd_ui_ctx(ui), typed);
            io_frame_n(&app, ui, 2);
        }
        r = io_pref_rect(ui, "Save");
        if (r.w > 0.0f && r.h > 0.0f)
            io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.settings.export_dir, outdir);
    }

    /* A newline in the folder is rejected and leaves the saved value alone. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_export_dir, outdir);
    snprintf(app.shell.preferences_export_dir, sizeof app.shell.preferences_export_dir,
             "bad\npath");
    r = io_pref_rect(ui, "Save");
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Invalid export folder");
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.settings.export_dir, outdir);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_dir, outdir);

    /* The save picker starts in the configured export folder. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_start, outdir);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);

    /* Export with last settings writes straight to the export folder without
     * a picker; the document folder stays untouched. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.html");
    html = io_read_bytes(out, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "<title>note</title>"));
        YAMD_CHECK(io_has(html, "<h1 id=\"dir-title\">Dir Title</h1>"));
    }
    free(html);
    {
        FILE *f = fopen(doc_out, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Existing target: Export with last settings falls back to the save
     * picker so Replace is confirmed; the old file stays until Replace. */
    YAMD_CHECK_INT(io_write_bytes(out, "OLD", 3), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_start, outdir);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    {
        cui_rect nr = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
        YAMD_CHECK(nr.w > 0.0f && nr.h > 0.0f);
        io_click_at(&app, ui, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(yamd_ui_ctx(ui), "note.html");
        io_frame_n(&app, ui, 2);
        io_key(ui, CUI_KEY_ENTER);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK(app.shell.export_picker_open);
    {
        char *still = io_read_bytes(out, NULL);
        YAMD_CHECK(still != NULL);
        if (still) YAMD_CHECK_STR(still, "OLD");
        free(still);
    }
    r = io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 3);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "Exported note.html");
    html = io_read_bytes(out, NULL);
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "<title>note</title>"));
    free(html);

    /* Untitled document with no export folder and no workspace opens the
     * picker; with a workspace root it writes <root>/Untitled.html, and with
     * an export folder <export folder>/Untitled.html, both without a picker. */
    YAMD_CHECK(yamd_doc_set_path(&app.doc, NULL));
    app.settings.export_dir[0] = '\0';
    app.workspace.root[0] = '\0';
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_name, "Untitled.html");
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame_n(&app, ui, 2);
    if (app.shell.export_picker_open) {
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    do { char *dst_p = app.workspace.root; size_t mn = strlen(docs); if (mn >= sizeof app.workspace.root) mn = sizeof app.workspace.root - 1; memcpy(dst_p, docs, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported Untitled.html");
    {
        char ws_untitled[1300];
        snprintf(ws_untitled, sizeof ws_untitled, "%s/Untitled.html", docs);
        html = io_read_bytes(ws_untitled, NULL);
    }
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "<title>Untitled</title>"));
    free(html);
    do { char *dst_p = app.settings.export_dir; size_t mn = strlen(outdir); if (mn >= sizeof app.settings.export_dir) mn = sizeof app.settings.export_dir - 1; memcpy(dst_p, outdir, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported Untitled.html");
    html = io_read_bytes(untitled, NULL);
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "<title>Untitled</title>"));
    free(html);

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-018: document-level export settings from front matter (FR-IO-011). The
 * reader applies valid keys over the saved settings (format, theme, switches,
 * extra fragments), ignores invalid or unknown values and text outside the
 * front matter; the dialog opens with those values, exporting uses them, and
 * Export with last settings / the direct helper apply them without writing
 * them back to config.jsonc. Front matter selecting DOCX opens the dialog in
 * that format. */
static void case_export_front_matter(void) {
    char dir[1024], themes[1100], docs[1100], note[1200], cfg[1100], out_fm[1200];
    char out_pub[1200], direct[1300], path[1200];
    static const char *const k_doc =
        "---\n"
        "yamd-export-format: html\n"
        "yamd-export-theme: night\n"
        "yamd-export-include-theme: true\n"
        "yamd-export-outline: true\n"
        "yamd-export-embed-images: false\n"
        "yamd-export-strict: true\n"
        "yamd-export-head-extra: \"<meta name=\"fm\" content=\"1\">\"\n"
        "yamd-export-body-extra: <footer>fm</footer>\n"
        "---\n"
        "\n"
        "# Front Matter\n"
        "\n"
        "> [!NOTE]\n"
        "> Callout body.\n";
    static const char *const k_bad =
        "---\n"
        "yamd-export-format: bogus\n"
        "yamd-export-theme: bad/name\n"
        "yamd-export-outline: maybe\n"
        "yamd-export-strict: no\n"
        "yamd-export-embed-images: yes\n"
        "---\n"
        "\n"
        "Body.\n";
    static const char *const k_docx = "---\nyamd-export-format: docx\n---\n\nBody.\n";
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    yamd_export_options o;
    cui_rect r;
    char *html;

    /* Direct reader: only closed front matter at the very start counts;
     * boolean words, quotes and invalid values behave as documented. */
    yamd_export_options_defaults(&o);
    {
        char fv[64];
        static const char fmtext[] = "---\na: 1\n---\n";
        YAMD_CHECK_INT(yamd_doc_front_matter_get(fmtext, strlen(fmtext), "b", fv, sizeof fv), 0);
        YAMD_CHECK_STR(fv, "");
        YAMD_CHECK_INT(yamd_doc_front_matter_get(fmtext, strlen(fmtext), "a", fv, sizeof fv), 1);
        YAMD_CHECK_STR(fv, "1");
        YAMD_CHECK_INT(yamd_doc_front_matter_get("no front matter", 15, "a", fv, sizeof fv), 0);
    }
    YAMD_CHECK_INT(yamd_export_apply_front_matter(NULL, 5, &o), 0);
    {
        static const char fa[] = "body\nyamd-export-outline: true\n";
        static const char fb[] = "---\nyamd-export-outline: yes\nyamd-export-strict: off\n---\n";
        static const char fc[] = "---\nyamd-export-outline: true\n";
        static const char fd[] =
            "---\nyamd-export-theme: \" solar \"\nyamd-export-head-extra: <b>x</b>\n---\n";
        YAMD_CHECK_INT(yamd_export_apply_front_matter(fa, strlen(fa), &o), 0);
        YAMD_CHECK_INT(o.outline, 0);
        o.strict = 1;
        YAMD_CHECK_INT(yamd_export_apply_front_matter(fb, strlen(fb), &o), 2);
        YAMD_CHECK_INT(o.outline, 1);
        YAMD_CHECK_INT(o.strict, 0);
        YAMD_CHECK_INT(yamd_export_apply_front_matter(fc, strlen(fc), &o), 0);
        YAMD_CHECK_INT(yamd_export_apply_front_matter(fd, strlen(fd), &o), 2);
        {
            static const char pf[] =
                "---\n"
                "yamd-export-paper: a5\n"
                "yamd-export-margins: 10,20,30,40\n"
                "yamd-export-page-break-h1: yes\n"
                "yamd-export-bookmarks: off\n"
                "yamd-export-header: H {page}\n"
                "yamd-export-footer: F {pages}\n"
                "yamd-export-title: T\n"
                "yamd-export-author: A\n"
                "yamd-export-subject: S\n"
                "yamd-export-keywords: K\n"
                "---\n";
            static const char pb[] =
                "---\n"
                "yamd-export-paper: bogus\n"
                "yamd-export-margins: 1,2\n"
                "---\n";
            YAMD_CHECK_INT(yamd_export_apply_front_matter(pf, strlen(pf), &o), 10);
            YAMD_CHECK_STR(o.pdf_paper, "a5");
            YAMD_CHECK_STR(o.pdf_margins, "10,20,30,40");
            YAMD_CHECK_INT(o.pdf_page_break_h1, 1);
            YAMD_CHECK_INT(o.pdf_bookmarks, 0);
            YAMD_CHECK_STR(o.pdf_header, "H {page}");
            YAMD_CHECK_STR(o.pdf_footer, "F {pages}");
            YAMD_CHECK_STR(o.pdf_title, "T");
            YAMD_CHECK_STR(o.pdf_author, "A");
            YAMD_CHECK_STR(o.pdf_subject, "S");
            YAMD_CHECK_STR(o.pdf_keywords, "K");
            YAMD_CHECK_INT(yamd_export_apply_front_matter(pb, strlen(pb), &o), 0);
            YAMD_CHECK_STR(o.pdf_paper, "a5");
            YAMD_CHECK_STR(o.pdf_margins, "10,20,30,40");
        }
        {
            static const char pi[] =
                "---\n"
                "yamd-export-image-width: 320\n"
                "yamd-export-image-font-size: 14\n"
                "yamd-export-image-quality: 40\n"
                "yamd-export-image-format: jpeg\n"
                "---\n";
            static const char pib[] =
                "---\n"
                "yamd-export-image-width: 10\n"
                "yamd-export-image-font-size: 999\n"
                "yamd-export-image-quality: 0\n"
                "yamd-export-image-format: bogus\n"
                "---\n";
            YAMD_CHECK_INT(yamd_export_apply_front_matter(pi, strlen(pi), &o), 4);
            YAMD_CHECK_INT(o.image_width, 320);
            YAMD_CHECK_INT(o.image_font_size, 14);
            YAMD_CHECK_INT(o.image_quality, 40);
            YAMD_CHECK_INT(o.image_format, YAMD_IMAGE_FORMAT_JPEG);
            YAMD_CHECK_INT(yamd_export_apply_front_matter(pib, strlen(pib), &o), 0);
            YAMD_CHECK_INT(o.image_width, 320);
            YAMD_CHECK_INT(o.image_font_size, 14);
            YAMD_CHECK_INT(o.image_quality, 40);
            YAMD_CHECK_INT(o.image_format, YAMD_IMAGE_FORMAT_JPEG);
        }
        {
            static const char fe[] = "---\nyamd-export-format: html\n---\n";
            static const char ff[] = "---\nyamd-export-theme: a..b\n---\n";
            YAMD_CHECK_INT(yamd_export_apply_front_matter(fe, strlen(fe), &o), 1);
            YAMD_CHECK_INT(yamd_export_apply_front_matter(ff, strlen(ff), &o), 0);
        }
    }
    YAMD_CHECK_STR(o.theme, "solar");
    YAMD_CHECK_STR(o.head_extra, "<b>x</b>");
    YAMD_CHECK_INT(yamd_export_apply_front_matter(k_bad, strlen(k_bad), &o), 2);
    YAMD_CHECK_INT(o.embed_images, 1);
    YAMD_CHECK_INT(o.strict, 0);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(themes, sizeof themes, "%s/themes", dir);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_fm, sizeof out_fm, "%s/out_fm.html", docs);
    snprintf(out_pub, sizeof out_pub, "%s/out_pub.html", dir);
    snprintf(direct, sizeof direct, "%s/note.html", docs);
    YAMD_CHECK_INT(io_mkdir_one(themes), 0);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_gh[] = "/* github-theme */\n";
        static const char k_base[] = "/* base-user */\n";
        static const char k_night[] = "/* night-theme */\n";
        snprintf(path, sizeof path, "%s/github.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_gh, strlen(k_gh)), 1);
        snprintf(path, sizeof path, "%s/base.user.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_base, strlen(k_base)), 1);
        snprintf(path, sizeof path, "%s/night.css", themes);
        YAMD_CHECK_INT(io_write_bytes(path, k_night, strlen(k_night)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(note, k_doc, strlen(k_doc)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);

    ui = yamd_ui_create(1000, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    /* The dialog opens with the front matter values over the saved defaults. */
    YAMD_CHECK_INT(app.settings.export_opts.outline, 0);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_STR(app.shell.export_work.theme, "night");
    YAMD_CHECK_INT(app.shell.export_work.include_theme, 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK_INT(app.shell.export_work.embed_images, 0);
    YAMD_CHECK_INT(app.shell.export_work.strict, 1);
    YAMD_CHECK_STR(app.shell.export_work.head_extra, "<meta name=\"fm\" content=\"1\">");
    YAMD_CHECK_STR(app.shell.export_work.body_extra, "<footer>fm</footer>");
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_save(&app, ui, "out_fm.html"));
    YAMD_CHECK_STR(app.message, "Exported out_fm.html");
    html = io_read_bytes(out_fm, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "night-theme"));
        YAMD_CHECK_FALSE(io_has(html, "github-theme"));
        YAMD_CHECK(io_has(html, "base-user"));
        YAMD_CHECK(io_has(html, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(html, "<a href=\"#front-matter\">Front Matter</a>"));
        YAMD_CHECK_FALSE(io_has(html, "admonition"));
        YAMD_CHECK(io_has(html, "<blockquote>"));
        YAMD_CHECK(io_has(html, "<meta name=\"fm\" content=\"1\">"));
        YAMD_CHECK(io_before(html, "<meta name=\"fm\" content=\"1\">", "</head>"));
        YAMD_CHECK(io_has(html, "<footer>fm</footer>"));
        YAMD_CHECK(io_before(html, "<footer>fm</footer>", "</body>"));
    }
    free(html);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_doc);
    YAMD_CHECK_INT(app.doc.modified, 0);
    /* The dialog export remembers what was exported. */
    YAMD_CHECK_STR(app.settings.export_opts.theme, "night");
    YAMD_CHECK_INT(app.settings.export_opts.outline, 1);
    YAMD_CHECK_INT(app.settings.export_opts.strict, 1);

    /* Reset the saved last export to defaults: Export with last settings and
     * the direct helper still apply the front matter, and do not write the
     * front matter values back to config.jsonc. */
    yamd_export_options_defaults(&app.settings.export_opts);
    YAMD_CHECK_INT(yamd_settings_save(&app.settings, cfg), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.outline, 1);
    YAMD_CHECK_STR(app.shell.export_work.theme, "night");
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.html");
    html = io_read_bytes(direct, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "night-theme"));
        YAMD_CHECK(io_has(html, "<nav class=\"outline\">"));
        YAMD_CHECK_FALSE(io_has(html, "admonition"));
        YAMD_CHECK(io_has(html, "<footer>fm</footer>"));
    }
    free(html);
    YAMD_CHECK_INT(app.settings.export_opts.outline, 0);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.outline, 0);
    YAMD_CHECK_STR(loaded.export_opts.theme, "");
    YAMD_CHECK_INT(yamd_app_export_html(&app, out_pub), 1);
    html = io_read_bytes(out_pub, NULL);
    YAMD_CHECK(html != NULL);
    if (html) {
        YAMD_CHECK(io_has(html, "night-theme"));
        YAMD_CHECK(io_has(html, "<nav class=\"outline\">"));
        YAMD_CHECK(io_has(html, "<footer>fm</footer>"));
    }
    free(html);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "");

    /* Existing direct target: Export with last settings falls back to the
     * picker; Replace exports with the front matter overrides but still does
     * not write them back to config.jsonc. */
    YAMD_CHECK_INT(io_write_bytes(direct, "OLD", 3), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    {
        cui_rect nr = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
        YAMD_CHECK(nr.w > 0.0f && nr.h > 0.0f);
        io_click_at(&app, ui, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(yamd_ui_ctx(ui), "note.html");
        io_frame_n(&app, ui, 2);
        io_key(ui, CUI_KEY_ENTER);
        io_frame_n(&app, ui, 3);
    }
    YAMD_CHECK(app.shell.export_picker_open);
    {
        char *still = io_read_bytes(direct, NULL);
        YAMD_CHECK(still != NULL);
        if (still) YAMD_CHECK_STR(still, "OLD");
        free(still);
    }
    r = io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f)
        io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 3);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "Exported note.html");
    YAMD_CHECK_INT(app.settings.export_opts.outline, 0);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "");
    html = io_read_bytes(direct, NULL);
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "night-theme"));
    free(html);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.outline, 0);
    YAMD_CHECK_STR(loaded.export_opts.theme, "");

    /* Invalid values are ignored; valid ones still apply. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_bad, strlen(k_bad)));
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
    YAMD_CHECK_STR(app.shell.export_work.theme, "");
    YAMD_CHECK_INT(app.shell.export_work.outline, 0);
    YAMD_CHECK_INT(app.shell.export_work.strict, 0);
    YAMD_CHECK_INT(app.shell.export_work.embed_images, 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Close"));
    io_frame_n(&app, ui, 2);

    /* Front matter selecting DOCX: the dialog opens with that format and
     * Close leaves without writing anything. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_docx, strlen(k_docx)));
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_DOCX);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_dialog_open);
    YAMD_CHECK(io_export_click(&app, ui, "Close"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    {
        FILE *f = fopen(direct, "rb");
        YAMD_CHECK(f != NULL);
        if (f) fclose(f);
    }

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IO-003: PDF structure (FR-IO-001, docs/06 §6.5.10). The generated file
 * has a valid header, a classic cross-reference table whose offsets point at
 * every object, a catalog, pages tree, page objects with the chosen MediaBox
 * and content streams; text is in an embedded TrueType Type0 font with
 * Identity-H and a ToUnicode map. Paper and margin parsing, custom paper
 * sizes, error reporting, atomic file output and cancellation are covered. */
static void case_pdf_structure(void) {
    /* FR-IO-001, FR-IO-008 */
    char dir[1024], path[1100], err[256];
    yamd_face *face;
    yamd_font_chain *chain;
    unsigned char *out = NULL;
    size_t out_len = 0;
    yamd_pdf_options opts;
    io_pdf pdf;
    int i, calls = 0;
    static const char *const k_doc = "# ABC\n\nPDF Hello\n";

    /* Option and parser defaults. */
    yamd_pdf_options_init(&opts);
    YAMD_CHECK_STR(opts.paper, "a4");
    YAMD_CHECK_STR(opts.margins, "57");
    YAMD_CHECK_INT(opts.page_break_before_h1, 0);
    YAMD_CHECK_INT(opts.bookmarks, 1);
    YAMD_CHECK_INT(opts.dark, 0);
    YAMD_CHECK_INT(opts.strict, 0);
    YAMD_CHECK(opts.header == NULL);
    yamd_pdf_options_init(NULL);
    {
        double w = 0.0, h = 0.0, m[4];
        YAMD_CHECK_INT(yamd_pdf_paper_size(NULL, &w, &h), 1);
        YAMD_CHECK(w > 595.0 && w < 596.0);
        YAMD_CHECK(h > 841.0 && h < 843.0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("A4", &w, &h), 1);
        YAMD_CHECK_INT(yamd_pdf_paper_size("letter", &w, &h), 1);
        YAMD_CHECK_INT((int)w, 612);
        YAMD_CHECK_INT((int)h, 792);
        YAMD_CHECK_INT(yamd_pdf_paper_size("legal", &w, &h), 1);
        YAMD_CHECK_INT((int)h, 1008);
        YAMD_CHECK_INT(yamd_pdf_paper_size("a3", &w, &h), 1);
        YAMD_CHECK(w > 841.0 && w < 842.0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("a5", &w, &h), 1);
        YAMD_CHECK(w > 419.0 && w < 420.0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("300x400", &w, &h), 1);
        YAMD_CHECK_INT((int)w, 300);
        YAMD_CHECK_INT((int)h, 400);
        YAMD_CHECK_INT(yamd_pdf_paper_size("300 X 400", &w, &h), 1);
        YAMD_CHECK_INT((int)w, 300);
        YAMD_CHECK_INT(yamd_pdf_paper_size("bogus", &w, &h), 0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("300x", &w, &h), 0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("0x100", &w, &h), 0);
        YAMD_CHECK_INT(yamd_pdf_paper_size("100x200x", &w, &h), 0);
        YAMD_CHECK_INT(yamd_pdf_parse_margins(NULL, m), 1);
        YAMD_CHECK_INT((int)m[0], 57);
        YAMD_CHECK_INT((int)m[3], 57);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("", m), 1);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("10", m), 1);
        YAMD_CHECK_INT((int)m[0], 10);
        YAMD_CHECK_INT((int)m[1], 10);
        YAMD_CHECK_INT((int)m[2], 10);
        YAMD_CHECK_INT((int)m[3], 10);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("1, 2, 3, 4", m), 1);
        YAMD_CHECK_INT((int)m[0], 1);
        YAMD_CHECK_INT((int)m[1], 2);
        YAMD_CHECK_INT((int)m[2], 3);
        YAMD_CHECK_INT((int)m[3], 4);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("1,2", m), 0);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("-1", m), 0);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("1,2,3,4,5", m), 0);
        YAMD_CHECK_INT(yamd_pdf_parse_margins("abc", m), 0);
    }

    face = io_pdf_make_face();
    YAMD_CHECK(face != NULL);
    chain = yamd_font_chain_new();
    YAMD_CHECK(chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    yamd_pdf_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_pdf(k_doc, strlen(k_doc), &opts, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    YAMD_CHECK_STR(err, "");
    YAMD_CHECK(out_len > 1000);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        int catalog = io_pdf_find_obj(&pdf, "/Type /Catalog");
        int pages = io_pdf_find_obj(&pdf, "/Type /Pages");
        int type0 = io_pdf_find_obj(&pdf, "/Subtype /Type0");
        int cid = io_pdf_find_obj(&pdf, "/Subtype /CIDFontType2");
        int desc = io_pdf_find_obj(&pdf, "/Type /FontDescriptor");
        int file = io_pdf_find_obj(&pdf, "/Length1 ");
        int tu = io_pdf_find_obj(&pdf, "beginbfchar");
        int content = io_pdf_find_obj(&pdf, " Tj ET");
        YAMD_CHECK_INT(io_pdf_page_count(&pdf), 1);
        YAMD_CHECK(catalog > 0);
        YAMD_CHECK(pages > 0);
        YAMD_CHECK(type0 > 0);
        YAMD_CHECK(cid > 0);
        YAMD_CHECK(desc > 0);
        YAMD_CHECK(file > 0);
        YAMD_CHECK(tu > 0);
        YAMD_CHECK(content > 0);
        if (pages) {
            YAMD_CHECK(io_pdf_obj_has(&pdf, pages, "/Count 1"));
            YAMD_CHECK(io_pdf_obj_has(&pdf, pages, "/MediaBox [0 0 595.28 841.89]"));
        }
        if (type0) {
            YAMD_CHECK(io_pdf_obj_has(&pdf, type0, "/Encoding /Identity-H"));
            YAMD_CHECK(io_pdf_obj_has(&pdf, type0, "/DescendantFonts"));
        }
        if (cid) YAMD_CHECK(io_pdf_obj_has(&pdf, cid, "/CIDToGIDMap /Identity >>"));
        if (file) {
            size_t ol = 0, sp = 0, ln1 = 0;
            const unsigned char *od = io_pdf_obj(&pdf, file, &ol);
            const char *lp, *stp;
            yamd_face *sface = NULL;
            YAMD_CHECK(io_pdf_obj_has(&pdf, file, "stream"));
            YAMD_CHECK(io_pdf_obj_has(&pdf, file, "/Filter /FlateDecode"));
            stp = od ? strstr((const char *)od, "\nstream\n") : NULL;
            if (stp) sp = (size_t)(stp - (const char *)od) + 8u;
            lp = od ? strstr((const char *)od, "/Length1 ") : NULL;
            if (lp) ln1 = (size_t)strtoul(lp + 9, NULL, 10);
            YAMD_CHECK(sp > 0 && ln1 > 0 && sp + ln1 <= ol);
            if (sp > 0 && ln1 > 0 && sp + ln1 <= ol) {
                YAMD_CHECK(od[sp] == 0 && od[sp + 1] == 1 && od[sp + 2] == 0 && od[sp + 3] == 0);
                YAMD_CHECK_INT(yamd_face_load_memory(od + sp, ln1, &sface, NULL), 0);
            }
            if (sface) {
                YAMD_CHECK_INT(yamd_face_glyph_count(sface), yamd_face_glyph_count(face));
                YAMD_CHECK_INT((int)yamd_face_glyph(sface, 'A'), (int)yamd_face_glyph(face, 'A'));
                YAMD_CHECK(yamd_face_glyph(sface, 'A') > 0);
                YAMD_CHECK_INT(yamd_face_has_outlines(sface), 1);
                yamd_face_free(sface);
            }
        }
        if (tu) YAMD_CHECK(io_pdf_obj_has(&pdf, tu, "beginbfchar"));
        YAMD_CHECK(io_pdf_has(&pdf, "trailer\n<< /Size "));
        YAMD_CHECK(io_pdf_has(&pdf, "/Root 1 0 R /Info 3 0 R"));
        YAMD_CHECK(io_pdf_has(&pdf, "%%EOF\n"));
        /* Every xref offset resolves to its own "id 0 obj" header. */
        for (i = 1; i <= pdf.count; i++) {
            size_t len = 0;
            YAMD_CHECK(io_pdf_obj(&pdf, i, &len) != NULL);
            YAMD_CHECK(len > 0);
        }
        /* Metadata defaults to "Document" and the creator strings. */
        YAMD_CHECK(io_pdf_has(&pdf, "/Title (Document)"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Creator (YaMD) /Producer (YaMD)"));
        io_pdf_free(&pdf);
    }
    free(out);

    /* Letter paper with asymmetric margins and a custom size. */
    {
        static const char *const k_small = "ABC";
        yamd_pdf_options_init(&opts);
        opts.paper = "letter";
        opts.margins = "10,20,30,40";
        opts.title = "My PDF";
        opts.author = "Me";
        opts.subject = "Subj";
        opts.keywords = "k1 k2";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_small, strlen(k_small), &opts, NULL, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            int pages = io_pdf_find_obj(&pdf, "/Type /Pages");
            int info = io_pdf_find_obj(&pdf, "/Author (Me)");
            YAMD_CHECK(pages > 0);
            if (pages) {
                YAMD_CHECK(io_pdf_obj_has(&pdf, pages, "/MediaBox [0 0 612.00 792.00]"));
            }
            YAMD_CHECK(info > 0);
            YAMD_CHECK(io_pdf_has(&pdf, "/Title (My PDF)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Subject (Subj)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Keywords (k1 k2)"));
            /* Helvetica fallback is used when no font chain is supplied. */
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Helvetica"));
            YAMD_CHECK(io_pdf_has(&pdf, "/WinAnsiEncoding"));
            YAMD_CHECK(io_pdf_has(&pdf, "1 0 0 1 40.00 "));
            io_pdf_free(&pdf);
        }
        free(out);
    }
    {
        yamd_pdf_options_init(&opts);
        opts.dark = 1;
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf("ABC", 3, &opts, NULL, NULL, NULL, NULL, &out, &out_len,
                                       err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "0.051 0.067 0.090 rg 0.00 0.00 595.28 841.89 re f"));
            io_pdf_free(&pdf);
        }
        free(out);
    }
    {
        yamd_pdf_options_init(&opts);
        opts.paper = "300x400";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf("ABC", 3, &opts, NULL, NULL, NULL, NULL, &out, &out_len,
                                       err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            int pages = io_pdf_find_obj(&pdf, "/Type /Pages");
            if (pages) YAMD_CHECK(io_pdf_obj_has(&pdf, pages, "/MediaBox [0 0 300.00 400.00]"));
            io_pdf_free(&pdf);
        }
        free(out);
    }

    /* Invalid options and arguments. */
    out = NULL;
    out_len = 0;
    yamd_pdf_options_init(&opts);
    opts.paper = "bogus";
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, &opts, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid PDF paper");
    YAMD_CHECK(out == NULL);
    yamd_pdf_options_init(&opts);
    opts.margins = "bad";
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, &opts, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid PDF margins");
    opts.margins = "100,100,500,500";
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, &opts, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid PDF margins");
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, NULL, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   1);
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_export_pdf(NULL, 0, NULL, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_count(&pdf), 1);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_export_pdf(NULL, 3, NULL, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, NULL, NULL, NULL, NULL, NULL, NULL, &out_len, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_pdf("x", 1, NULL, NULL, NULL, NULL, NULL, &out, NULL, err,
                                   sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid output");

    /* Mid-export cancellation is polled after layout. */
    out = NULL;
    out_len = 0;
    YAMD_CHECK_INT(yamd_export_pdf(k_doc, strlen(k_doc), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    free(out);
    out = NULL;
    {
        int c2 = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_doc, strlen(k_doc), NULL, chain, NULL,
                                       io_pdf_count_cancel, &c2, &out, &out_len, err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        YAMD_CHECK_INT(c2, 2);
    }
    (void)calls;

    /* File export is atomic; a cancelled write leaves no file. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/out.pdf", dir);
    YAMD_CHECK_INT(yamd_export_pdf_file(k_doc, strlen(k_doc), NULL, chain, NULL, path, NULL,
                                        NULL, err, sizeof err),
                   1);
    {
        char *disk = io_read_bytes(path, &out_len);
        YAMD_CHECK(disk != NULL);
        if (disk) {
            YAMD_CHECK(memcmp(disk, "%PDF-1.7", 8) == 0);
            free(disk);
        }
    }
    {
        char cancel_path[1100];
        snprintf(cancel_path, sizeof cancel_path, "%s/cancel.pdf", dir);
        calls = 0;
        YAMD_CHECK_INT(yamd_export_pdf_file(k_doc, strlen(k_doc), NULL, chain, NULL, cancel_path,
                                            io_pdf_test_cancel, &calls, err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        {
            FILE *f = fopen(cancel_path, "rb");
            YAMD_CHECK(f == NULL);
            if (f) fclose(f);
        }
    }
    YAMD_CHECK_INT(yamd_export_pdf_file(k_doc, strlen(k_doc), NULL, chain, NULL,
                                        "/no_such_dir/x.pdf", NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');
    YAMD_CHECK_INT(yamd_export_pdf_file(k_doc, strlen(k_doc), NULL, chain, NULL, "", NULL, NULL,
                                        err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");

    /* Synthetic bold/italic and the theme file cascade reach the content. */
    {
        static const char *const k_styled = "**ABC** *ABC*\n";
        static const char *const k_code = "```\nABC\n```\n";
        char tdir[1100], tcss[1200];
        static const char k_css[] = ".md-fences { background-color: #123456; }\n";
        yamd_pdf_options o2;
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_styled, strlen(k_styled), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "2 Tr"));
            YAMD_CHECK(io_pdf_has(&pdf, "1 0 0.21 1"));
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        snprintf(tdir, sizeof tdir, "%s/themes", dir);
        snprintf(tcss, sizeof tcss, "%s/themes/custom.css", dir);
        YAMD_CHECK_INT(io_mkdir_one(tdir), 0);
        YAMD_CHECK_INT(io_write_bytes(tcss, k_css, strlen(k_css)), 1);
        yamd_pdf_options_init(&o2);
        o2.themes_dir = tdir;
        o2.theme_name = "custom";
        YAMD_CHECK_INT(yamd_export_pdf(k_code, strlen(k_code), &o2, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "0.071 0.204 0.337 rg"));
            io_pdf_free(&pdf);
        }
        free(out);
    }

    yamd_test_temp_cleanup(dir);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* Counts non-overlapping occurrences of `needle` in `hay`. */
static int io_count_substr(const char *hay, const char *needle) {
    int count = 0;
    size_t n = strlen(needle);
    const char *p = hay;
    while ((p = strstr(p, needle)) != NULL) {
        count++;
        p += n;
    }
    return count;
}

/* TC-IO-004: PDF text extraction. The embedded TrueType face is referenced by
 * glyph ids (Identity-H) and mapped back to Unicode through ToUnicode; the
 * extracted text matches the source lines exactly, with headings, emphasis and
 * paragraphs. Without a font chain the built-in Helvetica path still carries
 * ASCII text. */
static void case_pdf_text(void) {
    static const char *const k_doc = "# ABC\n\nPDF Hello\n\nABC D\n\n**ABC**\n";
    yamd_face *face = io_pdf_make_face();
    yamd_font_chain *chain = yamd_font_chain_new();
    unsigned char *out = NULL;
    size_t out_len = 0;
    char err[256], text[1024];
    io_pdf pdf;
    YAMD_CHECK(face != NULL);
    YAMD_CHECK(chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);
    YAMD_CHECK_INT(yamd_export_pdf(k_doc, strlen(k_doc), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK(io_pdf_has(&pdf, "<0002> <0041>"));
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK_STR(text, "ABC\nPDF Hello\nABC D\nABC\n");
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, -1, text, sizeof text), 0);
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 0);
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, NULL, 10), 0);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    out_len = 0;
    YAMD_CHECK_INT(yamd_export_pdf("PDF Hello\n", 10, NULL, NULL, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK_STR(text, "PDF Hello\n");
        io_pdf_free(&pdf);
    }
    free(out);
    /* Strict mode skips a leading front matter block. */
    {
        static const char *const k_fm = "---\ntitle: x\n---\n\nPDF Hello\n";
        yamd_pdf_options o;
        yamd_pdf_options_init(&o);
        o.strict = 1;
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_fm, strlen(k_fm), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK_STR(text, "PDF Hello\n");
            io_pdf_free(&pdf);
        }
        free(out);
    }
    /* Common math/Greek characters missing from the font fall back to the
     * built-in Symbol font instead of a question mark; unknown characters still
     * become '?'. */
    {
        static const char *const k_sym = "α + β → ∑\n";
        static const char *const k_ops = "≤ ≥ ≠ ∞\n";
        static const char *const k_more = "ϑ ⇑ −\n";
        static const char *const k_angles = "⟨⟩⋅Ω〈〉\n";
        static const char *const k_unknown = "中\n";
        yamd_pdf_options o;
        yamd_pdf_options_init(&o);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_sym, strlen(k_sym), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Symbol"));
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Helvetica"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strchr(text, 'a') != NULL);
            YAMD_CHECK(strchr(text, 'b') != NULL);
            YAMD_CHECK(strstr(text, "\xAE") != NULL);
            YAMD_CHECK(strstr(text, "\xE5") != NULL);
            YAMD_CHECK(strchr(text, '?') == NULL);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_ops, strlen(k_ops), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Symbol"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "\xA3") != NULL);
            YAMD_CHECK(strstr(text, "\xB3") != NULL);
            YAMD_CHECK(strstr(text, "\xB9") != NULL);
            YAMD_CHECK(strstr(text, "\xA5") != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_more, strlen(k_more), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Symbol"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strchr(text, 'J') != NULL);
            YAMD_CHECK(strstr(text, "\xDD") != NULL);
            YAMD_CHECK(strchr(text, '-') != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_angles, strlen(k_angles), &o, NULL, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Symbol"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK_INT(io_count_substr(text, "\xE1"), 2);
            YAMD_CHECK_INT(io_count_substr(text, "\xF1"), 2);
            YAMD_CHECK(strstr(text, "\xD7") != NULL);
            YAMD_CHECK(strchr(text, 'W') != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_unknown, strlen(k_unknown), &o, NULL, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_FALSE(io_pdf_has(&pdf, "/BaseFont /Symbol"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strchr(text, '?') != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        {
            static const char *const k_mixed = "A α B\n";
            YAMD_CHECK_INT(yamd_export_pdf(k_mixed, strlen(k_mixed), &o, chain, NULL, NULL, NULL,
                                           &out, &out_len, err, sizeof err),
                           1);
            YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
            if (pdf.data) {
                YAMD_CHECK(io_pdf_has(&pdf, "/BaseFont /Symbol"));
                YAMD_CHECK(io_pdf_has(&pdf, "/Subtype /Type0"));
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "A") != NULL);
                YAMD_CHECK(strstr(text, "B") != NULL);
                YAMD_CHECK(strchr(text, 'a') != NULL);
                io_pdf_free(&pdf);
            }
            free(out);
            out = NULL;
            out_len = 0;
        }
    }
    /* Strict mode also disables Typora highlight marks. */
    {
        static const char *const k_mark = "==ABC==\n";
        yamd_pdf_options o;
        out = NULL;
        out_len = 0;
        yamd_pdf_options_init(&o);
        YAMD_CHECK_INT(yamd_export_pdf(k_mark, strlen(k_mark), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "1.000 0.973 0.773 rg"));
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        o.strict = 1;
        YAMD_CHECK_INT(yamd_export_pdf(k_mark, strlen(k_mark), &o, NULL, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_FALSE(io_pdf_has(&pdf, "1.000 0.973 0.773 rg"));
            io_pdf_free(&pdf);
        }
        free(out);
    }
    /* Math blocks now occupy real space and paginate like any other block. */
    {
        static const char k_math_blk[] = "$$\n\\frac{A}{B}\n$$\n\n";
        size_t blk_len = sizeof k_math_blk - 1;
        size_t total = 40 * blk_len + 10;
        char *doc = (char *)malloc(total);
        size_t at = 0, k;
        yamd_pdf_options o;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            int pages;
            for (k = 0; k < 40; k++) {
                memcpy(doc + at, k_math_blk, blk_len);
                at += blk_len;
            }
            memcpy(doc + at, "PDF Hello\n", 10);
            at += 10;
            yamd_pdf_options_init(&o);
            out = NULL;
            out_len = 0;
            YAMD_CHECK_INT(yamd_export_pdf(doc, at, &o, NULL, NULL, NULL, NULL, &out, &out_len,
                                           err, sizeof err),
                           1);
            YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
            if (pdf.data) {
                pages = io_pdf_page_count(&pdf);
                YAMD_CHECK(pages > 1);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, pages - 1, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "PDF Hello") != NULL);
                io_pdf_free(&pdf);
            }
            free(out);
            free(doc);
        }
    }
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* TC-IO-005: pagination. A document longer than one page spills lines onto
 * following pages in order; header/footer templates expand {title}, {page} and
 * {pages}; the level-1 heading page break option moves each h1 (and what
 * follows) onto a new page while h2 and body text stay in flow. */
static void case_pdf_pagination(void) {
    /* FR-IO-001 */
    char err[256], *doc, *p;
    size_t doc_len = 0;
    unsigned char *out = NULL;
    size_t out_len = 0;
    yamd_pdf_options opts;
    io_pdf pdf;
    char text[2048], all[8192];
    int i, pages, total = 0;
    yamd_face *face = io_pdf_make_face();
    yamd_font_chain *chain = yamd_font_chain_new();
    YAMD_CHECK(face != NULL);
    YAMD_CHECK(chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    doc = (char *)malloc(20 * 8 + 1);
    YAMD_CHECK(doc != NULL);
    if (!doc) {
        yamd_font_chain_free(chain);
        yamd_face_free(face);
        return;
    }
    p = doc;
    for (i = 0; i < 20; i++) {
        memcpy(p, "ABC D\n\n", 7);
        p += 7;
    }
    *p = '\0';
    doc_len = (size_t)(p - doc);

    yamd_pdf_options_init(&opts);
    opts.paper = "200x160";
    opts.margins = "10";
    YAMD_CHECK_INT(yamd_export_pdf(doc, doc_len, &opts, chain, NULL, NULL, NULL, &out, &out_len,
                                   err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    all[0] = '\0';
    if (pdf.data) {
        pages = io_pdf_page_count(&pdf);
        YAMD_CHECK(pages >= 3);
        for (i = 0; i < pages && i < 20; i++) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, i, text, sizeof text), 1);
            YAMD_CHECK(text[0] != '\0');
            YAMD_CHECK(strstr(text, "ABC D") != NULL);
            if (strlen(all) + strlen(text) + 1 < sizeof all) strcat(all, text);
        }
        YAMD_CHECK_INT(io_count_substr(all, "ABC D"), 20);
        YAMD_CHECK(io_count_substr(text, "ABC D") < 20);
        io_pdf_free(&pdf);
    }
    free(out);
    free(doc);

    /* Header and footer templates, on a two-page document. */
    {
        static const char *const k_md =
            "# ABC\n\nPDF Hello\n\nABC D\n\nABC D\n\nABC D\n\nABC D\n\n"
            "ABC D\n\nABC D\n\nABC D\n\n# Hello\n\nABC D\n";
        yamd_pdf_options_init(&opts);
        opts.paper = "200x120";
        opts.margins = "10";
        opts.header = "H {title} {page}/{pages}";
        opts.footer = "F {page} of {pages}";
        opts.title = "Doc";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_md, strlen(k_md), &opts, chain, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            pages = io_pdf_page_count(&pdf);
            YAMD_CHECK(pages >= 2);
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            {
                char expect[64];
                snprintf(expect, sizeof expect, "H Doc 1/%d", pages);
                YAMD_CHECK(strstr(text, expect) != NULL);
                YAMD_CHECK(strstr(text, "F 1 of ") != NULL);
            }
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 1);
            {
                char expect[64];
                snprintf(expect, sizeof expect, "H Doc 2/%d", pages);
                YAMD_CHECK(strstr(text, expect) != NULL);
                YAMD_CHECK(strstr(text, "F 2 of ") != NULL);
            }
            io_pdf_free(&pdf);
        }
        free(out);
    }

    /* Level-1 heading page break: off keeps one page; on starts a new page
     * before the second h1. */
    {
        static const char *const k_md =
            "# ABC\n\nPDF\n\n## Hello\n\nABC\n\n# eell\n\nABC\n";
        int pages_off, pages_on;
        yamd_pdf_options_init(&opts);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_md, strlen(k_md), &opts, chain, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        pages_off = pdf.data ? io_pdf_page_count(&pdf) : 0;
        if (pdf.data) io_pdf_free(&pdf);
        free(out);
        YAMD_CHECK_INT(pages_off, 1);

        yamd_pdf_options_init(&opts);
        opts.page_break_before_h1 = 1;
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_md, strlen(k_md), &opts, chain, NULL, NULL, NULL, &out,
                                       &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        pages_on = pdf.data ? io_pdf_page_count(&pdf) : 0;
        YAMD_CHECK_INT(pages_on, 2);
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "ABC") != NULL);
            YAMD_CHECK(strstr(text, "PDF") != NULL);
            YAMD_CHECK(strstr(text, "Hello") != NULL);
            YAMD_CHECK(strstr(text, "eell") == NULL);
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "eell") != NULL);
            YAMD_CHECK(strstr(text, "ABC") != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    (void)total;
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* TC-006: pictures, links and bookmarks in PDF. A local PNG becomes an image
 * XObject drawn by the page; a missing image falls back to its alt text;
 * external links become URI annotations and internal anchors become
 * destinations at the heading; unsafe schemes are dropped; bookmarks list the
 * headings with titles and destinations. */
static void case_pdf_extras(void) {
    /* FR-IO-001 */
    char dir[1024], pic[1100], err[256], text[2048];
    unsigned char pixels[4 * 4 * 3];
    unsigned char *filtered = NULL, *png = NULL;
    size_t filtered_len = 0, png_len = 0;
    yamd_image_cache *cache;
    yamd_face *face = io_pdf_make_face();
    yamd_font_chain *chain = yamd_font_chain_new();
    yamd_pdf_options opts;
    unsigned char *out = NULL;
    size_t out_len = 0;
    io_pdf pdf;
    static const char *const k_md =
        "# ABC\n\n"
        "[PDF](https://example.com) [ABC](#abc) [PDF](javascript:alert(1)) "
        "[PDF](vbscript:msgbox(1)) [PDF](data:text/html,x)\n\n"
        "![pic](pic.png)\n\n"
        "![pic2](pic.png)\n\n"
        "![eell](missing.png)\n\n"
        "## Hello\n";
    int i, count = 0;

    YAMD_CHECK(face != NULL);
    YAMD_CHECK(chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    for (i = 0; i < 4 * 4; i++) {
        pixels[i * 3] = 200;
        pixels[i * 3 + 1] = 50;
        pixels[i * 3 + 2] = 10;
    }
    filtered = png_fixture_filter(pixels, 4 * 3, 4, 3, NULL, &filtered_len);
    YAMD_CHECK(filtered != NULL);
    if (filtered) {
        png = png_fixture_build(4, 4, 8, 2, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                PNG_FIXTURE_ZIP_STORED, &png_len);
        free(filtered);
    }
    YAMD_CHECK(png != NULL);
    snprintf(pic, sizeof pic, "%s/pic.png", dir);
    if (png) YAMD_CHECK_INT(io_write_bytes(pic, png, png_len), 1);
    free(png);
    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (!cache) {
        yamd_test_temp_cleanup(dir);
        yamd_font_chain_free(chain);
        yamd_face_free(face);
        return;
    }
    YAMD_CHECK_INT(yamd_image_cache_set_base_dir(cache, dir), 1);

    yamd_pdf_options_init(&opts);
    opts.title = "My PDF";
    opts.author = "Me";
    opts.subject = "Subj";
    opts.keywords = "k1 k2";
    opts.base_dir = dir;
    YAMD_CHECK_INT(yamd_export_pdf(k_md, strlen(k_md), &opts, chain, cache, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        int image_obj = io_pdf_find_obj(&pdf, "/Subtype /Image");
        int link_obj = io_pdf_find_obj(&pdf, "/Subtype /Link");
        int outline_obj = io_pdf_find_obj(&pdf, "/Type /Outlines");
        YAMD_CHECK(image_obj > 0);
        YAMD_CHECK(link_obj > 0);
        YAMD_CHECK(outline_obj > 0);
        if (image_obj) {
            YAMD_CHECK(io_pdf_obj_has(&pdf, image_obj, "/Width 4"));
            YAMD_CHECK(io_pdf_obj_has(&pdf, image_obj, "/Height 4"));
            YAMD_CHECK(io_pdf_obj_has(&pdf, image_obj, "/ColorSpace /DeviceRGB"));
        }
        YAMD_CHECK(io_pdf_has(&pdf, "/Im1 Do"));
        YAMD_CHECK(io_pdf_has(&pdf, "/URI (https://example.com)"));
        YAMD_CHECK_FALSE(io_pdf_has(&pdf, "javascript:"));
        YAMD_CHECK_FALSE(io_pdf_has(&pdf, "vbscript:"));
        YAMD_CHECK_FALSE(io_pdf_has(&pdf, "data:text"));
        YAMD_CHECK_INT(io_pdf_count(&pdf, "/Subtype /Link"), 2);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "/Dest ["), 3);
        YAMD_CHECK(io_pdf_has(&pdf, "/Dest ["));
        YAMD_CHECK(io_pdf_has(&pdf, "/Outlines "));
        YAMD_CHECK(io_pdf_has(&pdf, "/PageMode /UseOutlines"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Title (ABC)"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Title (Hello)"));
        if (outline_obj) YAMD_CHECK(io_pdf_obj_has(&pdf, outline_obj, "/Count 2"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Title (My PDF)"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Author (Me)"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Subject (Subj)"));
        YAMD_CHECK(io_pdf_has(&pdf, "/Keywords (k1 k2)"));
        /* The missing picture becomes alt text on the page. */
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK(strstr(text, "Hello") != NULL);
        YAMD_CHECK(strstr(text, "eell") != NULL);
        /* Exactly one image object was written. */
        for (i = 1; i <= pdf.count; i++) {
            if (io_pdf_obj_has(&pdf, i, "/Subtype /Image")) count++;
        }
        YAMD_CHECK_INT(count, 1);
        io_pdf_free(&pdf);
    }
    free(out);

    /* Bookmarks off: no outline dictionary. */
    yamd_pdf_options_init(&opts);
    opts.bookmarks = 0;
    opts.base_dir = dir;
    out = NULL;
    out_len = 0;
    YAMD_CHECK_INT(yamd_export_pdf(k_md, strlen(k_md), &opts, chain, cache, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_FALSE(io_pdf_has(&pdf, "/Type /Outlines"));
        YAMD_CHECK_FALSE(io_pdf_has(&pdf, "/PageMode /UseOutlines"));
        io_pdf_free(&pdf);
    }
    free(out);

    /* Oversized photos are downsampled to their drawn size at ~200 DPI and
     * embedded as DCTDecode JPEG streams that decode at the declared size. */
    {
        unsigned char *rgba = (unsigned char *)malloc(2400u * 1600u * 4u);
        unsigned char *jpg = NULL;
        size_t jlen = 0;
        uint32_t seed = 7u;
        char photo_path[1100], md_src[256];
        if (rgba) {
            size_t k;
            for (k = 0; k < 2400u * 1600u; k++) {
                seed = seed * 1664525u + 1013904223u;
                rgba[k * 4u] = (unsigned char)(seed >> 24);
                rgba[k * 4u + 1] = (unsigned char)(seed >> 16);
                rgba[k * 4u + 2] = (unsigned char)(seed >> 8);
                rgba[k * 4u + 3u] = 255u;
            }
            YAMD_CHECK_INT(yamd_jpeg_encode(rgba, 2400, 1600, 90, &jpg, &jlen), 0);
            free(rgba);
        }
        snprintf(photo_path, sizeof photo_path, "%s/photo.jpg", dir);
        if (jpg) YAMD_CHECK_INT(io_write_bytes(photo_path, jpg, jlen), 1);
        free(jpg);
        snprintf(md_src, sizeof md_src, "# Photo\n\n![p](photo.jpg)\n");
        opts.base_dir = dir;
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(md_src, strlen(md_src), &opts, chain, cache, NULL, NULL,
                                       &out, &out_len, err, sizeof err), 1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            int big_obj = io_pdf_find_obj(&pdf, "/Subtype /Image");
            int w = 0, h = 0;
            YAMD_CHECK(big_obj > 0);
            if (big_obj) {
                size_t ol = 0;
                const unsigned char *od = io_pdf_obj(&pdf, big_obj, &ol);
                const char *wd = od ? strstr((const char *)od, "/Width ") : NULL;
                const char *hd = od ? strstr((const char *)od, "/Height ") : NULL;
                YAMD_CHECK(io_pdf_obj_has(&pdf, big_obj, "/Filter /DCTDecode"));
                YAMD_CHECK_FALSE(io_pdf_obj_has(&pdf, big_obj, "/Filter /FlateDecode"));
                if (wd) w = atoi(wd + 7);
                if (hd) h = atoi(hd + 8);
                YAMD_CHECK(w > 0 && w < 2400 && h > 0 && h < 1600);
                if (od && w > 0 && h > 0) {
                    const char *stp = strstr((const char *)od, "\nstream\n");
                    const char *lp = strstr((const char *)od, "/Length ");
                    if (stp && lp) {
                        size_t ln = (size_t)strtoul(lp + 8, NULL, 10);
                        size_t start = (size_t)(stp - (const char *)od) + 8u;
                        double jw = 0, jh = 0;
                        YAMD_CHECK(ln > 0 && start + ln <= ol);
                        if (ln > 0 && start + ln <= ol) {
                            YAMD_CHECK_INT(yamd_jpeg_probe(od + start, ln, &jw, &jh), 1);
                            YAMD_CHECK((int)jw == w && (int)jh == h);
                        }
                    }
                }
            }
            io_pdf_free(&pdf);
        }
        free(out);
    }
    yamd_image_cache_free(cache);
    yamd_test_temp_cleanup(dir);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* TC-IO-019: PDF export through the Export dialog. Selecting PDF shows its
 * options (paper, margins, page break before H1, bookmarks, header/footer
 * templates, metadata); Export opens the PDF save picker and writes a real
 * PDF with those options; the settings are remembered in config.jsonc;
 * Export with last settings writes the sibling .pdf directly; invalid options
 * are reported by the worker without writing; front matter PDF overrides
 * reach the dialog and the exported file. */
static void case_export_pdf_dialog(void) {
    /* FR-IO-001 */
    char dir[1024], docs[1100], note[1200], cfg[1100], out_pdf[1300], direct[1300], bad[1300];
    char fm_pdf[1300], themes[1100], tcss[1200];
    static const char *const k_note = "# PDF Title\n\nHello PDF\n\n# Second\n\nMore PDF\n";
    static const char *const k_fm =
        "---\n"
        "yamd-export-format: pdf\n"
        "yamd-export-theme: custom\n"
        "yamd-export-paper: a5\n"
        "yamd-export-margins: 10\n"
        "yamd-export-page-break-h1: true\n"
        "yamd-export-bookmarks: false\n"
        "yamd-export-header: H {page}\n"
        "yamd-export-footer: F {page}\n"
        "yamd-export-title: FM Title\n"
        "yamd-export-author: FM Author\n"
        "yamd-export-subject: FM Subject\n"
        "yamd-export-keywords: FM Keys\n"
        "---\n"
        "\n"
        "# FM Head\n"
        "\n"
        "PDF\n"
        "\n"
        "```\nABC\n```\n";
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    io_pdf pdf;
    char text[1024];
    char *disk;
    size_t disk_len = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_pdf, sizeof out_pdf, "%s/out.pdf", docs);
    snprintf(direct, sizeof direct, "%s/note.pdf", docs);
    snprintf(bad, sizeof bad, "%s/bad.pdf", docs);
    snprintf(fm_pdf, sizeof fm_pdf, "%s/fm.pdf", docs);
    snprintf(themes, sizeof themes, "%s/themes", dir);
    snprintf(tcss, sizeof tcss, "%s/themes/custom.css", dir);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    YAMD_CHECK_INT(io_mkdir_one(themes), 0);
    YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    {
        static const char k_css[] = ".md-fences { background-color: #123456; }\n";
        YAMD_CHECK_INT(io_write_bytes(tcss, k_css, strlen(k_css)), 1);
    }

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    /* Dialog: PDF is available, its controls are laid out, defaults shown. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "PDF"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_PDF);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-paper", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-margins", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-header", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-footer", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-title", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-author", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-subject", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-pdf-keywords", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Page break before H1", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "Bookmarks", 0x5D17C002u).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_work.pdf_paper, "a4");
    YAMD_CHECK_STR(app.shell.export_work.pdf_margins, "57");
    YAMD_CHECK_INT(app.shell.export_work.pdf_bookmarks, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_page_break_h1, 0);

    /* Edit every option; switches toggle independently. */
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-paper", "letter"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-margins", "20"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-header", "H {title} {page}/{pages}"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-footer", "F {page}/{pages}"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-title", "My PDF"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-author", "Me"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-subject", "Subj"));
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-keywords", "k1 k2"));
    YAMD_CHECK(io_export_toggle(&app, ui, "Page break before H1"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_bookmarks, 1);
    YAMD_CHECK(io_export_toggle(&app, ui, "Bookmarks"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_bookmarks, 0);
    YAMD_CHECK(io_export_toggle(&app, ui, "Bookmarks"));
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_bookmarks, 1);

    /* Export opens the PDF picker with note.pdf; the written file reflects
     * every option and the document is untouched. */
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export PDF", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.pdf");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export PDF", "out.pdf"));
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "Exported out.pdf");
    disk = io_read_bytes(out_pdf, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK_INT(io_pdf_load(&pdf, (unsigned char *)disk, disk_len), 1);
        if (pdf.data) {
            int pages = io_pdf_page_count(&pdf);
            int outlines = io_pdf_find_obj(&pdf, "/Type /Outlines");
            YAMD_CHECK_INT(pages, 2);
            YAMD_CHECK(outlines > 0);
            YAMD_CHECK(io_pdf_has(&pdf, "/MediaBox [0 0 612.00 792.00]"));
            YAMD_CHECK(io_pdf_has(&pdf, "1 0 0 1 20.00 "));
            YAMD_CHECK(io_pdf_has(&pdf, "/Title (My PDF)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Author (Me)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Subject (Subj)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Keywords (k1 k2)"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "PDF Title") != NULL);
            YAMD_CHECK(strstr(text, "Hello PDF") != NULL);
            YAMD_CHECK(strstr(text, "H My PDF 1/2") != NULL);
            YAMD_CHECK(strstr(text, "F 1/2") != NULL);
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "Second") != NULL);
            YAMD_CHECK(strstr(text, "H My PDF 2/2") != NULL);
            YAMD_CHECK(strstr(text, "F 2/2") != NULL);
            io_pdf_free(&pdf);
        }
        free(disk);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_PDF);
    YAMD_CHECK_STR(app.settings.export_opts.pdf_paper, "letter");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_margins, "20");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_header, "H {title} {page}/{pages}");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_footer, "F {page}/{pages}");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_title, "My PDF");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_author, "Me");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_subject, "Subj");
    YAMD_CHECK_STR(app.settings.export_opts.pdf_keywords, "k1 k2");
    YAMD_CHECK_INT(app.settings.export_opts.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(app.settings.export_opts.pdf_bookmarks, 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_PDF);
    YAMD_CHECK_STR(loaded.export_opts.pdf_paper, "letter");
    YAMD_CHECK_STR(loaded.export_opts.pdf_margins, "20");
    YAMD_CHECK_STR(loaded.export_opts.pdf_header, "H {title} {page}/{pages}");
    YAMD_CHECK_STR(loaded.export_opts.pdf_footer, "F {page}/{pages}");
    YAMD_CHECK_STR(loaded.export_opts.pdf_title, "My PDF");
    YAMD_CHECK_STR(loaded.export_opts.pdf_author, "Me");
    YAMD_CHECK_STR(loaded.export_opts.pdf_subject, "Subj");
    YAMD_CHECK_STR(loaded.export_opts.pdf_keywords, "k1 k2");
    YAMD_CHECK_INT(loaded.export_opts.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(loaded.export_opts.pdf_bookmarks, 1);

    /* Export with last settings writes the sibling note.pdf directly. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.pdf");
    {
        char *d = io_read_bytes(direct, &disk_len);
        YAMD_CHECK(d != NULL);
        if (d) {
            YAMD_CHECK(memcmp(d, "%PDF-1.7", 8) == 0);
            free(d);
        }
    }

    /* Invalid PDF options fail on the worker and write nothing. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_input(&app, ui, "export-pdf-paper", "bogus"));
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export PDF", "bad.pdf"));
    YAMD_CHECK_STR(app.message, "invalid PDF paper");
    {
        FILE *f = fopen(bad, "rb");
        YAMD_CHECK(f == NULL);
        if (f) fclose(f);
    }
    YAMD_CHECK_STR(app.settings.export_opts.pdf_paper, "letter");

    /* Front matter PDF overrides reach the dialog and the exported file. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_fm, strlen(k_fm)));
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_PDF);
    YAMD_CHECK_STR(app.shell.export_work.pdf_paper, "a5");
    YAMD_CHECK_STR(app.shell.export_work.pdf_margins, "10");
    YAMD_CHECK_INT(app.shell.export_work.pdf_page_break_h1, 1);
    YAMD_CHECK_INT(app.shell.export_work.pdf_bookmarks, 0);
    YAMD_CHECK_STR(app.shell.export_work.pdf_header, "H {page}");
    YAMD_CHECK_STR(app.shell.export_work.pdf_footer, "F {page}");
    YAMD_CHECK_STR(app.shell.export_work.pdf_title, "FM Title");
    YAMD_CHECK_STR(app.shell.export_work.pdf_author, "FM Author");
    YAMD_CHECK_STR(app.shell.export_work.pdf_subject, "FM Subject");
    YAMD_CHECK_STR(app.shell.export_work.pdf_keywords, "FM Keys");
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export PDF", "fm.pdf"));
    YAMD_CHECK_STR(app.message, "Exported fm.pdf");
    disk = io_read_bytes(fm_pdf, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK_INT(io_pdf_load(&pdf, (unsigned char *)disk, disk_len), 1);
        if (pdf.data) {
            YAMD_CHECK(io_pdf_has(&pdf, "/MediaBox [0 0 419.53 595.28]"));
            YAMD_CHECK(io_pdf_has(&pdf, "1 0 0 1 10.00 "));
            YAMD_CHECK(io_pdf_has(&pdf, "/Title (FM Title)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Author (FM Author)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Subject (FM Subject)"));
            YAMD_CHECK(io_pdf_has(&pdf, "/Keywords (FM Keys)"));
            YAMD_CHECK_FALSE(io_pdf_has(&pdf, "/Type /Outlines"));
            YAMD_CHECK(io_pdf_has(&pdf, "0.071 0.204 0.337 rg"));
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "FM Head") != NULL);
            YAMD_CHECK(strstr(text, "H 1") != NULL);
            YAMD_CHECK(strstr(text, "F 1") != NULL);
            io_pdf_free(&pdf);
        }
        free(disk);
    }
    YAMD_CHECK_STR(app.settings.export_opts.pdf_title, "FM Title");

    /* Short window (1080x720, the default startup size): the PDF options are
     * taller than the body budget, so the options pane scrolls inside a capped
     * body, the footer buttons stay inside the window, the bottom fields are
     * reached by wheel scrolling and stay clickable, and changing the format
     * scrolls the body back to the top. */
    yamd_ui_destroy(ui);
    ui = yamd_ui_create(1080, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_rect body, r_export, r_close, keys;
        int i;
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_export_click(&app, ui, "PDF"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_PDF);
        r_export = io_export_rect(ui, "Export", 0);
        r_close = io_export_rect(ui, "Close", 0);
        YAMD_CHECK(r_export.w > 0.0f && r_export.h > 0.0f);
        YAMD_CHECK(r_export.y + r_export.h <= 720.0f);
        YAMD_CHECK(r_close.w > 0.0f && r_close.h > 0.0f);
        YAMD_CHECK(r_close.y + r_close.h <= 720.0f);
        body = io_export_rect(ui, "export-options-scroll", 0);
        YAMD_CHECK(body.w > 0.0f && body.h > 0.0f);
        YAMD_CHECK(body.y + body.h <= 720.0f);
        /* The keywords field starts below the visible body. */
        keys = io_export_rect(ui, "export-pdf-keywords", 0);
        YAMD_CHECK(keys.w > 0.0f && keys.h > 0.0f);
        YAMD_CHECK(keys.y >= body.y + body.h - 1.0f);
        for (i = 0; i < 6; i++) {
            cui_input_mouse_move(ctx, body.x + body.w - 4.0f, body.y + body.h * 0.5f);
            io_frame_n(&app, ui, 2);
            cui_input_scroll(ctx, 0.0f, -30.0f);
            io_frame_n(&app, ui, 24);
        }
        keys = io_export_rect(ui, "export-pdf-keywords", 0);
        YAMD_CHECK(keys.y >= body.y - 1.0f);
        YAMD_CHECK(keys.y + keys.h <= body.y + body.h + 1.0f);
        /* Clicking the revealed field focuses it and typing edits it. */
        io_click_at(&app, ui, keys.x + keys.w * 0.5f, keys.y + keys.h * 0.5f);
        io_frame_n(&app, ui, 1);
        io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
        io_frame(&app, ui);
        io_release_mods(ui);
        cui_input_text(ctx, "kw1 kw2");
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.export_work.pdf_keywords, "kw1 kw2");
        /* Switching to a shorter format resets the scroll to the top. */
        YAMD_CHECK(io_export_click(&app, ui, "LaTeX"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_LATEX);
        {
            cui_rect first = io_export_rect(ui, "export-formats", 0);
            body = io_export_rect(ui, "export-options-scroll", 0);
            YAMD_CHECK(first.w > 0.0f && body.w > 0.0f);
        }
        YAMD_CHECK(io_export_click(&app, ui, "PDF"));
        io_frame_n(&app, ui, 3);
        keys = io_export_rect(ui, "export-pdf-keywords", 0);
        YAMD_CHECK(keys.y >= body.y + body.h - 1.0f);
        /* Esc still closes the dialog. */
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    }

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* Counts pixels of one theme token in a default 640px image export. */
static int io_image_token_pixels(const char *markdown, yamd_font_chain *chain, int token,
                                 int *out_count) {
    yamd_image_export_options opts;
    yamd_theme light;
    yamd_rgba color;
    unsigned char *out = NULL;
    size_t out_len = 0;
    char err[256];
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *img;
    int x, y, count = 0;
    if (!out_count) return 0;
    *out_count = 0;
    yamd_image_export_options_init(&opts);
    if (!yamd_export_image(markdown, strlen(markdown), &opts, chain, NULL, NULL, NULL, &out,
                           &out_len, err, sizeof err))
        return 0;
    img = yamd_png_decode(out, out_len, &perr);
    free(out);
    if (!img) return 0;
    yamd_theme_init(&light, YAMD_THEME_LIGHT);
    color = yamd_theme_color(&light, (yamd_theme_token)token);
    for (y = 0; y < (int)img->height; y++) {
        for (x = 0; x < (int)img->width; x++) {
            if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == color.r &&
                yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == color.g &&
                yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == color.b)
                count++;
        }
    }
    yamd_image_free(img);
    *out_count = count;
    return 1;
}

/* Rightmost x of pixels of one theme token in a default 640px image export. */
static int io_image_token_max_x(const char *markdown, yamd_font_chain *chain, int token,
                                int *out_max_x) {
    yamd_image_export_options opts;
    yamd_theme light;
    yamd_rgba color;
    unsigned char *out = NULL;
    size_t out_len = 0;
    char err[256];
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *img;
    int x, y, max_x = -1;
    if (!out_max_x) return 0;
    *out_max_x = -1;
    yamd_image_export_options_init(&opts);
    if (!yamd_export_image(markdown, strlen(markdown), &opts, chain, NULL, NULL, NULL, &out,
                           &out_len, err, sizeof err))
        return 0;
    img = yamd_png_decode(out, out_len, &perr);
    free(out);
    if (!img) return 0;
    yamd_theme_init(&light, YAMD_THEME_LIGHT);
    color = yamd_theme_color(&light, (yamd_theme_token)token);
    for (y = 0; y < (int)img->height; y++) {
        for (x = 0; x < (int)img->width; x++) {
            if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == color.r &&
                yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == color.g &&
                yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == color.b && x > max_x)
                max_x = x;
        }
    }
    yamd_image_free(img);
    *out_max_x = max_x;
    return 1;
}

/* TC-IO-007: image export (FR-IO-003, docs/06 §6.5.10). A document rendered
 * through the layout/theme/render pipeline becomes a PNG: the default width is
 * 640 px, the pixel snapshot matches the reading view at the same width and
 * height (including a local image), width/font size/quality/dark theme/theme
 * file/strict mode change the result, invalid options report their reason, and
 * cancellation and the atomic file writer leave no partial target. */
static void case_image_export(void) {
    /* FR-IO-003, FR-IO-008, FR-MATH-005 */
    char dir[1024], path[1100], themes[1100], css_path[1200], err[256];
    yamd_face *face;
    yamd_font_chain *chain;
    yamd_image_export_options opts;
    unsigned char *out = NULL;
    size_t out_len = 0;
    yamd_image *img = NULL;
    yamd_png_error perr = YAMD_PNG_OK;
    static const char *const k_doc =
        "# ABC\n\nABC **ABC** *ABC* `ABC`\n\n```\nABC ABC ABC\n```\n\n> ABC\n\n"
        "| A | B |\n|---|---|\n| A | B |\n\n---\n\nABC\n";
    static const char *const k_doc_img =
        "# ABC\n\nABC\n\n![A](pic.png)\n\n$$\nA^B + \\frac{A}{B}\n$$\n\n"
        "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n\n"
        "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
        "A->>B: ABCD\n```\n\n```\nABC\n```\n";
    static const char *const k_code = "```\nABC ABC ABC\n```\n";
    static const char *const k_fm = "---\ntitle: x\n---\n\nABC\n";
    static const char *const k_body = "ABC\n";
    static const char *const k_mark = "==ABC==\n";
    int default_h = 0;

    yamd_image_export_options_init(&opts);
    YAMD_CHECK_INT(opts.width, YAMD_IMAGE_EXPORT_WIDTH_DEFAULT);
    YAMD_CHECK_INT(opts.width, 640);
    YAMD_CHECK_INT(opts.font_size, 16);
    YAMD_CHECK_INT(opts.quality, 90);
    YAMD_CHECK_INT(opts.dark, 0);
    YAMD_CHECK_INT(opts.strict, 0);
    YAMD_CHECK(opts.base_dir == NULL);
    YAMD_CHECK(opts.themes_dir == NULL);
    YAMD_CHECK(opts.theme_name == NULL);
    yamd_image_export_options_init(NULL);

    /* The PNG encoder itself: a 1x1 round trip and invalid arguments. */
    {
        unsigned char px[4] = {1, 2, 3, 255};
        unsigned char *enc = NULL;
        size_t elen = 0;
        yamd_image *one;
        YAMD_CHECK_INT(yamd_png_encode(px, 1, 1, 90, &enc, &elen), 0);
        YAMD_CHECK(enc != NULL && elen > 8);
        one = yamd_png_decode(enc, elen, &perr);
        YAMD_CHECK(one != NULL);
        if (one) {
            YAMD_CHECK_INT(one->width, 1);
            YAMD_CHECK_INT(one->height, 1);
            YAMD_CHECK_MEM(one->pixels, px, 4);
            yamd_image_free(one);
        }
        free(enc);
        enc = NULL;
        YAMD_CHECK_INT(yamd_png_encode(NULL, 1, 1, 90, &enc, &elen), -1);
        YAMD_CHECK_INT(yamd_png_encode(px, 0, 1, 90, &enc, &elen), -1);
        YAMD_CHECK_INT(yamd_png_encode(px, 1, 0, 90, &enc, &elen), -1);
        YAMD_CHECK_INT(yamd_png_encode(px, 1, 1, 90, NULL, &elen), -1);
        YAMD_CHECK_INT(yamd_png_encode(px, 1, 1, 90, &enc, NULL), -1);
    }

    {
        yamd_image_export_options bad;
        yamd_image_export_options_init(&bad);
        bad.width = 40;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image width");
        YAMD_CHECK(out == NULL);
        bad.width = YAMD_IMAGE_EXPORT_WIDTH_MAX + 1;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image width");
        bad.width = 640;
        bad.font_size = YAMD_IMAGE_EXPORT_FONT_MIN - 1;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image font size");
        bad.font_size = YAMD_IMAGE_EXPORT_FONT_MAX + 1;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image font size");
        bad.font_size = 16;
        bad.quality = 0;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image quality");
        bad.quality = YAMD_IMAGE_EXPORT_QUALITY_MAX + 1;
        YAMD_CHECK_INT(yamd_export_image("x", 1, &bad, NULL, NULL, NULL, NULL, &out, &out_len,
                                         err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image quality");
    }
    YAMD_CHECK_INT(yamd_export_image(NULL, 3, NULL, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                     sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_image("x", 1, NULL, NULL, NULL, NULL, NULL, NULL, &out_len, err,
                                     sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_image("x", 1, NULL, NULL, NULL, NULL, NULL, &out, NULL, err,
                                     sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid output");

    face = io_pdf_make_face();
    chain = yamd_font_chain_new();
    YAMD_CHECK(face != NULL && chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    /* Default export: 640 px wide PNG, page background, content pixels. */
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), NULL, chain, NULL, NULL, NULL, &out,
                                     &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    YAMD_CHECK(out_len > 100);
    YAMD_CHECK(out[0] == 0x89 && out[1] == 'P' && out[2] == 'N' && out[3] == 'G');
    img = yamd_png_decode(out, out_len, &perr);
    YAMD_CHECK(img != NULL);
    if (img) {
        yamd_theme light;
        yamd_rgba page;
        int x, y, ink = 0;
        yamd_theme_init(&light, YAMD_THEME_LIGHT);
        page = yamd_theme_color(&light, YAMD_THEME_BACKGROUND);
        YAMD_CHECK_INT((int)img->width, 640);
        YAMD_CHECK(img->height > 100);
        YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 0), page.r);
        YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 1), page.g);
        YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 2), page.b);
        YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 3), 255);
        default_h = (int)img->height;
        for (y = 0; y < (int)img->height; y++) {
            for (x = 0; x < 640; x++) {
                if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) != page.r ||
                    yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) != page.g ||
                    yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) != page.b)
                    ink++;
            }
        }
        YAMD_CHECK(ink > 100);
    }
    yamd_image_free(img);
    img = NULL;
    free(out);
    out = NULL;
    out_len = 0;

    /* Width and font size: 320 px and 12 pt change the canvas. */
    {
        int h12 = 0, h16 = 0;
        yamd_image_export_options_init(&opts);
        opts.width = 320;
        opts.font_size = 12;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 320);
            YAMD_CHECK(img->height > 0);
            YAMD_CHECK(img->height < (uint32_t)default_h);
            h12 = (int)img->height;
        }
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
        opts.font_size = 16;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) h16 = (int)img->height;
        YAMD_CHECK(h12 > 0 && h16 > h12);
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
    }

    /* Quality: both settings decode to identical pixels; higher quality
     * compresses more (smaller file). */
    {
        unsigned char *low = NULL, *high = NULL;
        size_t low_len = 0, high_len = 0;
        yamd_image *il = NULL, *ih = NULL;
        yamd_image_export_options q;
        yamd_image_export_options_init(&q);
        q.quality = 10;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &q, chain, NULL, NULL, NULL,
                                         &low, &low_len, err, sizeof err),
                       1);
        q.quality = 100;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &q, chain, NULL, NULL, NULL,
                                         &high, &high_len, err, sizeof err),
                       1);
        il = yamd_png_decode(low, low_len, &perr);
        ih = yamd_png_decode(high, high_len, &perr);
        YAMD_CHECK(il != NULL && ih != NULL);
        if (il && ih) {
            YAMD_CHECK_INT(il->width, ih->width);
            YAMD_CHECK_INT(il->height, ih->height);
            YAMD_CHECK_MEM(il->pixels, ih->pixels, (size_t)il->width * il->height * 4u);
        }
        YAMD_CHECK(high_len < low_len);
        yamd_image_free(il);
        yamd_image_free(ih);
        free(low);
        free(high);
    }

    /* Dark theme and a theme file cascade reach the pixels. */
    {
        yamd_theme dark, light;
        yamd_rgba dcode, lcode;
        int x, y, found_dark = 0, found_light = 0;
        yamd_theme_init(&dark, YAMD_THEME_DARK);
        yamd_theme_init(&light, YAMD_THEME_LIGHT);
        dcode = yamd_theme_color(&dark, YAMD_THEME_CODE_BACKGROUND);
        lcode = yamd_theme_color(&light, YAMD_THEME_CODE_BACKGROUND);
        yamd_image_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_image(k_code, strlen(k_code), &opts, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == lcode.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == lcode.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == lcode.b)
                        found_light++;
                }
            }
            YAMD_CHECK(found_light > 100);
        }
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;

        opts.dark = 1;
        YAMD_CHECK_INT(yamd_export_image(k_code, strlen(k_code), &opts, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            yamd_rgba page = yamd_theme_color(&dark, YAMD_THEME_BACKGROUND);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 0), page.r);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 1), page.g);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 2), page.b);
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == dcode.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == dcode.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == dcode.b)
                        found_dark++;
                }
            }
            YAMD_CHECK(found_dark > 100);
        }
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(themes, sizeof themes, "%s/themes", dir);
    snprintf(css_path, sizeof css_path, "%s/themes/custom.css", dir);
    YAMD_CHECK_INT(io_mkdir_one(themes), 0);
    {
        static const char k_css[] = ".md-fences { background-color: #123456; }\n";
        int x, y, found = 0;
        YAMD_CHECK_INT(io_write_bytes(css_path, k_css, strlen(k_css)), 1);
        yamd_image_export_options_init(&opts);
        opts.themes_dir = themes;
        opts.theme_name = "custom";
        YAMD_CHECK_INT(yamd_export_image(k_code, strlen(k_code), &opts, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == 0x12 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == 0x34 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == 0x56)
                        found++;
                }
            }
            YAMD_CHECK(found > 100);
        }
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
    }

    /* Strict mode skips front matter and disables Typora highlight marks. */
    {
        unsigned char *s1 = NULL, *s2 = NULL;
        size_t l1 = 0, l2 = 0;
        yamd_image *i1 = NULL, *i2 = NULL;
        yamd_image_export_options_init(&opts);
        opts.strict = 1;
        YAMD_CHECK_INT(yamd_export_image(k_fm, strlen(k_fm), &opts, chain, NULL, NULL, NULL,
                                         &s1, &l1, err, sizeof err),
                       1);
        YAMD_CHECK_INT(yamd_export_image(k_body, strlen(k_body), &opts, chain, NULL, NULL, NULL,
                                         &s2, &l2, err, sizeof err),
                       1);
        i1 = yamd_png_decode(s1, l1, &perr);
        i2 = yamd_png_decode(s2, l2, &perr);
        YAMD_CHECK(i1 != NULL && i2 != NULL);
        if (i1 && i2) {
            YAMD_CHECK_INT(i1->width, i2->width);
            YAMD_CHECK_INT(i1->height, i2->height);
            YAMD_CHECK_MEM(i1->pixels, i2->pixels, (size_t)i1->width * i1->height * 4u);
        }
        yamd_image_free(i1);
        yamd_image_free(i2);
        free(s1);
        free(s2);

        s1 = s2 = NULL;
        l1 = l2 = 0;
        yamd_image_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_image(k_mark, strlen(k_mark), &opts, chain, NULL, NULL, NULL,
                                         &s1, &l1, err, sizeof err),
                       1);
        opts.strict = 1;
        YAMD_CHECK_INT(yamd_export_image(k_mark, strlen(k_mark), &opts, chain, NULL, NULL, NULL,
                                         &s2, &l2, err, sizeof err),
                       1);
        i1 = yamd_png_decode(s1, l1, &perr);
        i2 = yamd_png_decode(s2, l2, &perr);
        YAMD_CHECK(i1 != NULL && i2 != NULL);
        if (i1 && i2) {
            int diff = 0;
            size_t k;
            size_t n = (size_t)i1->width * i1->height * 4u;
            YAMD_CHECK_INT(i1->width, i2->width);
            YAMD_CHECK_INT(i1->height, i2->height);
            if (i1->height == i2->height && i1->width == i2->width)
                for (k = 0; k < n; k++)
                    if (i1->pixels[k] != i2->pixels[k]) diff++;
            YAMD_CHECK(diff > 0);
        }
        yamd_image_free(i1);
        yamd_image_free(i2);
        free(s1);
        free(s2);
    }

    /* The export matches the reading view pixel for pixel at the same width
     * and height, including a local image. */
    {
        static const unsigned char k_red[8 * 8 * 4] = {
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
            255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255};
        unsigned char *pic = NULL;
        size_t pic_len = 0;
        char pic_path[1200];
        yamd_ui *ui;
        yamd_doc_view view;
        const yamd_canvas *canvas;
        yamd_image_cache *cache;
        double total;
        int mismatch = 0, red = 0, rules = 0, borders = 0, fills = 0, edges = 0;
        yamd_theme light;
        yamd_rgba rule_color, border_color, fill_color, edge_color;
        int x, y;

        snprintf(pic_path, sizeof pic_path, "%s/pic.png", dir);
        YAMD_CHECK_INT(yamd_png_encode(k_red, 8, 8, 90, &pic, &pic_len), 0);
        YAMD_CHECK_INT(io_write_bytes(pic_path, pic, pic_len), 1);
        free(pic);

        ui = yamd_ui_create(1000, 1000, 1.0f);
        YAMD_CHECK(ui != NULL);
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_doc_img, strlen(k_doc_img)), 0);
        yamd_doc_view_set_fonts(&view, chain);
        yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
        yamd_doc_view_set_image_base_dir(&view, dir);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 640.0f, 2000.0f), 0);
        total = yamd_doc_view_total_height(&view);
        canvas = yamd_doc_view_canvas(&view);
        YAMD_CHECK(canvas != NULL);
        YAMD_CHECK(total > 50.0 && total < 2000.0);
        cache = yamd_image_cache_new();
        YAMD_CHECK(cache != NULL);
        if (cache) yamd_image_cache_set_base_dir(cache, dir);
        yamd_image_export_options_init(&opts);
        opts.base_dir = dir;
        YAMD_CHECK_INT(yamd_export_image(k_doc_img, strlen(k_doc_img), &opts, chain, cache, NULL,
                                         NULL, &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img && canvas) {
            YAMD_CHECK_INT((int)img->width, 640);
            YAMD_CHECK_INT((int)img->height, (int)ceil(total));
            if (img->height <= (uint32_t)canvas->height && img->width == (uint32_t)canvas->width) {
                for (y = 0; y < (int)img->height; y++) {
                    for (x = 0; x < (int)img->width; x++) {
                        yamd_rgba c = yamd_canvas_at(canvas, x, y);
                        if (c.r != yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) ||
                            c.g != yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) ||
                            c.b != yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) ||
                            c.a != yamd_image_at(img, (uint32_t)x, (uint32_t)y, 3))
                            mismatch++;
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == 255 &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == 0 &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == 0)
                            red++;
                    }
                }
            }
        }
            yamd_theme_init(&light, YAMD_THEME_LIGHT);
            rule_color = yamd_theme_color(&light, YAMD_THEME_RULE);
            border_color = yamd_theme_color(&light, YAMD_THEME_TABLE_BORDER);
            fill_color = yamd_theme_color(&light, YAMD_THEME_INLINE_CODE_BACKGROUND);
        edge_color = yamd_theme_color(&light, YAMD_THEME_TEXT_MUTED);
        if (img) {
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == rule_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == rule_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == rule_color.b)
                        rules++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == border_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == border_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == border_color.b)
                        borders++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == fill_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == fill_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == fill_color.b)
                        fills++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == edge_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == edge_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == edge_color.b)
                        edges++;
                }
            }
        }
        YAMD_CHECK_INT(mismatch, 0);
        YAMD_CHECK(red > 0);
        YAMD_CHECK(rules > 0);
        YAMD_CHECK(borders > 0);
        YAMD_CHECK(fills > 0);
        YAMD_CHECK(edges > 0);
        yamd_image_free(img);
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
        yamd_image_cache_free(cache);
        yamd_doc_view_free(&view);
        yamd_ui_destroy(ui);
    }

    /* Formula text/rules and flow/sequence diagram labels, boxes and arrows
     * each paint with the theme's own tokens. */
    {
        static const struct {
            const char *markdown;
            int min_text, min_rule, min_border, min_fill, min_edge;
        } k_visuals[] = {
            {"$$\nA^B + \\frac{A}{B}\n$$\n", 1, 0, 0, 0, 0}, /* fraction bar uses text ink */
            {"```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n", 1, 0, 500, 100, 50},
            {"```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
             "A->>B: ABCD\n```\n",
             1, 0, 500, 100, 250},
        };
        size_t v;
        for (v = 0; v < sizeof k_visuals / sizeof k_visuals[0]; v++) {
            yamd_theme light;
            yamd_rgba text_color, rule_color, border_color, fill_color, edge_color;
            int x, y, text_px = 0, rule_px = 0, border_px = 0, fill_px = 0, edge_px = 0;
            yamd_theme_init(&light, YAMD_THEME_LIGHT);
            text_color = yamd_theme_color(&light, YAMD_THEME_TEXT);
            rule_color = yamd_theme_color(&light, YAMD_THEME_RULE);
            border_color = yamd_theme_color(&light, YAMD_THEME_TABLE_BORDER);
            fill_color = yamd_theme_color(&light, YAMD_THEME_INLINE_CODE_BACKGROUND);
            edge_color = yamd_theme_color(&light, YAMD_THEME_TEXT_MUTED);
            yamd_image_export_options_init(&opts);
            YAMD_CHECK_INT(yamd_export_image(k_visuals[v].markdown,
                                             strlen(k_visuals[v].markdown), &opts, chain, NULL,
                                             NULL, NULL, &out, &out_len, err, sizeof err),
                           1);
            img = yamd_png_decode(out, out_len, &perr);
            YAMD_CHECK(img != NULL);
            if (img) {
                for (y = 0; y < (int)img->height; y++) {
                    for (x = 0; x < (int)img->width; x++) {
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == text_color.r &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == text_color.g &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == text_color.b)
                            text_px++;
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == rule_color.r &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == rule_color.g &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == rule_color.b)
                            rule_px++;
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == border_color.r &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == border_color.g &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == border_color.b)
                            border_px++;
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == fill_color.r &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == fill_color.g &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == fill_color.b)
                            fill_px++;
                        if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == edge_color.r &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == edge_color.g &&
                            yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == edge_color.b)
                            edge_px++;
                    }
                }
                YAMD_CHECK(text_px >= k_visuals[v].min_text);
                YAMD_CHECK(rule_px >= k_visuals[v].min_rule);
                YAMD_CHECK(border_px >= k_visuals[v].min_border);
                YAMD_CHECK(fill_px >= k_visuals[v].min_fill);
                YAMD_CHECK(edge_px >= k_visuals[v].min_edge);
                yamd_image_free(img);
            }
            img = NULL;
            free(out);
            out = NULL;
            out_len = 0;
        }
    }

    /* Edge labels and self-message loops add visible ink in the image export. */
    {
        static const char *const k_flow_plain = "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n";
        static const char *const k_flow_label =
            "```mermaid\ngraph TD\nA[ABC] -->|ABCD| B[ABCD]\n```\n";
        static const char *const k_seq_plain =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n```\n";
        static const char *const k_seq_self =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "A->>A: ABCD\n```\n";
        int plain_text = 0, label_text = 0, plain_edge = 0, self_edge = 0, self_text = 0;
        int plain_seq_text = 0;
        YAMD_CHECK_INT(io_image_token_pixels(k_flow_plain, chain, YAMD_THEME_TEXT, &plain_text), 1);
        YAMD_CHECK_INT(io_image_token_pixels(k_flow_label, chain, YAMD_THEME_TEXT, &label_text), 1);
        YAMD_CHECK(label_text > plain_text + 20);
        YAMD_CHECK_INT(io_image_token_pixels(k_seq_plain, chain, YAMD_THEME_TEXT_MUTED,
                                             &plain_edge),
                       1);
        YAMD_CHECK_INT(io_image_token_pixels(k_seq_plain, chain, YAMD_THEME_TEXT,
                                             &plain_seq_text),
                       1);
        YAMD_CHECK_INT(io_image_token_pixels(k_seq_self, chain, YAMD_THEME_TEXT_MUTED,
                                             &self_edge),
                       1);
        YAMD_CHECK_INT(io_image_token_pixels(k_seq_self, chain, YAMD_THEME_TEXT, &self_text), 1);
        YAMD_CHECK(self_edge > plain_edge + 50);
        YAMD_CHECK(self_edge > 180);
        YAMD_CHECK(self_text > plain_seq_text + 220);
        {
            static const char *const k_seq_msg =
                "```mermaid\nsequenceDiagram\nparticipant A as ABC\n"
                "participant B as ABCD\nA->>B: ABCD\n```\n";
            static const char *const k_seq_act =
                "```mermaid\nsequenceDiagram\nparticipant A as ABC\n"
                "participant B as ABCD\nactivate A\nA->>B: ABCD\ndeactivate A\n```\n";
            int plain_fill = 0, act_fill = 0, plain_border = 0, act_border = 0;
            YAMD_CHECK_INT(io_image_token_pixels(k_seq_msg, chain,
                                                 YAMD_THEME_INLINE_CODE_BACKGROUND, &plain_fill),
                           1);
            YAMD_CHECK_INT(io_image_token_pixels(k_seq_act, chain,
                                                 YAMD_THEME_INLINE_CODE_BACKGROUND, &act_fill),
                           1);
            YAMD_CHECK_INT(io_image_token_pixels(k_seq_msg, chain, YAMD_THEME_TABLE_BORDER,
                                                 &plain_border),
                           1);
            YAMD_CHECK_INT(io_image_token_pixels(k_seq_act, chain, YAMD_THEME_TABLE_BORDER,
                                                 &act_border),
                           1);
            YAMD_CHECK(act_fill > plain_fill + 150);
            YAMD_CHECK(act_border > plain_border + 60);
        }
        {
            static const char *const k_skip_base =
                "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\nB --> C[ABC]\n```\n";
            static const char *const k_skip_curve =
                "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\nB --> C[ABC]\n"
                "A --> C[ABCD]\n```\n";
            int base_edge = 0, curve_edge = 0, base_max = 0, curve_max = 0;
            YAMD_CHECK_INT(io_image_token_pixels(k_skip_base, chain, YAMD_THEME_TEXT_MUTED,
                                                 &base_edge),
                           1);
            YAMD_CHECK_INT(io_image_token_pixels(k_skip_curve, chain, YAMD_THEME_TEXT_MUTED,
                                                 &curve_edge),
                           1);
            YAMD_CHECK_INT(io_image_token_max_x(k_skip_base, chain, YAMD_THEME_TEXT_MUTED,
                                                &base_max),
                           1);
            YAMD_CHECK_INT(io_image_token_max_x(k_skip_curve, chain, YAMD_THEME_TEXT_MUTED,
                                                &curve_max),
                           1);
            YAMD_CHECK(curve_edge > base_edge + 100);
            YAMD_CHECK(curve_edge >= 235);
            YAMD_CHECK(curve_max > base_max + 10);
        }
    }

    /* A malformed formula falls back to its source as a code block. */
    {
        static const char *const k_bad_math = "$$\n\\frac{A}{B\n$$\n\nABC\n";
        yamd_theme light;
        yamd_rgba code_bg;
        int x, y, code_pixels = 0;
        yamd_image_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_image(k_bad_math, strlen(k_bad_math), &opts, chain, NULL,
                                         NULL, NULL, &out, &out_len, err, sizeof err),
                       1);
        img = yamd_png_decode(out, out_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            yamd_theme_init(&light, YAMD_THEME_LIGHT);
            code_bg = yamd_theme_color(&light, YAMD_THEME_CODE_BACKGROUND);
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == code_bg.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == code_bg.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == code_bg.b)
                        code_pixels++;
                }
            }
            YAMD_CHECK(code_pixels > 100);
            yamd_image_free(img);
        }
        img = NULL;
        free(out);
        out = NULL;
        out_len = 0;
    }

    /* A document taller than the cap is refused before allocating pixels. */
    {
        size_t n = 800 * 4, k;
        char *tall = (char *)malloc(n);
        YAMD_CHECK(tall != NULL);
        if (tall) {
            for (k = 0; k < 800; k++) memcpy(tall + k * 4, "ABC\n", 4);
            yamd_image_export_options_init(&opts);
            opts.width = YAMD_IMAGE_EXPORT_WIDTH_MIN;
            YAMD_CHECK_INT(yamd_export_image(tall, n, &opts, chain, NULL, NULL, NULL, &out,
                                             &out_len, err, sizeof err),
                           0);
            YAMD_CHECK_STR(err, "image is too tall");
            YAMD_CHECK(out == NULL);
            free(tall);
        }
    }

    /* JPEG export: same layout/pixels through a lossy baseline encoder, with
     * quality controlling size; format helpers and invalid-format rejection. */
    {
        yamd_image_export_options jo;
        unsigned char *jlow = NULL, *jhigh = NULL;
        size_t llen = 0, hlen = 0;
        yamd_image *jimg;
        yamd_theme light;
        yamd_rgba page;
        static const unsigned char k_px[4] = {1, 2, 3, 255};
        yamd_image_export_options_init(&jo);
        YAMD_CHECK_INT(jo.format, YAMD_IMAGE_FORMAT_PNG);
        YAMD_CHECK_STR(yamd_image_format_name(YAMD_IMAGE_FORMAT_PNG), "png");
        YAMD_CHECK_STR(yamd_image_format_extension(YAMD_IMAGE_FORMAT_PNG), "png");
        YAMD_CHECK_STR(yamd_image_format_name(YAMD_IMAGE_FORMAT_JPEG), "jpeg");
        YAMD_CHECK_STR(yamd_image_format_extension(YAMD_IMAGE_FORMAT_JPEG), "jpg");
        YAMD_CHECK_INT(yamd_image_format_from_name("JPEG"), YAMD_IMAGE_FORMAT_JPEG);
        YAMD_CHECK_INT(yamd_image_format_from_name("jpg"), YAMD_IMAGE_FORMAT_JPEG);
        YAMD_CHECK_INT(yamd_image_format_from_name("png"), YAMD_IMAGE_FORMAT_PNG);
        YAMD_CHECK_INT(yamd_image_format_from_name("bogus"), -1);
        YAMD_CHECK_INT(yamd_image_format_from_name(NULL), -1);
        YAMD_CHECK(yamd_image_format_name(7) == NULL);
        YAMD_CHECK(yamd_image_format_extension(-1) == NULL);
        jo.format = 7;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &jo, chain, NULL, NULL, NULL,
                                         &out, &out_len, err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid image format");
        YAMD_CHECK(out == NULL);
        jo.format = YAMD_IMAGE_FORMAT_JPEG;
        jo.quality = 20;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &jo, chain, NULL, NULL, NULL,
                                         &jlow, &llen, err, sizeof err),
                       1);
        YAMD_CHECK(jlow != NULL && llen > 100);
        if (jlow) {
            YAMD_CHECK_INT((unsigned char)jlow[0], 0xFF);
            YAMD_CHECK_INT((unsigned char)jlow[1], 0xD8);
            YAMD_CHECK_INT((unsigned char)jlow[llen - 2], 0xFF);
            YAMD_CHECK_INT((unsigned char)jlow[llen - 1], 0xD9);
        }
        jimg = jlow ? yamd_jpeg_decode(jlow, llen) : NULL;
        YAMD_CHECK(jimg != NULL);
        if (jimg) {
            yamd_theme_init(&light, YAMD_THEME_LIGHT);
            page = yamd_theme_color(&light, YAMD_THEME_BACKGROUND);
            YAMD_CHECK_INT((int)jimg->width, 640);
            YAMD_CHECK_INT((int)jimg->height, default_h);
            YAMD_CHECK(abs((int)yamd_image_at(jimg, 0, 0, 0) - (int)page.r) <= 12);
            YAMD_CHECK(abs((int)yamd_image_at(jimg, 0, 0, 1) - (int)page.g) <= 12);
            YAMD_CHECK(abs((int)yamd_image_at(jimg, 0, 0, 2) - (int)page.b) <= 12);
            yamd_image_free(jimg);
        }
        jo.quality = 95;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &jo, chain, NULL, NULL, NULL,
                                         &jhigh, &hlen, err, sizeof err),
                       1);
        YAMD_CHECK(jhigh != NULL && hlen > llen);
        YAMD_CHECK_INT(yamd_jpeg_encode(NULL, 1, 1, 90, &out, &out_len), -1);
        YAMD_CHECK_INT(yamd_jpeg_encode(k_px, 0, 1, 90, &out, &out_len), -1);
        YAMD_CHECK_INT(yamd_jpeg_encode(k_px, 1, 1, 0, &out, &out_len), -1);
        YAMD_CHECK_INT(yamd_jpeg_encode(k_px, 1, 1, 101, &out, &out_len), -1);
        YAMD_CHECK_INT(yamd_jpeg_encode(k_px, 1, 1, 90, NULL, &out_len), -1);
        free(jlow);
        free(jhigh);
    }

    /* Cancellation is polled at every stage; the file path is atomic. */
    {
        int calls = 0;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), NULL, chain, NULL,
                                         io_pdf_count_cancel, &calls, &out, &out_len, err,
                                         sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        YAMD_CHECK_INT(calls, 2);
        YAMD_CHECK(out == NULL);
        calls = 0;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), NULL, chain, NULL,
                                         io_pdf_count_cancel4, &calls, &out, &out_len, err,
                                         sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        YAMD_CHECK_INT(calls, 4);
        YAMD_CHECK(out == NULL);
    }
    snprintf(path, sizeof path, "%s/out.png", dir);
    YAMD_CHECK_INT(yamd_export_image_file(k_doc, strlen(k_doc), NULL, chain, NULL, path, NULL,
                                          NULL, err, sizeof err),
                   1);
    {
        char *disk = io_read_bytes(path, &out_len);
        YAMD_CHECK(disk != NULL);
        if (disk) {
            yamd_image *disk_img;
            YAMD_CHECK((unsigned char)disk[0] == 0x89 && disk[1] == 'P' && disk[2] == 'N');
            disk_img = yamd_png_decode((const unsigned char *)disk, out_len, &perr);
            YAMD_CHECK(disk_img != NULL);
            if (disk_img) {
                YAMD_CHECK_INT((int)disk_img->width, 640);
                yamd_image_free(disk_img);
            }
            free(disk);
        }
    }
    {
        char cancel_path[1100];
        int calls = 0;
        snprintf(cancel_path, sizeof cancel_path, "%s/cancel.png", dir);
        YAMD_CHECK_INT(yamd_export_image_file(k_doc, strlen(k_doc), NULL, chain, NULL,
                                              cancel_path, io_pdf_test_cancel, &calls, err,
                                              sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        {
            FILE *f = fopen(cancel_path, "rb");
            YAMD_CHECK(f == NULL);
            if (f) fclose(f);
        }
    }
    YAMD_CHECK_INT(yamd_export_image_file(k_doc, strlen(k_doc), NULL, chain, NULL,
                                          "/no_such_dir/x.png", NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');
    YAMD_CHECK_INT(yamd_export_image_file(k_doc, strlen(k_doc), NULL, chain, NULL, "", NULL,
                                          NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");

    yamd_test_temp_cleanup(dir);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* Types a number into an export dialog numeric field and commits with Enter. */
static void io_export_number(yamd_app *app, yamd_ui *ui, const char *id_str, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = io_export_rect(ui, id_str, 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(ctx, text);
    io_frame(app, ui);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(app, ui, 1);
}

/* TC-IO-020: image export through the Export dialog (FR-IO-003). Selecting
 * Image shows width/font size/quality/theme controls with their defaults;
 * Export opens the PNG save picker and writes a real PNG with those options
 * (including the theme file and dark mode), remembered in config.jsonc;
 * Export with last settings writes the sibling .png directly; front matter
 * image overrides reach the dialog and the exported file. */
static void case_export_image_dialog(void) {
    /* FR-IO-003 */
    char dir[1024], docs[1100], note[1200], cfg[1100], themes[1100], css[1200], out_png[1300];
    char direct[1300], fm_png[1300], big_png[1300], pic_path[1200];
    char out_jpg[1300], direct_jpg[1300];
    static const char *const k_note =
        "# Image Title\n\nABC\n\n![A](pic.png)\n\n$$\nA^B + \\frac{A}{B}\n$$\n\n"
        "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n\n```\nABC ABC\n```\n";
    static const char *const k_fm =
        "---\n"
        "yamd-export-format: image\n"
        "yamd-export-image-width: 480\n"
        "yamd-export-image-font-size: 12\n"
        "yamd-export-image-quality: 30\n"
        "yamd-export-theme: custom\n"
        "yamd-export-strict: true\n"
        "---\n"
        "\n"
        "# FM Title\n"
        "\n"
        "==ABC==\n\n```\nABC\n```\n";
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    yamd_image *img;
    yamd_png_error perr = YAMD_PNG_OK;
    char *disk;
    size_t disk_len = 0;
    int h14 = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(themes, sizeof themes, "%s/themes", dir);
    snprintf(css, sizeof css, "%s/themes/custom.css", dir);
    snprintf(out_png, sizeof out_png, "%s/out.png", docs);
    snprintf(direct, sizeof direct, "%s/note.png", docs);
    snprintf(fm_png, sizeof fm_png, "%s/fm.png", docs);
    snprintf(big_png, sizeof big_png, "%s/big.png", docs);
    snprintf(out_jpg, sizeof out_jpg, "%s/out.jpg", docs);
    snprintf(direct_jpg, sizeof direct_jpg, "%s/note.jpg", docs);
    snprintf(pic_path, sizeof pic_path, "%s/pic.png", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    YAMD_CHECK_INT(io_mkdir_one(themes), 0);
    YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    {
        static const char k_css[] = ".md-fences { background-color: #123456; }\n";
        unsigned char redpx[8 * 8 * 4], *pic = NULL;
        size_t pic_len = 0;
        int k;
        for (k = 0; k < 8 * 8; k++) {
            redpx[k * 4] = 255;
            redpx[k * 4 + 1] = 0;
            redpx[k * 4 + 2] = 0;
            redpx[k * 4 + 3] = 255;
        }
        YAMD_CHECK_INT(yamd_png_encode(redpx, 8, 8, 90, &pic, &pic_len), 0);
        YAMD_CHECK_INT(io_write_bytes(pic_path, pic, pic_len), 1);
        free(pic);
        YAMD_CHECK_INT(io_write_bytes(css, k_css, strlen(k_css)), 1);
    }

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Image"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_IMAGE);
    YAMD_CHECK(io_export_rect(ui, "export-image-format", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-image-width", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-image-font-size", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-image-quality", 0).w > 0.0f);
    YAMD_CHECK(io_export_rect(ui, "export-theme", 0).w > 0.0f);
    YAMD_CHECK_INT(app.shell.export_work.image_format, YAMD_IMAGE_FORMAT_PNG);
    YAMD_CHECK_INT(app.shell.export_work.image_width, 640);
    YAMD_CHECK_INT(app.shell.export_work.image_font_size, 16);
    YAMD_CHECK_INT(app.shell.export_work.image_quality, 90);
    YAMD_CHECK_STR(app.shell.export_work.theme, "");

    io_export_number(&app, ui, "export-image-width", "320");
    YAMD_CHECK_INT(app.shell.export_work.image_width, 320);
    io_export_number(&app, ui, "export-image-font-size", "14");
    YAMD_CHECK_INT(app.shell.export_work.image_font_size, 14);
    io_export_number(&app, ui, "export-image-quality", "40");
    YAMD_CHECK_INT(app.shell.export_work.image_quality, 40);
    YAMD_CHECK(io_export_input(&app, ui, "export-theme", "custom"));
    YAMD_CHECK_STR(app.shell.export_work.theme, "custom");

    app.shell.dark = 1;
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export Image", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.png");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "out.png"));
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "Exported out.png");
    disk = io_read_bytes(out_png, &disk_len);
    YAMD_CHECK(disk != NULL);
    YAMD_CHECK(disk_len > 50000);
    if (disk) {
        yamd_theme dark;
        yamd_rgba page, rule_color, fill_color, edge_color;
        int x, y, custom = 0, red = 0, rules = 0, fills = 0, edges = 0;
        yamd_theme_init(&dark, YAMD_THEME_DARK);
        page = yamd_theme_color(&dark, YAMD_THEME_BACKGROUND);
        rule_color = yamd_theme_color(&dark, YAMD_THEME_RULE);
        fill_color = yamd_theme_color(&dark, YAMD_THEME_INLINE_CODE_BACKGROUND);
        edge_color = yamd_theme_color(&dark, YAMD_THEME_TEXT_MUTED);
        img = yamd_png_decode((const unsigned char *)disk, disk_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 320);
            YAMD_CHECK(img->height > 0);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 0), page.r);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 1), page.g);
            YAMD_CHECK_INT(yamd_image_at(img, 0, 0, 2), page.b);
            h14 = (int)img->height;
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == 0x12 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == 0x34 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == 0x56)
                        custom++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == 255 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == 0 &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == 0)
                        red++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == rule_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == rule_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == rule_color.b)
                        rules++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == fill_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == fill_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == fill_color.b)
                        fills++;
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == edge_color.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == edge_color.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == edge_color.b)
                        edges++;
                }
            }
            YAMD_CHECK(custom > 50);
            YAMD_CHECK(red > 0);
            YAMD_CHECK(rules > 0);
            YAMD_CHECK(fills > 0);
            YAMD_CHECK(edges > 0);
            yamd_image_free(img);
        }
        free(disk);
    }
    app.shell.dark = 0;
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_IMAGE);
    YAMD_CHECK_INT(app.settings.export_opts.image_width, 320);
    YAMD_CHECK_INT(app.settings.export_opts.image_font_size, 14);
    YAMD_CHECK_INT(app.settings.export_opts.image_quality, 40);
    YAMD_CHECK_INT(app.settings.export_opts.image_format, YAMD_IMAGE_FORMAT_PNG);
    YAMD_CHECK_STR(app.settings.export_opts.theme, "custom");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_IMAGE);
    YAMD_CHECK_INT(loaded.export_opts.image_width, 320);
    YAMD_CHECK_INT(loaded.export_opts.image_font_size, 14);
    YAMD_CHECK_INT(loaded.export_opts.image_quality, 40);
    YAMD_CHECK_INT(loaded.export_opts.image_format, YAMD_IMAGE_FORMAT_PNG);
    YAMD_CHECK_STR(loaded.export_opts.theme, "custom");

    /* Export with last settings writes the sibling note.png directly. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.png");
    disk = io_read_bytes(direct, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        img = yamd_png_decode((const unsigned char *)disk, disk_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 320);
            yamd_image_free(img);
        }
        free(disk);
    }

    /* A larger font size changes the exported height at the same width. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    io_export_number(&app, ui, "export-image-font-size", "24");
    YAMD_CHECK_INT(app.shell.export_work.image_font_size, 24);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "big.png"));
    YAMD_CHECK_STR(app.message, "Exported big.png");
    disk = io_read_bytes(big_png, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        img = yamd_png_decode((const unsigned char *)disk, disk_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 320);
            YAMD_CHECK((int)img->height > h14);
            yamd_image_free(img);
        }
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.image_font_size, 24);

    /* Front matter image overrides reach the dialog and the exported file. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_fm, strlen(k_fm)));
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_IMAGE);
    YAMD_CHECK_INT(app.shell.export_work.image_width, 480);
    YAMD_CHECK_INT(app.shell.export_work.image_font_size, 12);
    YAMD_CHECK_INT(app.shell.export_work.image_quality, 30);
    YAMD_CHECK_STR(app.shell.export_work.theme, "custom");
    YAMD_CHECK_INT(app.shell.export_work.strict, 1);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "fm.png"));
    YAMD_CHECK_STR(app.message, "Exported fm.png");
    disk = io_read_bytes(fm_png, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        yamd_theme light;
        yamd_rgba hl;
        int x, y, hl_count = 0;
        yamd_theme_init(&light, YAMD_THEME_LIGHT);
        hl = yamd_theme_color(&light, YAMD_THEME_HIGHLIGHT_BACKGROUND);
        img = yamd_png_decode((const unsigned char *)disk, disk_len, &perr);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 480);
            for (y = 0; y < (int)img->height; y++) {
                for (x = 0; x < (int)img->width; x++) {
                    if (yamd_image_at(img, (uint32_t)x, (uint32_t)y, 0) == hl.r &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 1) == hl.g &&
                        yamd_image_at(img, (uint32_t)x, (uint32_t)y, 2) == hl.b)
                        hl_count++;
                }
            }
            YAMD_CHECK(hl_count < 10);
            yamd_image_free(img);
        }
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.image_width, 480);
    YAMD_CHECK_INT(app.settings.export_opts.image_font_size, 12);
    YAMD_CHECK_INT(app.settings.export_opts.image_quality, 30);
    YAMD_CHECK_INT(app.settings.export_opts.image_format, YAMD_IMAGE_FORMAT_PNG);
    YAMD_CHECK_INT(app.settings.export_opts.strict, 1);

    /* Switch the dialog format select to JPEG: the picker title/filter and
     * default extension follow the format, the bytes are baseline JPEG, and
     * the remembered format reaches config.jsonc and direct export. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    {
        cui_rect fr = io_export_rect(ui, "export-image-format", 0);
        YAMD_CHECK(fr.w > 0.0f && fr.h > 0.0f);
        io_click_at(&app, ui, fr.x + fr.w * 0.5f, fr.y + fr.h * 0.5f);
        io_key(ui, CUI_KEY_DOWN);
        io_frame_n(&app, ui, 2);
        io_key(ui, CUI_KEY_ENTER);
        io_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_INT(app.shell.export_work.image_format, YAMD_IMAGE_FORMAT_JPEG);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export JPEG", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.jpg");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export JPEG", "out.jpg"));
    YAMD_CHECK_STR(app.message, "Exported out.jpg");
    disk = io_read_bytes(out_jpg, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(disk_len > 100);
        YAMD_CHECK_INT((unsigned char)disk[0], 0xFF);
        YAMD_CHECK_INT((unsigned char)disk[1], 0xD8);
        img = yamd_jpeg_decode((const unsigned char *)disk, disk_len);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 480);
            YAMD_CHECK(img->height > 0);
            yamd_image_free(img);
        }
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.image_format, YAMD_IMAGE_FORMAT_JPEG);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.image_format, YAMD_IMAGE_FORMAT_JPEG);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.jpg");
    disk = io_read_bytes(direct_jpg, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        img = yamd_jpeg_decode((const unsigned char *)disk, disk_len);
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 480);
            yamd_image_free(img);
        }
        free(disk);
    }

    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IO-021: formulas and diagrams in PDF export (FR-IO-001, M7 layout).
 * A display formula contributes its text runs and fraction rule fills; a flow
 * chart contributes node boxes, borders, labels and arrow strokes; a sequence
 * diagram contributes actors, lifelines, message arrows and labels; blocks
 * paginate as whole flow entries; a malformed formula falls back to a code
 * block. Dark theme colours reach the PDF fills and strokes. */
static void case_pdf_math_diagrams(void) {
    char err[256], text[2048];
    unsigned char *out = NULL;
    size_t out_len = 0;
    io_pdf pdf;
    yamd_face *face = io_pdf_make_face();
    yamd_font_chain *chain = yamd_font_chain_new();
    static const char *const k_math = "$$\n\\frac{A}{B}\n$$\n\nPDF Hello\n";
    static const char *const k_flow =
        "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n\nPDF Hello\n";
    static const char *const k_seq =
        "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
        "A->>B: ABCD\n```\n\nPDF Hello\n";
    static const char *const k_bad = "$$\n\\frac{A}{B\n$$\n\nPDF Hello\n";

    YAMD_CHECK(face != NULL);
    YAMD_CHECK(chain != NULL);
    if (!face || !chain) {
        yamd_face_free(face);
        yamd_font_chain_free(chain);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    /* Formula: numerator and denominator text plus the fraction rule fill. */
    YAMD_CHECK_INT(yamd_export_pdf(k_math, strlen(k_math), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK_STR(text, "A\nB\nPDF Hello\n");
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.816 0.843 0.871 rg"), 0); /* fraction bar uses text ink */
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.141 0.161 0.184 rg"), 4); /* A, B and the fraction bar */
        YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 0);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    out_len = 0;

    /* Flow chart: node labels, box fills/borders and three strokes per arrow. */
    YAMD_CHECK_INT(yamd_export_pdf(k_flow, strlen(k_flow), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK(strstr(text, "ABC") != NULL);
        YAMD_CHECK(strstr(text, "ABCD") != NULL);
        YAMD_CHECK(strstr(text, "PDF Hello") != NULL);
        YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 3);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "q 1.00 w 0.341 0.376 0.416 RG"), 3);
        YAMD_CHECK(io_pdf_has(&pdf, "290.76 772.51 m 290.76 725.01 l"));
        YAMD_CHECK(io_pdf_has(&pdf, "290.76 725.01 m 294.37 731.01 l"));
        YAMD_CHECK(io_pdf_has(&pdf, "290.76 725.01 m 287.16 731.01 l"));
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.937 0.945 0.953 rg"), 2);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.816 0.843 0.871 rg"), 8);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.141 0.161 0.184 rg"), 3);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    out_len = 0;

    /* Sequence diagram: two lifelines plus one message arrow (3 strokes). */
    YAMD_CHECK_INT(yamd_export_pdf(k_seq, strlen(k_seq), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK(strstr(text, "ABC") != NULL);
        YAMD_CHECK(strstr(text, "ABCD") != NULL);
        YAMD_CHECK(strstr(text, "PDF Hello") != NULL);
        YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 5);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "q 1.00 w 0.341 0.376 0.416 RG"), 5);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.937 0.945 0.953 rg"), 2);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.816 0.843 0.871 rg"), 8);
        YAMD_CHECK_INT(io_pdf_count(&pdf, "0.141 0.161 0.184 rg"), 4);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    out_len = 0;

    /* A malformed formula falls back to its source code block. */
    YAMD_CHECK_INT(yamd_export_pdf(k_bad, strlen(k_bad), NULL, chain, NULL, NULL, NULL, &out,
                                   &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
    if (pdf.data) {
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK(strstr(text, "PDF Hello") != NULL);
        YAMD_CHECK(io_pdf_has(&pdf, "0.965 0.973 0.980 rg"));
        YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 0);
        io_pdf_free(&pdf);
    }
    free(out);
    out = NULL;
    out_len = 0;

    /* A diagram block is one flow entry: when it does not fit under the
     * preceding paragraphs it starts on the next page instead of running off
     * the bottom of page 0. */
    {
        char *doc = (char *)malloc(23 * 5 + 64);
        size_t at = 0;
        int k;
        yamd_pdf_options o;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            for (k = 0; k < 23; k++) {
                memcpy(doc + at, "ABC\n\n", 5);
                at += 5;
            }
            memcpy(doc + at, k_flow, strlen(k_flow));
            at += strlen(k_flow);
            yamd_pdf_options_init(&o);
            out = NULL;
            out_len = 0;
            YAMD_CHECK_INT(yamd_export_pdf(doc, at, &o, chain, NULL, NULL, NULL, &out, &out_len,
                                           err, sizeof err),
                           1);
            YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
            if (pdf.data) {
                YAMD_CHECK_INT(io_pdf_page_count(&pdf), 2);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "ABC") != NULL);
                YAMD_CHECK(strstr(text, "ABCD") == NULL);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "ABCD") != NULL);
                io_pdf_free(&pdf);
            }
            free(out);
            free(doc);
        }
    }
    out = NULL;
    out_len = 0;

    /* A sequence diagram taller than the page splits across two pages at its
     * natural size: lifelines cross the break (so each is clipped into two
     * strokes) and every label stays on a page (no negative text y). */
    {
        static const char k_head[] =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n";
        static const char k_msg[] = "A->>B: ABCD\n";
        char *doc = (char *)malloc(sizeof k_head + 31 * sizeof k_msg + 8);
        size_t at = 0;
        int k;
        double min_y = 0.0;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            memcpy(doc + at, k_head, sizeof k_head - 1);
            at += sizeof k_head - 1;
            for (k = 0; k < 30; k++) {
                memcpy(doc + at, k_msg, sizeof k_msg - 1);
                at += sizeof k_msg - 1;
            }
            memcpy(doc + at, "```\n", 4);
            at += 4;
            out = NULL;
            out_len = 0;
            YAMD_CHECK_INT(yamd_export_pdf(doc, at, NULL, chain, NULL, NULL, NULL, &out, &out_len,
                                           err, sizeof err),
                           1);
            YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
            if (pdf.data) {
                YAMD_CHECK_INT(io_pdf_page_count(&pdf), 2);
                YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 94);
                YAMD_CHECK_INT(io_pdf_min_text_y(&pdf, &min_y), 1);
                YAMD_CHECK(min_y > 0.0);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "ABCD") != NULL);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 1, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "ABCD") != NULL);
                io_pdf_free(&pdf);
            }
            free(out);
            free(doc);
        }
    }
    out = NULL;
    out_len = 0;

    /* Flow edge labels and self messages are drawn as text and loop strokes. */
    {
        static const char *const k_label = "```mermaid\ngraph TD\nA[ABC] -->|ABCD| B[ABCD]\n```\n";
        static const char *const k_self =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "A->>A: ABCD\n```\n";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_label, strlen(k_label), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK_STR(text, "ABCD\nABC\nABCD\n");
            YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 3);
            io_pdf_free(&pdf);
        }
        free(out);
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_self, strlen(k_self), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "ABCD") != NULL);
            YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 7);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    out = NULL;
    out_len = 0;

    /* Sequence activation bars are filled and bordered like node boxes. */
    {
        static const char *const k_act =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "activate A\nA->>B: ABCD\ndeactivate A\n```\n";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_act, strlen(k_act), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_count(&pdf, "0.937 0.945 0.953 rg"), 3);
            YAMD_CHECK_INT(io_pdf_count(&pdf, "0.816 0.843 0.871 rg"), 12);
            YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 5);
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "ABCD") != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    out = NULL;
    out_len = 0;

    /* A flow edge skipping a layer is drawn as a curve plus two arrowhead
     * strokes instead of a straight three-stroke arrow. */
    {
        static const char *const k_curve =
            "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\nB --> C[ABC]\n"
            "A -->|ABCD| C[ABCD]\n```\n";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_curve, strlen(k_curve), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_count(&pdf, " c S Q"), 1);
            YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 8);
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            YAMD_CHECK(strstr(text, "ABCD") != NULL);
            YAMD_CHECK(strstr(text, "ABC") != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    out = NULL;
    out_len = 0;

    /* A tall flow chart's skip-layer curve crosses page breaks and is split
     * into one clipped segment per page instead of being drawn on page 0. */
    {
        char *doc = (char *)malloc(26 * 24 + 128);
        size_t at = 0;
        int k, pages;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            memcpy(doc + at, "```mermaid\ngraph TD\n", 20);
            at += 20;
            for (k = 0; k < 25; k++)
                at += (size_t)snprintf(doc + at, 26 * 24 + 128 - at, "N%d --> N%d\n", k, k + 1);
            at += (size_t)snprintf(doc + at, 26 * 24 + 128 - at, "N0 --> N25\n```\n");
            out = NULL;
            out_len = 0;
            YAMD_CHECK_INT(yamd_export_pdf(doc, at, NULL, chain, NULL, NULL, NULL, &out,
                                           &out_len, err, sizeof err),
                           1);
            YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
            if (pdf.data) {
                pages = io_pdf_page_count(&pdf);
                YAMD_CHECK(pages >= 3);
                YAMD_CHECK_INT(io_pdf_count(&pdf, " c S Q"), 3);
                for (k = 0; k < pages; k++)
                    YAMD_CHECK_INT(io_pdf_page_count_str(&pdf, k, " c S Q"), 1);
                /* Each piece starts/ends on its page boundary and keeps the
                 * original curve endpoints on the first and last page. */
                YAMD_CHECK(io_pdf_has(&pdf, "290.76 772.51 m 305.71 534.01 313.67 295.51 "
                                            "314.66 57.00 c S Q"));
                YAMD_CHECK(io_pdf_has(&pdf, "314.66 784.89 m 315.67 542.26 309.45 299.63 "
                                            "296.02 57.00 c S Q"));
                YAMD_CHECK(io_pdf_has(&pdf, "296.02 784.89 m 294.38 755.19 292.63 725.49 "
                                            "290.76 695.79 c S Q"));
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "N0") != NULL);
                YAMD_CHECK_INT(io_pdf_page_text(&pdf, pages - 1, text, sizeof text), 1);
                YAMD_CHECK(strstr(text, "N25") != NULL);
                io_pdf_free(&pdf);
            }
            free(out);
            free(doc);
        }
    }
    out = NULL;
    out_len = 0;

    /* Autonumber prefixes each message label with its running number. */
    {
        static const char *const k_num =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "autonumber\nA->>B: ABCD\nA->>B: ABCD\nautonumber off\nA->>B: ABCD\n```\n";
        out = NULL;
        out_len = 0;
        YAMD_CHECK_INT(yamd_export_pdf(k_num, strlen(k_num), NULL, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
            /* Digits fall back to Helvetica (the test face has only letters),
             * so the Tj stream splits the number from the embedded label. */
            YAMD_CHECK(strstr(text, "1.") != NULL);
            YAMD_CHECK(strstr(text, "2.") != NULL);
            YAMD_CHECK(strstr(text, "3.") == NULL);
            YAMD_CHECK(strstr(text, "ABCD") != NULL);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    out = NULL;
    out_len = 0;

    /* Dark theme reaches formula rules and diagram boxes/strokes. */
    {
        static const char *const k_both =
            "$$\n\\frac{A}{B}\n$$\n\n```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n";
        yamd_pdf_options o;
        yamd_pdf_options_init(&o);
        o.dark = 1;
        YAMD_CHECK_INT(yamd_export_pdf(k_both, strlen(k_both), &o, chain, NULL, NULL, NULL,
                                       &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(io_pdf_load(&pdf, out, out_len));
        if (pdf.data) {
            YAMD_CHECK_INT(io_pdf_count(&pdf, "0.188 0.212 0.239 rg"), 8); /* borders (bar uses text ink) */
            YAMD_CHECK_INT(io_pdf_count(&pdf, "0.165 0.188 0.227 rg"), 2);  /* node fills */
            YAMD_CHECK_INT(io_pdf_count(&pdf, "0.545 0.580 0.620 RG"), 3);  /* edge strokes */
            YAMD_CHECK_INT(io_pdf_count(&pdf, " l S Q"), 3);
            io_pdf_free(&pdf);
        }
        free(out);
    }
    out = NULL;
    out_len = 0;

    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* TC-IO-022: HTML export draws formulas and diagrams as inline SVG from the
 * math/diagram layout kernels instead of dumping their source text. The SVG
 * uses currentColor/opacity so the page CSS keeps light/dark control; a
 * malformed formula still falls back to its escaped source; labels are XML
 * escaped. */
static void case_html_visual_svg(void) {
    static const char *const k_doc =
        "$$\n\\frac{A}{B}\n$$\n\n"
        "```mermaid\ngraph TD\nA[ABC&] -->|LBL| B[ABCD]\n```\n\n"
        "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
        "activate A\nA->>B: ABCD\ndeactivate A\nA->>A: ABC\n```\n\n"
        "$$\n\\frac{C}{D\n$$\n";
    yamd_html_export_options opts;
    char *out = NULL;
    size_t out_len = 0;
    char err[256];

    yamd_html_export_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_html(k_doc, strlen(k_doc), &opts, &out, &out_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK_STR(err, "");
        YAMD_CHECK(io_has(out, "<div class=\"math\"><svg xmlns=\"http://www.w3.org/2000/svg\" "
                               "class=\"math\""));
        YAMD_CHECK(io_has(out, "viewBox=\"0 0 "));
        YAMD_CHECK(io_has(out, "font-family=\"Cambria Math, STIX Two Math, Latin Modern Math, "
                               "serif\""));
        YAMD_CHECK(io_has(out, "style=\"max-width:100%;height:auto\">"));
        YAMD_CHECK_FALSE(io_has(out, "fill=\"#d0d7de\"")); /* fraction bar uses text ink */
        YAMD_CHECK(io_has(out, ">A</text>"));
        YAMD_CHECK(io_has(out, ">B</text>"));
        YAMD_CHECK(io_has(out, "<div class=\"diagram mermaid\"><svg "
                               "xmlns=\"http://www.w3.org/2000/svg\" class=\"diagram\""));
        YAMD_CHECK(io_has(out, "font-family=\"system-ui, -apple-system, Segoe UI, sans-serif\""));
        YAMD_CHECK(io_has(out, ">ABC&amp;</text>"));
        YAMD_CHECK(io_has(out, ">ABCD</text>"));
        YAMD_CHECK(io_has(out, ">LBL</text>"));
        YAMD_CHECK_INT(io_count_substr(out, "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                                             "class=\"math\""),
                       1);
        YAMD_CHECK_INT(io_count_substr(out, "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                                             "class=\"diagram\""),
                       2);
        YAMD_CHECK_INT(io_count_substr(out, "<line "), 13);
        YAMD_CHECK_INT(io_count_substr(out, "stroke=\"#57606a\""), 13);
        YAMD_CHECK_INT(io_count_substr(out, "fill=\"#eff1f3\""), 5);
        YAMD_CHECK_INT(io_count_substr(out, "stroke=\"#d0d7de\""), 5);
        YAMD_CHECK_INT(io_count_substr(out, "fill=\"#d0d7de\""), 0);
        YAMD_CHECK_INT(io_count_substr(out, "fill=\"#24292f\""), 10); /* 9 labels + fraction bar */
        YAMD_CHECK_INT(io_count_substr(out, "text-anchor=\"middle\""), 7);
        YAMD_CHECK_FALSE(io_has(out, "currentColor"));
        YAMD_CHECK_FALSE(io_has(out, "fill-opacity"));
        YAMD_CHECK_FALSE(io_has(out, "stroke-opacity"));
        YAMD_CHECK_FALSE(io_has(out, "graph TD"));
        YAMD_CHECK_FALSE(io_has(out, "participant A"));
        YAMD_CHECK(io_has(out, "\\frac{C}{D"));
        YAMD_CHECK_INT(io_count_substr(out, "\\frac{A}{B"), 0);
        free(out);
    }
    /* A dark theme palette reaches the SVG colours; theme-file cascade tokens
     * come through the same pointer. */
    {
        static const char *const k_dark_doc =
            "$$\n\\frac{A}{B}\n$$\n\n```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\n```\n";
        yamd_theme dark;
        yamd_html_export_options dopts;
        char *dout = NULL;
        size_t dlen = 0;
        yamd_theme_init(&dark, YAMD_THEME_DARK);
        yamd_html_export_options_init(&dopts);
        dopts.theme = &dark;
        YAMD_CHECK_INT(yamd_export_html(k_dark_doc, strlen(k_dark_doc), &dopts, &dout, &dlen,
                                        err, sizeof err),
                       1);
        YAMD_CHECK(dout != NULL);
        if (dout) {
            YAMD_CHECK_INT(io_count_substr(dout, "fill=\"#c9d1d9\""), 5); /* labels + fraction bar */
            YAMD_CHECK_INT(io_count_substr(dout, "fill=\"#30363d\""), 0);
            YAMD_CHECK_INT(io_count_substr(dout, "fill=\"#2a303a\""), 2);
            YAMD_CHECK_INT(io_count_substr(dout, "stroke=\"#30363d\""), 2);
            YAMD_CHECK_INT(io_count_substr(dout, "stroke=\"#8b949e\""), 3);
            YAMD_CHECK_FALSE(io_has(dout, "#24292f"));
            free(dout);
        }
    }
    /* A skip-layer edge is an SVG path with two arrowhead lines. */
    {
        static const char *const k_curve =
            "```mermaid\ngraph TD\nA[ABC] --> B[ABCD]\nB --> C[ABC]\n"
            "A -->|LBL| C[ABCD]\n```\n";
        yamd_html_export_options copts;
        char *cout = NULL;
        size_t clen = 0;
        yamd_html_export_options_init(&copts);
        YAMD_CHECK_INT(yamd_export_html(k_curve, strlen(k_curve), &copts, &cout, &clen, err,
                                        sizeof err),
                       1);
        YAMD_CHECK(cout != NULL);
        if (cout) {
            YAMD_CHECK_INT(io_count_substr(cout, "<path d=\"M "), 1);
            YAMD_CHECK(io_has(cout, "Q "));
            YAMD_CHECK(io_has(cout, "fill=\"none\""));
            YAMD_CHECK(io_has(cout, "stroke=\"#57606a\""));
            YAMD_CHECK_INT(io_count_substr(cout, "<line "), 8);
            YAMD_CHECK(io_has(cout, "<text x=\"94.00\" y=\"101.60\" font-size=\"12.00\" "
                                   "text-anchor=\"middle\" fill=\"#24292f\">LBL</text>"));
            free(cout);
        }
    }
    /* Autonumbered sequence messages carry the running number in their SVG
     * label, while `autonumber off` leaves later messages unnumbered. */
    {
        static const char *const k_num =
            "```mermaid\nsequenceDiagram\nparticipant A as ABC\nparticipant B as ABCD\n"
            "autonumber\nA->>B: ABCD\nA->>B: ABCD\nautonumber off\nA->>B: ABCD\n```\n";
        yamd_html_export_options nopts;
        char *nout = NULL;
        size_t nlen = 0;
        yamd_html_export_options_init(&nopts);
        YAMD_CHECK_INT(yamd_export_html(k_num, strlen(k_num), &nopts, &nout, &nlen, err,
                                        sizeof err),
                       1);
        YAMD_CHECK(nout != NULL);
        if (nout) {
            YAMD_CHECK(io_has(nout, ">1. ABCD</text>"));
            YAMD_CHECK(io_has(nout, ">2. ABCD</text>"));
            YAMD_CHECK_FALSE(io_has(nout, ">3. ABCD</text>"));
            YAMD_CHECK(io_has(nout, ">ABCD</text>"));
            free(nout);
        }
    }
    /* The editor's own HTML renderer (not export) keeps its source-level div
     * output: the SVG path is export-only. */
    {
        static const char *const k_small =
            "$$\nx^2\n$$\n\n```mermaid\ngraph TD\nA-->B\n```\n";
        yamd_md_options mopts;
        yamd_md_document *md;
        yamd_md_buf buf;
        yamd_md_options_typora(&mopts);
        md = yamd_md_parse(k_small, strlen(k_small), &mopts);
        YAMD_CHECK(md != NULL);
        if (md) {
            yamd_md_buf_init(&buf);
            yamd_md_render_html(md, &buf);
            YAMD_CHECK(buf.data != NULL);
            if (buf.data) {
                YAMD_CHECK(io_has(buf.data, "<div class=\"math\">"));
                YAMD_CHECK(io_has(buf.data, "<div class=\"diagram mermaid\">"));
                YAMD_CHECK_FALSE(io_has(buf.data, "<svg"));
            }
            yamd_md_buf_free(&buf);
            yamd_md_free(md);
        }
    }
}

/* ---- ZIP package inspection helpers (TC-IO-026..028) ------------------- */

#define IO_ZIP_MAX_ENTRIES 64

typedef struct io_zip_entry {
    char name[160];
    unsigned int flags;
    unsigned int method;
    unsigned long crc;
    unsigned long size;
    const unsigned char *data;
} io_zip_entry;

typedef struct io_zip {
    int count;
    io_zip_entry entries[IO_ZIP_MAX_ENTRIES];
} io_zip;

static unsigned io_zip_u16(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static unsigned long io_zip_u32(const unsigned char *p) {
    return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
           ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static unsigned long io_zip_crc32(const unsigned char *data, size_t len) {
    unsigned long crc = 0xfffffffful;
    size_t i;
    for (i = 0; i < len; i++) {
        int k;
        crc ^= data[i];
        for (k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xedb88320ul & (0ul - (crc & 1ul)));
    }
    return crc ^ 0xfffffffful;
}

static int io_zip_load(io_zip *z, const unsigned char *data, size_t len) {
    size_t eocd = (size_t)-1, cd_off, cd_size, pos, scan;
    unsigned entries, i;
    if (!z || !data) return 0;
    memset(z, 0, sizeof *z);
    if (len < 22) return 0;
    for (scan = len - 22 + 1; scan-- > 0;) {
        if (data[scan] == 0x50 && data[scan + 1] == 0x4b && data[scan + 2] == 0x05 &&
            data[scan + 3] == 0x06) {
            eocd = scan;
            break;
        }
    }
    if (eocd == (size_t)-1) return 0;
    if (io_zip_u16(data + eocd + 4) != 0 || io_zip_u16(data + eocd + 6) != 0) return 0;
    entries = io_zip_u16(data + eocd + 8);
    if (entries != io_zip_u16(data + eocd + 10)) return 0;
    entries = io_zip_u16(data + eocd + 10);
    cd_size = io_zip_u32(data + eocd + 12);
    cd_off = io_zip_u32(data + eocd + 16);
    if (io_zip_u16(data + eocd + 20) != len - eocd - 22) return 0;
    if (entries == 0 || entries > IO_ZIP_MAX_ENTRIES) return 0;
    if (cd_off + cd_size != eocd) return 0;
    z->count = (int)entries;
    pos = cd_off;
    for (i = 0; i < entries; i++) {
        io_zip_entry *e = &z->entries[i];
        size_t need, name_len, extra_len, comment_len, local_off, data_off;
        if (pos + 46 > cd_off + cd_size) return 0;
        if (data[pos] != 0x50 || data[pos + 1] != 0x4b || data[pos + 2] != 0x01 ||
            data[pos + 3] != 0x02)
            return 0;
        e->flags = io_zip_u16(data + pos + 8);
        e->method = io_zip_u16(data + pos + 10);
        e->crc = io_zip_u32(data + pos + 16);
        need = io_zip_u32(data + pos + 20);
        name_len = io_zip_u16(data + pos + 28);
        extra_len = io_zip_u16(data + pos + 30);
        comment_len = io_zip_u16(data + pos + 32);
        local_off = io_zip_u32(data + pos + 42);
        if (e->method != 0 || need != io_zip_u32(data + pos + 24) || name_len == 0 ||
            name_len >= sizeof e->name)
            return 0;
        if (pos + 46 + name_len + extra_len + comment_len > cd_off + cd_size) return 0;
        memcpy(e->name, data + pos + 46, name_len);
        e->name[name_len] = '\0';
        if (local_off + 30 > len) return 0;
        if (data[local_off] != 0x50 || data[local_off + 1] != 0x4b ||
            data[local_off + 2] != 0x03 || data[local_off + 3] != 0x04)
            return 0;
        if (io_zip_u16(data + local_off + 6) != e->flags ||
            io_zip_u16(data + local_off + 8) != e->method ||
            io_zip_u32(data + local_off + 14) != e->crc ||
            io_zip_u32(data + local_off + 18) != need ||
            io_zip_u32(data + local_off + 22) != need ||
            io_zip_u16(data + local_off + 26) != name_len)
            return 0;
        data_off = local_off + 30 + io_zip_u16(data + local_off + 26) +
                   io_zip_u16(data + local_off + 28);
        if (data_off > len || need > len - data_off) return 0;
        if (memcmp(data + local_off + 30, e->name, name_len) != 0) return 0;
        e->size = (unsigned long)need;
        e->data = data + data_off;
        if (io_zip_crc32(e->data, e->size) != e->crc) return 0;
        pos += 46 + name_len + extra_len + comment_len;
    }
    if (pos != cd_off + cd_size) return 0;
    return 1;
}

static const io_zip_entry *io_zip_find(const io_zip *z, const char *name) {
    int i;
    if (!z || !name) return NULL;
    for (i = 0; i < z->count; i++) {
        if (strcmp(z->entries[i].name, name) == 0) return &z->entries[i];
    }
    return NULL;
}

static int io_bytes_has(const unsigned char *data, size_t len, const char *needle) {
    size_t n = strlen(needle), i;
    if (!data || !needle || n == 0 || len < n) return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(data + i, needle, n) == 0) return 1;
    }
    return 0;
}

static int io_bytes_count(const unsigned char *data, size_t len, const char *needle) {
    size_t n = strlen(needle), i;
    int count = 0;
    if (!data || !needle || n == 0 || len < n) return 0;
    for (i = 0; i + n <= len; i++) {
        if (memcmp(data + i, needle, n) == 0) count++;
    }
    return count;
}

static int io_zip_has(const io_zip *z, const char *entry, const char *needle) {
    const io_zip_entry *e = io_zip_find(z, entry);
    return e && io_bytes_has(e->data, e->size, needle);
}

static int io_zip_count(const io_zip *z, const char *entry, const char *needle) {
    const io_zip_entry *e = io_zip_find(z, entry);
    return e ? io_bytes_count(e->data, e->size, needle) : 0;
}

static int io_zip_corrupt_rejected(const unsigned char *data, size_t len) {
    io_zip z;
    unsigned char *bad;
    int ok = 1;
    YAMD_CHECK_FALSE(io_zip_load(&z, data, len - 5));
    bad = (unsigned char *)malloc(len);
    if (!bad) return 0;
    memcpy(bad, data, len);
    bad[len / 2] ^= 0xff;
    YAMD_CHECK_FALSE(io_zip_load(&z, bad, len));
    free(bad);
    return ok;
}

static const char k_pkg_doc[] =
    "---\n"
    "title: Ignored\n"
    "---\n"
    "\n"
    "[TOC]\n"
    "\n"
    "# Main Title\n"
    "\n"
    "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O and x^2^.\n"
    "Code `a_b$c#d~e^f\\g` and [link](https://example.com/a_b) ![alt](img/pic.png) "
    "$E=mc^2$.\n"
    "Line one\\\nLine two.[^n]\n"
    "\n"
    "Unicode \xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2.\n"
    "\n"
    "## Sub Heading\n"
    "\n"
    "> Quoted *text*\n"
    "\n"
    "> [!NOTE]\n"
    "> Note body\n"
    "\n"
    "- item one\n"
    "- item two\n"
    "\n"
    "3. third\n"
    "4. fourth\n"
    "\n"
    "- [x] done\n"
    "- [ ] todo\n"
    "\n"
    "```c\n"
    "int x = 1; // % & _\n"
    "  indented  here\n"
    "```\n"
    "\n"
    "$$\n"
    "a^2 + b^2 = c^2\n"
    "$$\n"
    "\n"
    "```mermaid\n"
    "graph TD\n"
    "A --> B\n"
    "```\n"
    "\n"
    "| Left | Center | Right |\n"
    "| :--- | :---: | ---: |\n"
    "| A | B | C |\n"
    "\n"
    "---\n"
    "\n"
    "<div>raw & html</div>\n"
    "\n"
    "Unsafe [click](javascript:alert(1)) and ![pic](vbscript:evil).\n"
    "\n"
    "# Second Chapter\n"
    "\n"
    "Second body with **bold**.\n"
    "\n"
    "[^n]: Footnote body *here*\n";

static const char k_pkg_strict[] =
    "---\ntitle: Hidden\n---\n\n# Hi\n\n==mark== and $x$ and [bad](javascript:x)\n";

/* TC-IO-023: LaTeX export (FR-IO-004). The Markdown tree becomes a
 * standalone article document with escaping, headings, lists, quotes,
 * admonitions, code/math/diagram verbatim blocks, tables, links/images,
 * footnotes, TOC, raw HTML comments and strict mode; the Export dialog and
 * worker write a .tex file, remember the format and support direct export. */
static void case_export_latex(void) {
    static const char *const k_doc =
        "---\n"
        "title: Ignored\n"
        "---\n"
        "\n"
        "[TOC]\n"
        "\n"
        "# Main Title\n"
        "\n"
        "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O and x^2^.\n"
        "Code `a_b$c#d~e^f\\g` and [link](https://example.com/a_b) ![alt](img/pic.png) "
        "$E=mc^2$.\n"
        "Line one\\\nLine two.[^n]\n"
        "\n"
        "## Sub Heading\n"
        "\n"
        "> Quoted *text*\n"
        "\n"
        "> [!NOTE]\n"
        "> Note body\n"
        "\n"
        "- item one\n"
        "- item two\n"
        "\n"
        "3. third\n"
        "4. fourth\n"
        "\n"
        "```c\n"
        "int x = 1; // % & _\n"
        "```\n"
        "\n"
        "$$\n"
        "a^2 + b^2 = c^2\n"
        "$$\n"
        "\n"
        "```mermaid\n"
        "graph TD\n"
        "A --> B\n"
        "```\n"
        "\n"
        "| Left | Center | Right |\n"
        "| :--- | :---: | ---: |\n"
        "| A | B | C |\n"
        "\n"
        "---\n"
        "\n"
        "<div>raw & html</div>\n"
        "\n"
        "[^n]: Footnote body *here*\n";
    static const char *const k_strict =
        "---\ntitle: Hidden\n---\n\n# Hi\n\n==mark== and $x$\n";
    char dir[1024], docs[1100], note[1200], cfg[1100], out_tex[1300], direct_tex[1300];
    char dlg_tex[1300];
    char err[256], *out = NULL, *strict_out = NULL;
    size_t out_len = 0, strict_len = 0;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    char *disk;
    size_t disk_len = 0;

    YAMD_CHECK_INT(yamd_export_latex(NULL, 3, 0, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_latex("x", 1, 0, NULL, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_latex("x", 1, 0, &out, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");

    YAMD_CHECK_INT(yamd_export_latex(k_doc, strlen(k_doc), 0, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "\\documentclass{article}\n"));
        YAMD_CHECK(io_has(out, "\\usepackage{hyperref}\n"));
        YAMD_CHECK(io_has(out, "\\usepackage{graphicx}\n"));
        YAMD_CHECK(io_has(out, "\\usepackage{amsmath}\n"));
        YAMD_CHECK(io_has(out, "\\usepackage[normalem]{ulem}\n"));
        YAMD_CHECK(io_has(out, "\\usepackage{soul}\n"));
        YAMD_CHECK(io_has(out, "\\begin{document}\n\n"));
        YAMD_CHECK(io_has(out, "\\end{document}\n"));
        YAMD_CHECK_FALSE(io_has(out, "title: Ignored"));
        YAMD_CHECK(io_has(out, "\\tableofcontents\n\n"));
        YAMD_CHECK(io_has(out, "\\section{Main Title}\n\n"));
        YAMD_CHECK(io_has(out, "\\subsection{Sub Heading}\n\n"));
        YAMD_CHECK(io_has(out, "Text 50\\% \\& \\#tag \\{a\\} with \\emph{em} \\textbf{bold} "
                              "\\sout{del} \\hl{mark} H\\textsubscript{2}O and "
                              "x\\textsuperscript{2}."));
        YAMD_CHECK(io_has(out, "\\texttt{a\\_b\\$c\\#d\\textasciitilde{}e"
                              "\\textasciicircum{}f\\textbackslash{}g}"));
        YAMD_CHECK(io_has(out, "\\href{https://example.com/a\\_b}{link}"));
        YAMD_CHECK(io_has(out, "\\includegraphics[width=\\linewidth]{img/pic.png}"));
        YAMD_CHECK(io_has(out, "$E=mc^2$"));
        YAMD_CHECK(io_has(out, "Line one\\\\\nLine two.\\footnote{Footnote body \\emph{here}}"));
        YAMD_CHECK(io_has(out, "\\begin{quote}\nQuoted \\emph{text}\n"));
        YAMD_CHECK(io_has(out, "\\begin{quote}\n\\textbf{Note:}\nNote body\n"));
        YAMD_CHECK(io_has(out, "\\begin{itemize}\n\\item item one\n\\item item two\n"
                              "\\end{itemize}\n\n"));
        YAMD_CHECK(io_has(out, "\\begin{enumerate}\n\\setcounter{enumi}{2}\n"
                              "\\item third\n\\item fourth\n\\end{enumerate}\n\n"));
        YAMD_CHECK(io_has(out, "\\begin{verbatim}\nint x = 1; // % & _\n\\end{verbatim}\n\n"));
        YAMD_CHECK(io_has(out, "\\[\na^2 + b^2 = c^2\n\\]\n\n"));
        YAMD_CHECK(io_has(out, "\\begin{verbatim}\ngraph TD\nA --> B\n\\end{verbatim}\n\n"));
        YAMD_CHECK(io_has(out, "\\begin{tabular}{lcr}\n\\hline\nLeft & Center & Right \\\\\n"
                              "\\hline\nA & B & C \\\\\n\\end{tabular}\n\n"));
        YAMD_CHECK(io_has(out, "\\noindent\\rule{\\linewidth}{0.4pt}\n\n"));
        YAMD_CHECK(io_has(out, "% <div>raw & html</div>\n\n"));
        YAMD_CHECK_FALSE(io_has(out, "Footnote body \\emph{here}\n"));
        YAMD_CHECK_INT(io_count_substr(out, "\\begin{quote}"), 2);
        YAMD_CHECK_INT(io_count_substr(out, "\\footnote{"), 1);
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_export_latex(k_strict, strlen(k_strict), 1, &strict_out, &strict_len,
                                     err, sizeof err),
                   1);
    YAMD_CHECK(strict_out != NULL);
    if (strict_out) {
        YAMD_CHECK_FALSE(io_has(strict_out, "Hidden"));
        YAMD_CHECK_FALSE(io_has(strict_out, "\\hl{"));
        YAMD_CHECK(io_has(strict_out, "==mark== and \\$x\\$"));
        free(strict_out);
        strict_out = NULL;
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_tex, sizeof out_tex, "%s/out.tex", docs);
    snprintf(direct_tex, sizeof direct_tex, "%s/note.tex", docs);
    snprintf(dlg_tex, sizeof dlg_tex, "%s/dlg.tex", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_latex_file(k_doc, strlen(k_doc), 0, out_tex, err, sizeof err), 1);
    disk = io_read_bytes(out_tex, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(disk_len > 200);
        YAMD_CHECK(io_has(disk, "\\documentclass{article}"));
        YAMD_CHECK(io_has(disk, "\\section{Main Title}"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_latex_file(k_doc, strlen(k_doc), 0, "", err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_latex_file(k_doc, strlen(k_doc), 0, "/no_such_dir/x.tex", err,
                                          sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "LaTeX"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_LATEX);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export LaTeX", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.tex");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export LaTeX", "dlg.tex"));
    YAMD_CHECK_STR(app.message, "Exported dlg.tex");
    disk = io_read_bytes(dlg_tex, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "\\section{Dialog Title}"));
        YAMD_CHECK(io_has(disk, "Body \\emph{em}."));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_LATEX);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_LATEX);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.tex");
    disk = io_read_bytes(direct_tex, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "\\section{Dialog Title}"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-026: DOCX export (FR-IO-004). The Markdown document becomes a
 * WordprocessingML package with Content_Types, package/document rels,
 * document.xml, styles, numbering, footnotes and docProps; covers headings,
 * inline formatting, links, image fields, footnotes, lists with start values,
 * quotes/admonitions, code/math/diagram blocks, tables, thematic breaks, TOC,
 * strict mode and atomic writing; the dialog and worker write .docx files. */
static void case_export_docx(void) {
    /* FR-IO-004 */
    char dir[1024], docs[1100], note[1200], cfg[1100], out_docx[1300], direct_docx[1300];
    char dlg_docx[1300], err[256], *disk;
    size_t disk_len = 0;
    unsigned char *bytes = NULL, *strict_bytes = NULL;
    size_t bytes_len = 0, strict_len = 0;
    io_zip z;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;

    YAMD_CHECK_INT(yamd_export_docx(NULL, 3, 0, &bytes, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_docx("x", 1, 0, NULL, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_docx("x", 1, 0, &bytes, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    {
        yamd_zip *raw = yamd_zip_create();
        unsigned char *raw_bytes = NULL;
        size_t raw_len = 0;
        YAMD_CHECK(raw != NULL);
        YAMD_CHECK_INT(yamd_zip_add(NULL, "a", "x", 1), 0);
        YAMD_CHECK_INT(yamd_zip_add(raw, "", "x", 1), 0);
        YAMD_CHECK_INT(yamd_zip_add(raw, "a.txt", NULL, 1), 0);
        YAMD_CHECK_INT(yamd_zip_add(raw, "a.txt", "A", 1), 1);
        YAMD_CHECK_INT(yamd_zip_add(raw, "a.txt", "B", 1), 0);
        YAMD_CHECK_INT(yamd_zip_finish(raw, NULL, &raw_len), 0);
        YAMD_CHECK_INT(yamd_zip_finish(raw, &raw_bytes, &raw_len), 1);
        YAMD_CHECK(raw_bytes != NULL && raw_len > 100);
        if (raw_bytes && io_zip_load(&z, raw_bytes, raw_len)) {
            YAMD_CHECK_INT(z.count, 1);
            YAMD_CHECK_STR(z.entries[0].name, "a.txt");
            YAMD_CHECK(z.entries[0].size == 1 && z.entries[0].data[0] == 'A');
        } else {
            YAMD_CHECK(0);
        }
        free(raw_bytes);
        yamd_zip_free(raw);
        yamd_zip_free(NULL);
    }

    YAMD_CHECK_INT(yamd_export_docx(k_pkg_doc, strlen(k_pkg_doc), 0, &bytes, &bytes_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK(bytes != NULL && bytes_len > 1000);
    if (bytes && io_zip_load(&z, bytes, bytes_len)) {
        const io_zip_entry *e;
        YAMD_CHECK_INT(z.count, 9);
        YAMD_CHECK_STR(z.entries[0].name, "[Content_Types].xml");
        YAMD_CHECK_INT(z.entries[0].method, 0);
        YAMD_CHECK_INT(z.entries[0].flags, 0x0800);
        YAMD_CHECK(io_zip_find(&z, "_rels/.rels") != NULL);
        YAMD_CHECK(io_zip_find(&z, "word/document.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "word/styles.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "word/numbering.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "word/footnotes.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "word/_rels/document.xml.rels") != NULL);
        YAMD_CHECK(io_zip_find(&z, "docProps/core.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "docProps/app.xml") != NULL);

        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "Extension=\"rels\""));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "Extension=\"xml\""));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/word/document.xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "wordprocessingml.document.main+xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/word/styles.xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/word/numbering.xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/word/footnotes.xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/docProps/core.xml"));
        YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "/docProps/app.xml"));
        YAMD_CHECK(io_zip_has(&z, "_rels/.rels", "relationships/officeDocument"));
        YAMD_CHECK(io_zip_has(&z, "_rels/.rels", "Target=\"word/document.xml\""));
        YAMD_CHECK(io_zip_has(&z, "_rels/.rels", "Target=\"docProps/core.xml\""));
        YAMD_CHECK(io_zip_has(&z, "_rels/.rels", "Target=\"docProps/app.xml\""));

        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:body>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:sectPr>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "title: Ignored"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "Footnote body"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:instrText xml:space=\"preserve\"> TOC \\o \"1-3\" \\h \\z \\u </w:instrText>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Table of Contents"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:fldCharType=\"begin\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:fldCharType=\"separate\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:fldCharType=\"end\""));
        YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "w:val=\"Heading1\""), 2);
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:val=\"Heading2\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "Text 50% &amp; #tag {a} with "));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:rPr><w:i/></w:rPr><w:t xml:space=\"preserve\">em</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:rPr><w:b/></w:rPr><w:t xml:space=\"preserve\">bold</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:rPr><w:strike/></w:rPr><w:t xml:space=\"preserve\">del</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:highlight w:val=\"yellow\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:vertAlign w:val=\"subscript\"/></w:rPr><w:t xml:space=\"preserve\">2</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:vertAlign w:val=\"superscript\"/></w:rPr><w:t xml:space=\"preserve\">2</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "w:ascii=\"Courier New\" w:hAnsi=\"Courier New\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "a_b$c#d~e^f\\g</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:ascii=\"Cambria Math\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "E=mc^2</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:br/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:footnoteReference w:id=\"1\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:hyperlink r:id=\"rId4\"><w:r><w:rPr><w:rStyle w:val=\"Hyperlink\"/>"
                              "</w:rPr><w:t xml:space=\"preserve\">link</w:t></w:r></w:hyperlink>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "INCLUDEPICTURE \"img/pic.png\" \\d "));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:t xml:space=\"preserve\">alt</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "\xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2."));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:pStyle w:val=\"Quote\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:left w:val=\"single\""));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:b/></w:rPr><w:t xml:space=\"preserve\">Note:</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Note body"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"1\"/></w:numPr>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"2\"/></w:numPr>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:numPr><w:ilvl w:val=\"0\"/><w:numId w:val=\"3\"/></w:numPr>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:t xml:space=\"preserve\">[x] </w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:t xml:space=\"preserve\">[ ] </w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:pStyle w:val=\"Code\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "int x = 1; // % &amp; _</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:jc w:val=\"center\"/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pPr><w:pStyle w:val=\"Normal\"/><w:jc w:val=\"center\"/></w:pPr>"
                              "<w:r><w:rPr><w:rFonts w:ascii=\"Cambria Math\" "
                              "w:hAnsi=\"Cambria Math\"/></w:rPr><w:t xml:space=\"preserve\">"
                              "a^2 + b^2 = c^2</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "graph TD</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "A --&gt; B</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:tbl><w:tblPr><w:tblStyle w:val=\"TableGrid\"/>"));
        YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "<w:gridCol w:w=\"3000\"/>"), 3);
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "<w:tblHeader/>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pStyle w:val=\"TableText\"/><w:jc w:val=\"center\"/></w:pPr>"
                              "<w:r><w:rPr><w:b/></w:rPr><w:t xml:space=\"preserve\">Center</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pStyle w:val=\"TableText\"/><w:jc w:val=\"right\"/></w:pPr>"
                              "<w:r><w:rPr><w:b/></w:rPr><w:t xml:space=\"preserve\">Right</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pStyle w:val=\"TableText\"/><w:jc w:val=\"left\"/></w:pPr>"
                              "<w:r><w:rPr><w:b/></w:rPr><w:t xml:space=\"preserve\">Left</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:tcW w:w=\"3000\" w:type=\"dxa\"/></w:tcPr><w:p>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pBdr><w:bottom w:val=\"single\" w:sz=\"6\" "
                              "w:space=\"1\" w:color=\"auto\"/></w:pBdr>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "&lt;div&gt;raw &amp; html&lt;/div&gt;</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Second Chapter"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:rPr><w:b/></w:rPr><w:t xml:space=\"preserve\">bold</w:t>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "javascript:"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "vbscript:"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "click"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "[Image: pic]"));

        YAMD_CHECK(io_zip_has(&z, "word/styles.xml", "w:styleId=\"Heading1\""));
        YAMD_CHECK(io_zip_has(&z, "word/styles.xml", "w:styleId=\"Code\""));
        YAMD_CHECK(io_zip_has(&z, "word/styles.xml", "w:styleId=\"Hyperlink\""));
        YAMD_CHECK(io_zip_has(&z, "word/styles.xml", "w:styleId=\"FootnoteReference\""));
        YAMD_CHECK(io_zip_has(&z, "word/styles.xml", "w:styleId=\"TableGrid\""));
        YAMD_CHECK(io_zip_has(&z, "word/numbering.xml", "w:abstractNumId=\"0\""));
        YAMD_CHECK(io_zip_has(&z, "word/numbering.xml", "w:val=\"bullet\""));
        YAMD_CHECK(io_zip_has(&z, "word/numbering.xml", "w:val=\"decimal\""));
        YAMD_CHECK(io_zip_has(&z, "word/numbering.xml", "w:val=\"%1.\""));
        YAMD_CHECK(io_zip_has(&z, "word/numbering.xml",
                              "<w:num w:numId=\"2\"><w:abstractNumId w:val=\"1\"/>"
                              "<w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"3\"/>"
                              "</w:lvlOverride></w:num>"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml",
                              "<w:footnote w:type=\"separator\" w:id=\"-1\">"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml", "<w:continuationSeparator/>"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml", "<w:footnote w:id=\"1\">"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml", "<w:footnoteRef/>"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml",
                              "Footnote body </w:t></w:r><w:r><w:rPr><w:i/></w:rPr>"));
        YAMD_CHECK(io_zip_has(&z, "word/footnotes.xml",
                              "<w:rPr><w:i/></w:rPr><w:t xml:space=\"preserve\">here</w:t>"));
        YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels",
                              "Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\""));
        YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels", "Target=\"numbering.xml\""));
        YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels", "Target=\"footnotes.xml\""));
        YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels",
                              "Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"https://example.com/a_b\" TargetMode=\"External\""));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/_rels/document.xml.rels", "javascript:"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/_rels/document.xml.rels", "vbscript:"));
        YAMD_CHECK_INT(io_zip_count(&z, "word/_rels/document.xml.rels", "<Relationship "), 4);
        YAMD_CHECK(io_zip_has(&z, "docProps/core.xml", "<dc:title>Document</dc:title>"));
        YAMD_CHECK(io_zip_has(&z, "docProps/core.xml", "<dc:creator>YaMD</dc:creator>"));
        YAMD_CHECK(io_zip_has(&z, "docProps/app.xml", "<Application>YaMD</Application>"));
        e = io_zip_find(&z, "word/document.xml");
        YAMD_CHECK(e != NULL && e->size > 500);
    } else {
        YAMD_CHECK(0);
    }
    YAMD_CHECK(io_zip_corrupt_rejected(bytes, bytes_len));

    YAMD_CHECK_INT(yamd_export_docx(k_pkg_strict, strlen(k_pkg_strict), 1, &strict_bytes,
                                    &strict_len, err, sizeof err),
                   1);
    YAMD_CHECK(strict_bytes != NULL);
    if (strict_bytes && io_zip_load(&z, strict_bytes, strict_len)) {
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "Hidden"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "<w:highlight"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "javascript:"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "word/document.xml", "Cambria Math"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "==mark== and $x$ and "));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "w:val=\"Heading1\""));
    } else {
        YAMD_CHECK(0);
    }
    free(strict_bytes);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_docx, sizeof out_docx, "%s/out.docx", docs);
    snprintf(direct_docx, sizeof direct_docx, "%s/note.docx", docs);
    snprintf(dlg_docx, sizeof dlg_docx, "%s/dlg.docx", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_docx_file(k_pkg_doc, strlen(k_pkg_doc), 0, out_docx, err,
                                         sizeof err),
                   1);
    disk = io_read_bytes(out_docx, &disk_len);
    YAMD_CHECK(disk != NULL && disk_len > 1000);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Main Title"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Second Chapter"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_docx_file(k_pkg_doc, strlen(k_pkg_doc), 0, "", err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_docx_file(k_pkg_doc, strlen(k_pkg_doc), 0,
                                         "/no_such_dir/x.docx", err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(bytes);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Word (DOCX)"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_DOCX);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export DOCX", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.docx");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export DOCX", "dlg.docx"));
    YAMD_CHECK_STR(app.message, "Exported dlg.docx");
    disk = io_read_bytes(dlg_docx, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:pStyle w:val=\"Heading1\"/></w:pPr>"
                              "<w:r><w:t xml:space=\"preserve\">Dialog Title</w:t></w:r>"));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml",
                              "<w:rPr><w:i/></w:rPr><w:t xml:space=\"preserve\">em</w:t>"));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_DOCX);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_DOCX);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.docx");
    disk = io_read_bytes(direct_docx, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "word/document.xml", "Dialog Title"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    free(bytes);
}

/* TC-027: ODT export (FR-IO-004). The Markdown document becomes an ODF 1.2
 * text package with `mimetype` first, manifest, content, styles and meta;
 * covers headings, inline formatting, links, image frames, footnotes, lists
 * with custom start styles, quotes/admonitions, preformatted code/math/diagram
 * blocks, tables, thematic breaks, TOC, strict mode and atomic writing; the
 * dialog and worker write .odt files. */
static void case_export_odt(void) {
    /* FR-IO-004 */
    char dir[1024], docs[1100], note[1200], cfg[1100], out_odt[1300], direct_odt[1300];
    char dlg_odt[1300], err[256], *disk;
    size_t disk_len = 0;
    unsigned char *bytes = NULL, *strict_bytes = NULL;
    size_t bytes_len = 0, strict_len = 0;
    io_zip z;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;

    YAMD_CHECK_INT(yamd_export_odt(NULL, 3, 0, &bytes, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_odt("x", 1, 0, NULL, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_odt("x", 1, 0, &bytes, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");

    YAMD_CHECK_INT(yamd_export_odt(k_pkg_doc, strlen(k_pkg_doc), 0, &bytes, &bytes_len, err,
                                   sizeof err),
                   1);
    YAMD_CHECK(bytes != NULL && bytes_len > 1000);
    if (bytes && io_zip_load(&z, bytes, bytes_len)) {
        const io_zip_entry *mime;
        YAMD_CHECK_INT(z.count, 5);
        YAMD_CHECK_STR(z.entries[0].name, "mimetype");
        YAMD_CHECK_INT(z.entries[0].method, 0);
        YAMD_CHECK_INT(z.entries[0].flags, 0x0800);
        mime = &z.entries[0];
        YAMD_CHECK_INT((int)mime->size, (int)strlen("application/vnd.oasis.opendocument.text"));
        YAMD_CHECK(mime->size == strlen("application/vnd.oasis.opendocument.text") &&
                   memcmp(mime->data, "application/vnd.oasis.opendocument.text",
                          mime->size) == 0);
        YAMD_CHECK(io_zip_find(&z, "META-INF/manifest.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "content.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "styles.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "meta.xml") != NULL);

        YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml", "manifest:full-path=\"/\""));
        YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml",
                              "manifest:media-type=\"application/vnd.oasis.opendocument.text\""));
        YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml", "manifest:full-path=\"content.xml\""));
        YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml", "manifest:full-path=\"styles.xml\""));
        YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml", "manifest:full-path=\"meta.xml\""));

        YAMD_CHECK(io_zip_has(&z, "content.xml", "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<office:document-content xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "<office:automatic-styles>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "<office:body><office:text>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "title: Ignored"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:h text:style-name=\"Heading1\" text:outline-level=\"1\">Main Title</text:h>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:h text:style-name=\"Heading2\" text:outline-level=\"2\">Sub Heading</text:h>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:h text:style-name=\"Heading1\" text:outline-level=\"1\">Second Chapter</text:h>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Text 50% &amp; #tag {a} with "));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"Emphasis\">em</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"Strong\">bold</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"Strike\">del</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"Highlight\">mark</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "H<text:span text:style-name=\"Subscript\">2</text:span>O and "
                              "x<text:span text:style-name=\"Superscript\">2</text:span>."));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"CodeInline\">a_b$c#d~e^f\\g</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:span text:style-name=\"MathInline\">E=mc^2</text:span>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:a xlink:type=\"simple\" xlink:href=\"https://example.com/a_b\">link</text:a>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<draw:frame draw:name=\"Image1\" text:anchor-type=\"as-char\" "
                              "svg:width=\"4in\" svg:height=\"3in\"><svg:title>alt</svg:title>"
                              "<draw:image xlink:href=\"img/pic.png\" xlink:type=\"simple\" "
                              "xlink:show=\"embed\" xlink:actuate=\"onLoad\"/></draw:frame>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "<text:line-break/>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:note text:id=\"ftn1\" text:note-class=\"footnote\">"
                              "<text:note-citation>1</text:note-citation><text:note-body>"
                              "<text:p text:style-name=\"Text_20_body\">Footnote body "
                              "<text:span text:style-name=\"Emphasis\">here</text:span>"
                              "</text:p></text:note-body></text:note>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "\xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2."));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Quotations\">Quoted "
                              "<text:span text:style-name=\"Emphasis\">text</text:span></text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Quotations\"><text:span "
                              "text:style-name=\"Strong\">Note:</text:span></text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Quotations\">Note body</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "<text:list text:style-name=\"ListBullet\">"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:list-item><text:p text:style-name=\"Text_20_body\">item one</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:list text:style-name=\"L1\"><text:list-item>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:list-level-style-number text:level=\"1\" style:num-format=\"1\" "
                              "style:num-suffix=\".\" text:start-value=\"3\">"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Text_20_body\">[x] done</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Text_20_body\">[ ] todo</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Preformatted_20_Text\">int x = 1; "
                              "// % &amp; _</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Preformatted_20_Text\">"
                              "<text:s text:c=\"2\"/>indented<text:s text:c=\"2\"/>here"
                              "</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"MathBlock\">a^2 + b^2 = c^2</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "graph TD"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "A --&gt; B"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<table:table table:name=\"Table1\" table:style-name=\"Table1\">"
                              "<table:table-column table:style-name=\"TableColumn\" "
                              "table:number-columns-repeated=\"3\"/>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<table:table-header-rows><table:table-row><table:table-cell "
                              "table:style-name=\"TableCell\" office:value-type=\"string\">"
                              "<text:p text:style-name=\"TableLeft\"><text:span "
                              "text:style-name=\"Strong\">Left</text:span></text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"TableCenter\"><text:span "
                              "text:style-name=\"Strong\">Center</text:span></text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"TableRight\"><text:span "
                              "text:style-name=\"Strong\">Right</text:span></text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"TableCenter\">B</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"TableRight\">C</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "</table:table-header-rows>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Horizontal_20_Line\"/>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "Preformatted_20_Text\">&lt;div&gt;raw &amp; html&lt;/div&gt;</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:table-of-content text:name=\"Table of Contents\">"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "text:outline-level=\"3\""));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Table of Contents</text:p>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "javascript:"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "vbscript:"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Unsafe click and [Image: pic]."));

        YAMD_CHECK(io_zip_has(&z, "styles.xml",
                              "<office:document-styles xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"Heading1\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"Quotations\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"Preformatted_20_Text\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"CodeInline\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"Table1\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"TableCell\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"ListBullet\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"ListNumber\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml",
                              "text:bullet-char=\"\xe2\x80\xa2\""));
        YAMD_CHECK(io_zip_has(&z, "styles.xml", "style:name=\"pm1\""));
        YAMD_CHECK(io_zip_has(&z, "meta.xml",
                              "<office:document-meta xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""));
        YAMD_CHECK(io_zip_has(&z, "meta.xml", "<meta:generator>YaMD</meta:generator>"));
        YAMD_CHECK(io_zip_has(&z, "meta.xml", "<dc:title>Document</dc:title>"));
    } else {
        YAMD_CHECK(0);
    }
    YAMD_CHECK(io_zip_corrupt_rejected(bytes, bytes_len));

    YAMD_CHECK_INT(yamd_export_odt(k_pkg_strict, strlen(k_pkg_strict), 1, &strict_bytes,
                                   &strict_len, err, sizeof err),
                   1);
    YAMD_CHECK(strict_bytes != NULL);
    if (strict_bytes && io_zip_load(&z, strict_bytes, strict_len)) {
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "Hidden"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "text:style-name=\"Highlight\""));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "text:style-name=\"MathInline\""));
        YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "javascript:"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:p text:style-name=\"Text_20_body\">==mark== and $x$ and bad</text:p>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:h text:style-name=\"Heading1\" text:outline-level=\"1\">Hi</text:h>"));
    } else {
        YAMD_CHECK(0);
    }
    free(strict_bytes);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_odt, sizeof out_odt, "%s/out.odt", docs);
    snprintf(direct_odt, sizeof direct_odt, "%s/note.odt", docs);
    snprintf(dlg_odt, sizeof dlg_odt, "%s/dlg.odt", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_odt_file(k_pkg_doc, strlen(k_pkg_doc), 0, out_odt, err,
                                        sizeof err),
                   1);
    disk = io_read_bytes(out_odt, &disk_len);
    YAMD_CHECK(disk != NULL && disk_len > 1000);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Main Title"));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Second Chapter"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_odt_file(k_pkg_doc, strlen(k_pkg_doc), 0, "", err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_odt_file(k_pkg_doc, strlen(k_pkg_doc), 0,
                                        "/no_such_dir/x.odt", err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(bytes);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "OpenDocument (ODT)"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_ODT);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export ODT", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.odt");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export ODT", "dlg.odt"));
    YAMD_CHECK_STR(app.message, "Exported dlg.odt");
    disk = io_read_bytes(dlg_odt, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "<text:h text:style-name=\"Heading1\" text:outline-level=\"1\">Dialog Title</text:h>"));
        YAMD_CHECK(io_zip_has(&z, "content.xml",
                              "Body <text:span text:style-name=\"Emphasis\">em</text:span>.</text:p>"));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_ODT);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_ODT);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.odt");
    disk = io_read_bytes(direct_odt, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "content.xml", "Dialog Title"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    free(bytes);
}

/* TC-028: ePub export (FR-IO-004). The Markdown document becomes an EPUB 3
 * package with `mimetype` first, container.xml, content.opf, nav.xhtml,
 * toc.ncx, style.css and chapter XHTML split at level-1 headings; covers
 * inline formatting, links, images, footnotes, lists with start values,
 * quotes/admonitions, code/math/diagram blocks, tables, thematic breaks,
 * strict mode and atomic writing; the dialog and worker write .epub files. */
static void case_export_epub(void) {
    /* FR-IO-004 */
    char dir[1024], docs[1100], note[1200], cfg[1100], out_epub[1300], direct_epub[1300];
    char dlg_epub[1300], err[256], *disk;
    size_t disk_len = 0;
    unsigned char *bytes = NULL, *strict_bytes = NULL;
    size_t bytes_len = 0, strict_len = 0;
    io_zip z;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;

    YAMD_CHECK_INT(yamd_export_epub(NULL, 3, 0, &bytes, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_epub("x", 1, 0, NULL, &bytes_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_epub("x", 1, 0, &bytes, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");

    YAMD_CHECK_INT(yamd_export_epub(k_pkg_doc, strlen(k_pkg_doc), 0, &bytes, &bytes_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK(bytes != NULL && bytes_len > 1000);
    if (bytes && io_zip_load(&z, bytes, bytes_len)) {
        const io_zip_entry *mime;
        YAMD_CHECK_INT(z.count, 8);
        YAMD_CHECK_STR(z.entries[0].name, "mimetype");
        YAMD_CHECK_INT(z.entries[0].method, 0);
        YAMD_CHECK_INT(z.entries[0].flags, 0x0800);
        mime = &z.entries[0];
        YAMD_CHECK(mime->size == 20 && memcmp(mime->data, "application/epub+zip", 20) == 0);
        YAMD_CHECK(io_zip_find(&z, "META-INF/container.xml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/content.opf") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/nav.xhtml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/toc.ncx") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/style.css") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/chapter1.xhtml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/chapter2.xhtml") != NULL);
        YAMD_CHECK(io_zip_find(&z, "OEBPS/chapter3.xhtml") == NULL);

        YAMD_CHECK(io_zip_has(&z, "META-INF/container.xml",
                              "<rootfile full-path=\"OEBPS/content.opf\" "
                              "media-type=\"application/oebps-package+xml\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" "
                              "unique-identifier=\"pub-id\" xml:lang=\"en\">"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<dc:identifier id=\"pub-id\">urn:yamd:document</dc:identifier>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<dc:title>Main Title</dc:title>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<dc:language>en</dc:language>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<meta property=\"dcterms:modified\">2025-01-01T00:00:00Z</meta>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<item id=\"nav\" href=\"nav.xhtml\" "
                              "media-type=\"application/xhtml+xml\" properties=\"nav\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<item id=\"ncx\" href=\"toc.ncx\" "
                              "media-type=\"application/x-dtbncx+xml\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<item id=\"style\" href=\"style.css\" media-type=\"text/css\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<item id=\"chapter1\" href=\"chapter1.xhtml\" "
                              "media-type=\"application/xhtml+xml\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<item id=\"chapter2\" href=\"chapter2.xhtml\" "
                              "media-type=\"application/xhtml+xml\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf",
                              "<spine toc=\"ncx\">\n<itemref idref=\"chapter1\"/>\n"
                              "<itemref idref=\"chapter2\"/>\n</spine>"));

        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE html>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<html xmlns=\"http://www.w3.org/1999/xhtml\" "
                              "xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"en\" lang=\"en\">"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<head><meta charset=\"utf-8\"/><title>Main Title</title>"
                              "<link rel=\"stylesheet\" type=\"text/css\" href=\"style.css\"/></head>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<h1 id=\"sec-1\">Main Title</h1>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<h2 id=\"sec-2\">Sub Heading</h2>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "Second Chapter"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "title: Ignored"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "id=\"toc\""));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "Text 50% &amp; #tag {a} with <em>em</em> <strong>bold</strong> "
                              "<del>del</del> <mark>mark</mark> H<sub>2</sub>O and "
                              "x<sup>2</sup>."));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "Code <code>a_b$c#d~e^f\\g</code> and "
                              "<a href=\"https://example.com/a_b\">link</a> "
                              "<img src=\"img/pic.png\" alt=\"alt\"/> "
                              "<code class=\"math\">E=mc^2</code>."));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "Line one<br/>Line two."));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<sup><a id=\"fnref1\" href=\"#fn1\" epub:type=\"noteref\">[1]</a></sup>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "\xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2."));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<blockquote>\n<p>Quoted <em>text</em></p>\n</blockquote>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<aside class=\"admonition note\">\n<p><strong>Note:</strong></p>\n"
                              "<p>Note body</p>\n</aside>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<ul>\n<li>item one</li>\n<li>item two</li>\n</ul>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<ol start=\"3\">\n<li>third</li>\n<li>fourth</li>\n</ol>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<li>[x] done</li>\n<li>[ ] todo</li>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<pre class=\"language-c\"><code>int x = 1; // % &amp; _\n"
                              "  indented  here\n</code></pre>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<div class=\"math\">a^2 + b^2 = c^2</div>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<pre class=\"mermaid\">graph TD\nA --&gt; B\n</pre>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<table>\n<thead>\n<tr><th>Left</th><th style=\"text-align:center\">Center</th>"
                              "<th style=\"text-align:right\">Right</th></tr>\n</thead>\n<tbody>\n"
                              "<tr><td>A</td><td style=\"text-align:center\">B</td>"
                              "<td style=\"text-align:right\">C</td></tr>\n</tbody>\n</table>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "<hr/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<pre class=\"html\">&lt;div&gt;raw &amp; html&lt;/div&gt;\n</pre>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "<p>Unsafe click and [Image: pic].</p>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "javascript:"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "vbscript:"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<section class=\"footnotes\">\n<aside id=\"fn1\" "
                              "epub:type=\"footnote\"><p><a href=\"#fnref1\">[1]</a> "
                              "Footnote body <em>here</em></p></aside>\n</section>"));
        YAMD_CHECK_INT(io_zip_count(&z, "OEBPS/chapter1.xhtml", "<aside id=\"fn"), 1);

        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter2.xhtml",
                              "<title>Second Chapter</title>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter2.xhtml",
                              "<h1 id=\"sec-3\">Second Chapter</h1>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter2.xhtml",
                              "<p>Second body with <strong>bold</strong>.</p>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter2.xhtml", "footnotes"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter2.xhtml", "Main Title"));

        YAMD_CHECK(io_zip_has(&z, "OEBPS/nav.xhtml",
                              "<nav epub:type=\"toc\" id=\"toc\">"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/nav.xhtml",
                              "<li class=\"toc-level-1\"><a href=\"chapter1.xhtml#sec-1\">"
                              "Main Title</a></li>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/nav.xhtml",
                              "<li class=\"toc-level-2\"><a href=\"chapter1.xhtml#sec-2\">"
                              "Sub Heading</a></li>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/nav.xhtml",
                              "<li class=\"toc-level-1\"><a href=\"chapter2.xhtml#sec-3\">"
                              "Second Chapter</a></li>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/toc.ncx",
                              "<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/toc.ncx",
                              "<navPoint id=\"navPoint-1\" playOrder=\"1\"><navLabel>"
                              "<text>Main Title</text></navLabel><content src=\"chapter1.xhtml#sec-1\"/>"
                              "</navPoint>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/toc.ncx",
                              "<navPoint id=\"navPoint-2\" playOrder=\"2\"><navLabel>"
                              "<text>Sub Heading</text></navLabel><content src=\"chapter1.xhtml#sec-2\"/>"
                              "</navPoint>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/toc.ncx",
                              "<navPoint id=\"navPoint-3\" playOrder=\"3\"><navLabel>"
                              "<text>Second Chapter</text></navLabel><content src=\"chapter2.xhtml#sec-3\"/>"
                              "</navPoint>"));
        YAMD_CHECK_INT(io_zip_count(&z, "OEBPS/toc.ncx", "<navPoint "), 3);
        YAMD_CHECK(io_zip_has(&z, "OEBPS/style.css", "blockquote, aside.admonition"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/style.css", ".footnotes"));
    } else {
        YAMD_CHECK(0);
    }
    YAMD_CHECK(io_zip_corrupt_rejected(bytes, bytes_len));

    YAMD_CHECK_INT(yamd_export_epub(k_pkg_strict, strlen(k_pkg_strict), 1, &strict_bytes,
                                    &strict_len, err, sizeof err),
                   1);
    YAMD_CHECK(strict_bytes != NULL);
    if (strict_bytes && io_zip_load(&z, strict_bytes, strict_len)) {
        YAMD_CHECK_INT(z.count, 7);
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<dc:title>Hi</dc:title>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<itemref idref=\"chapter1\"/>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<itemref idref=\"chapter2\"/>") == 0);
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<title>Hi</title><link rel=\"stylesheet\""));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "<h1 id=\"sec-1\">Hi</h1>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<p>==mark== and $x$ and bad</p>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "Hidden"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "<mark>"));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "class=\"math\""));
        YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "javascript:"));
    } else {
        YAMD_CHECK(0);
    }
    free(strict_bytes);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_epub, sizeof out_epub, "%s/out.epub", docs);
    snprintf(direct_epub, sizeof direct_epub, "%s/note.epub", docs);
    snprintf(dlg_epub, sizeof dlg_epub, "%s/dlg.epub", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_epub_file(k_pkg_doc, strlen(k_pkg_doc), 0, out_epub, err,
                                         sizeof err),
                   1);
    disk = io_read_bytes(out_epub, &disk_len);
    YAMD_CHECK(disk != NULL && disk_len > 1000);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "Main Title"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter2.xhtml", "Second Chapter"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_epub_file(k_pkg_doc, strlen(k_pkg_doc), 0, "", err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_epub_file(k_pkg_doc, strlen(k_pkg_doc), 0,
                                         "/no_such_dir/x.epub", err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(bytes);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "ePub"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_EPUB);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export ePub", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.epub");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export ePub", "dlg.epub"));
    YAMD_CHECK_STR(app.message, "Exported dlg.epub");
    disk = io_read_bytes(dlg_epub, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "<dc:title>Dialog Title</dc:title>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "<title>Dialog Title</title>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<h1 id=\"sec-1\">Dialog Title</h1>"));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml",
                              "<p>Body <em>em</em>.</p>"));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_EPUB);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_EPUB);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.epub");
    disk = io_read_bytes(direct_epub, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_zip_load(&z, (const unsigned char *)disk, disk_len));
        YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "Dialog Title"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    free(bytes);
}

/* TC-IO-024: RTF export (FR-IO-004). The Markdown tree becomes an RTF 1.x
 * document with a font/colour table, Unicode \u escapes, paragraphs,
 * headings, inline formatting, fields for links/images, footnotes, lists,
 * quotes/admonitions, preformatted code/math/diagram/HTML blocks, tables,
 * thematic breaks, TOC, strict mode and atomic file writing; the Export
 * dialog and worker write a .rtf file and remember the format. */
static void case_export_rtf(void) {
    /* FR-IO-004 */
    static const char *const k_doc =
        "---\n"
        "title: Ignored\n"
        "---\n"
        "\n"
        "[TOC]\n"
        "\n"
        "# Main Title\n"
        "\n"
        "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O and x^2^.\n"
        "Code `a_b$c#d~e^f\\g` and [link](https://example.com/a_b) ![alt](img/pic.png) "
        "$E=mc^2$.\n"
        "Line one\\\nLine two.[^n]\n"
        "\n"
        "Unicode \xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2.\n"
        "\n"
        "## Sub Heading\n"
        "\n"
        "> Quoted *text*\n"
        "\n"
        "> [!NOTE]\n"
        "> Note body\n"
        "\n"
        "- item one\n"
        "- item two\n"
        "\n"
        "3. third\n"
        "4. fourth\n"
        "\n"
        "```c\n"
        "int x = 1; // % & _\n"
        "```\n"
        "\n"
        "$$\n"
        "a^2 + b^2 = c^2\n"
        "$$\n"
        "\n"
        "```mermaid\n"
        "graph TD\n"
        "A --> B\n"
        "```\n"
        "\n"
        "| Left | Center | Right |\n"
        "| :--- | :---: | ---: |\n"
        "| A | B | C |\n"
        "\n"
        "---\n"
        "\n"
        "<div>raw & html</div>\n"
        "\n"
        "[^n]: Footnote body *here*\n";
    static const char *const k_strict =
        "---\ntitle: Hidden\n---\n\n# Hi\n\n==mark== and $x$\n";
    char dir[1024], docs[1100], note[1200], cfg[1100], out_rtf[1300], direct_rtf[1300];
    char dlg_rtf[1300], err[256], *out = NULL, *strict_out = NULL;
    size_t out_len = 0, strict_len = 0;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    char *disk;
    size_t disk_len = 0;

    YAMD_CHECK_INT(yamd_export_rtf(NULL, 3, 0, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_rtf("x", 1, 0, NULL, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_rtf("x", 1, 0, &out, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");

    YAMD_CHECK_INT(yamd_export_rtf(k_doc, strlen(k_doc), 0, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "{\\rtf1\\ansi\\ansicpg1252\\deff0\n"));
        YAMD_CHECK(io_has(out, "{\\fonttbl{\\f0\\fswiss Helvetica;}{\\f1\\fmodern Courier New;}}\n"));
        YAMD_CHECK(io_has(out, "{\\colortbl;\\red0\\green0\\blue0;\\red255\\green255\\blue0;"
                              "\\red128\\green128\\blue128;}\n"));
        YAMD_CHECK(io_has(out, "\\viewkind4\\uc1\\pard\\f0\\fs22\n"));
        YAMD_CHECK(io_has(out, "{\\field{\\*\\fldinst{TOC \\\\o \"1-3\"}}"));
        YAMD_CHECK(io_has(out, "Table of Contents"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs40\\b Main Title\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs32\\b Sub Heading\\par}"));
        YAMD_CHECK(io_has(out, "Text 50% & #tag \\{a\\} with {\\i em} {\\b bold} {\\strike del} "
                              "{\\highlight2 mark} H{\\sub 2}O and x{\\super 2}."));
        YAMD_CHECK(io_has(out, "{\\f1 a_b$c#d~e^f\\\\g}"));
        YAMD_CHECK(io_has(out, "{\\field{\\*\\fldinst{HYPERLINK \"https://example.com/a_b\"}}"
                              "{\\fldrslt link}}"));
        YAMD_CHECK(io_has(out, "{\\field{\\*\\fldinst{INCLUDEPICTURE \"img/pic.png\"}}"
                              "{\\fldrslt alt}}"));
        YAMD_CHECK(io_has(out, "{\\f1 E=mc^2}"));
        YAMD_CHECK(io_has(out, "Line one\\line Line two.{\\footnote Footnote body {\\i here}}"));
        YAMD_CHECK(io_has(out, "\\u20013?\\u25991? caf\\u233? \\u-26782?."));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li720 Quoted {\\i text}\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li720 {\\b Note:}\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li720 Note body\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li360\\fi-180 \\bullet\\tab item one\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li360\\fi-180 3.\\tab third\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22\\li360\\fi-180 4.\\tab fourth\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f1\\fs20 int x = 1; // % & _\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f1\\fs22 a^2 + b^2 = c^2\\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f1\\fs20 graph TD\\line A --> B\\par}"));
        YAMD_CHECK(io_has(out, "\\trowd\\cellx3000\\cellx6000\\cellx9000\n"));
        YAMD_CHECK(io_has(out, "\\pard\\intbl\\ql {\\b Left}\\cell \\pard\\intbl\\qc "
                              "{\\b Center}\\cell \\pard\\intbl\\qr {\\b Right}\\cell \\row"));
        YAMD_CHECK(io_has(out, "\\pard\\intbl\\ql A\\cell \\pard\\intbl\\qc B\\cell "
                              "\\pard\\intbl\\qr C\\cell \\row"));
        YAMD_CHECK(io_has(out, "{\\pard\\f0\\fs22 \\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\brdrb\\brdrs\\brdrw10 \\par}"));
        YAMD_CHECK(io_has(out, "{\\pard\\f1\\fs20 <div>raw & html</div>\\par}"));
        YAMD_CHECK_FALSE(io_has(out, "title: Ignored"));
        YAMD_CHECK(out_len > 300);
        YAMD_CHECK_INT(out[out_len - 2], '}');
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_export_rtf(k_strict, strlen(k_strict), 1, &strict_out, &strict_len, err,
                                   sizeof err),
                   1);
    YAMD_CHECK(strict_out != NULL);
    if (strict_out) {
        YAMD_CHECK_FALSE(io_has(strict_out, "Hidden"));
        YAMD_CHECK_FALSE(io_has(strict_out, "\\highlight2"));
        YAMD_CHECK(io_has(strict_out, "==mark== and $x$"));
        free(strict_out);
        strict_out = NULL;
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_rtf, sizeof out_rtf, "%s/out.rtf", docs);
    snprintf(direct_rtf, sizeof direct_rtf, "%s/note.rtf", docs);
    snprintf(dlg_rtf, sizeof dlg_rtf, "%s/dlg.rtf", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_rtf_file(k_doc, strlen(k_doc), 0, out_rtf, err, sizeof err), 1);
    disk = io_read_bytes(out_rtf, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(disk_len > 200);
        YAMD_CHECK(io_has(disk, "{\\rtf1\\ansi"));
        YAMD_CHECK(io_has(disk, "Main Title"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_rtf_file(k_doc, strlen(k_doc), 0, "", err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_rtf_file(k_doc, strlen(k_doc), 0, "/no_such_dir/x.rtf", err,
                                        sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "RTF"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_RTF);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export RTF", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.rtf");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export RTF", "dlg.rtf"));
    YAMD_CHECK_STR(app.message, "Exported dlg.rtf");
    disk = io_read_bytes(dlg_rtf, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "{\\rtf1\\ansi"));
        YAMD_CHECK(io_has(disk, "{\\pard\\f0\\fs40\\b Dialog Title\\par}"));
        YAMD_CHECK(io_has(disk, "Body {\\i em}."));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_RTF);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_RTF);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.rtf");
    disk = io_read_bytes(direct_rtf, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "Dialog Title"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-IO-025: MediaWiki export (FR-IO-004). The Markdown tree becomes wiki
 * markup with HTML-escaped text, headings, inline formats, links/files/math,
 * footnotes, lists, quotes/admonitions, preformatted code/mermaid/HTML,
 * tables, thematic breaks, TOC, strict mode and atomic file writing; the
 * Export dialog and worker write a .mediawiki file and remember the format. */
/* AC-M9-3 reference spot check on Wikipedia's parser: a blank line between a
 * nested list and its next sibling item terminates the outer list in
 * MediaWiki (Wikipedia renders two separate lists with a vertical gap).
 * Items end with a single newline, so only the top-level list adds one more
 * newline after its last item to separate the list block from what follows. */
static void case_export_mediawiki_list_continuity(void) {
    static const char *const k_md =
        "- First\n"
        "- Second\n"
        "  - Nested\n"
        "- Third\n"
        "\n"
        "1. One\n"
        "2. Two\n"
        "   - Sub a\n"
        "   - Sub b\n"
        "3. Three\n"
        "\n"
        "End paragraph.\n";
    static const char *const k_expected =
        "* First\n"
        "* Second\n"
        "** Nested\n"
        "* Third\n"
        "\n"
        "# One\n"
        "# Two\n"
        "#* Sub a\n"
        "#* Sub b\n"
        "# Three\n"
        "\n"
        "End paragraph.\n\n";
    char err[256];
    char *out = NULL;
    size_t out_len = 0;
    int ok = yamd_export_mediawiki(k_md, strlen(k_md), 0, &out, &out_len, err, sizeof err);
    YAMD_CHECK_INT(ok, 1);
    YAMD_CHECK(out != NULL);
    if (ok && out) {
        YAMD_CHECK_STR(out, k_expected);
        YAMD_CHECK_INT(io_count_substr(out, "** Nested\n* Third"), 1);
        YAMD_CHECK_INT(io_count_substr(out, "#* Sub b\n# Three"), 1);
        YAMD_CHECK_FALSE(io_has(out, "** Nested\n\n* Third"));
        YAMD_CHECK_FALSE(io_has(out, "#* Sub b\n\n# Three"));
    }
    free(out);
}

static void case_export_mediawiki(void) {
    static const char *const k_doc =
        "---\n"
        "title: Ignored\n"
        "---\n"
        "\n"
        "[TOC]\n"
        "\n"
        "# Main Title\n"
        "\n"
        "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O and x^2^.\n"
        "Code `a_b$c#d~e^f\\g` and [link](https://example.com/a_b) ![alt](img/pic.png) "
        "$E=mc^2$.\n"
        "Line one\\\nLine two.[^n]\n"
        "\n"
        "HTML inline <span>x</span>.\n"
        "\n"
        "## Sub Heading\n"
        "\n"
        "> Quoted *text*\n"
        "\n"
        "> [!NOTE]\n"
        "> Note body\n"
        "\n"
        "- item one\n"
        "- item two\n"
        "\n"
        "3. third\n"
        "4. fourth\n"
        "\n"
        "```c\n"
        "int x = 1; // % & _\n"
        "```\n"
        "\n"
        "$$\n"
        "a^2 + b^2 = c^2\n"
        "$$\n"
        "\n"
        "```mermaid\n"
        "graph TD\n"
        "A --> B\n"
        "```\n"
        "\n"
        "| Left | Center | Right |\n"
        "| :--- | :---: | ---: |\n"
        "| A | B | C |\n"
        "\n"
        "---\n"
        "\n"
        "<div>raw & html</div>\n"
        "\n"
        "[^n]: Footnote body *here*\n";
    static const char *const k_strict =
        "---\ntitle: Hidden\n---\n\n# Hi\n\n==mark== and $x$\n";
    char dir[1024], docs[1100], note[1200], cfg[1100], out_mw[1300], direct_mw[1300];
    char dlg_mw[1300], err[256], *out = NULL, *strict_out = NULL;
    size_t out_len = 0, strict_len = 0;
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    char *disk;
    size_t disk_len = 0;

    YAMD_CHECK_INT(yamd_export_mediawiki(NULL, 3, 0, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid markdown");
    YAMD_CHECK_INT(yamd_export_mediawiki("x", 1, 0, NULL, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");
    YAMD_CHECK_INT(yamd_export_mediawiki("x", 1, 0, &out, NULL, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid output");

    YAMD_CHECK_INT(yamd_export_mediawiki(k_doc, strlen(k_doc), 0, &out, &out_len, err,
                                         sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK_FALSE(io_has(out, "title: Ignored"));
        YAMD_CHECK(io_has(out, "__TOC__\n\n"));
        YAMD_CHECK(io_has(out, "= Main Title =\n\n"));
        YAMD_CHECK(io_has(out, "== Sub Heading ==\n\n"));
        YAMD_CHECK(io_has(out, "Text 50% &amp; #tag {a} with ''em'' '''bold''' <s>del</s> "
                              "<mark>mark</mark> H<sub>2</sub>O and x<sup>2</sup>."));
        YAMD_CHECK(io_has(out, "Code <code>a_b$c#d~e^f\\g</code>"));
        YAMD_CHECK(io_has(out, "[https://example.com/a_b link]"));
        YAMD_CHECK(io_has(out, "[[File:img/pic.png|alt]]"));
        YAMD_CHECK(io_has(out, "<math>E=mc^2</math>"));
        YAMD_CHECK(io_has(out, "Line one<br />\nLine two.<ref>Footnote body ''here''</ref>"));
        YAMD_CHECK(io_has(out, "HTML inline &lt;span&gt;x&lt;/span&gt;."));
        YAMD_CHECK(io_has(out, "<blockquote>\nQuoted ''text''\n\n</blockquote>"));
        YAMD_CHECK(io_has(out, "<blockquote>\n'''Note:'''\nNote body\n\n</blockquote>"));
        YAMD_CHECK(io_has(out, "* item one\n* item two\n\n"));
        YAMD_CHECK(io_has(out, "<ol start=\"3\">\n<li>third</li>\n<li>fourth</li>\n</ol>\n\n"));
        YAMD_CHECK(io_has(out, "<pre class=\"language-c\">int x = 1; // % &amp; _"));
        YAMD_CHECK(io_has(out, "<math display=\"block\">a^2 + b^2 = c^2"));
        YAMD_CHECK(io_has(out, "</math>\n\n"));
        YAMD_CHECK(io_has(out, "<pre class=\"mermaid\">graph TD\nA --&gt; B"));
        YAMD_CHECK(io_has(out, "{| class=\"wikitable\"\n|-\n"));
        YAMD_CHECK(io_has(out, "! align=\"left\" | Left\n! align=\"center\" | Center\n"
                              "! align=\"right\" | Right\n"));
        YAMD_CHECK(io_has(out, "| align=\"left\" | A\n| align=\"center\" | B\n"
                              "| align=\"right\" | C\n|}\n\n"));
        YAMD_CHECK(io_has(out, "----\n\n"));
        YAMD_CHECK(io_has(out, "<pre>&lt;div&gt;raw &amp; html&lt;/div&gt;"));
        YAMD_CHECK_INT(io_count_substr(out, "Footnote body"), 1);
        YAMD_CHECK_INT(io_count_substr(out, "<ref>"), 1);
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_export_mediawiki(k_strict, strlen(k_strict), 1, &strict_out, &strict_len,
                                         err, sizeof err),
                   1);
    YAMD_CHECK(strict_out != NULL);
    if (strict_out) {
        YAMD_CHECK_FALSE(io_has(strict_out, "Hidden"));
        YAMD_CHECK_FALSE(io_has(strict_out, "<mark>"));
        YAMD_CHECK_FALSE(io_has(strict_out, "<math>"));
        YAMD_CHECK(io_has(strict_out, "==mark== and $x$"));
        free(strict_out);
        strict_out = NULL;
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(docs, sizeof docs, "%s/docs", dir);
    snprintf(note, sizeof note, "%s/note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(out_mw, sizeof out_mw, "%s/out.mediawiki", docs);
    snprintf(direct_mw, sizeof direct_mw, "%s/note.mediawiki", docs);
    snprintf(dlg_mw, sizeof dlg_mw, "%s/dlg.mediawiki", docs);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    {
        static const char k_note[] = "# Dialog Title\n\nBody *em*.\n";
        YAMD_CHECK_INT(io_write_bytes(note, k_note, strlen(k_note)), 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(yamd_export_mediawiki_file(k_doc, strlen(k_doc), 0, out_mw, err, sizeof err),
                   1);
    disk = io_read_bytes(out_mw, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(disk_len > 200);
        YAMD_CHECK(io_has(disk, "= Main Title ="));
        YAMD_CHECK(io_has(disk, "[[File:img/pic.png|alt]]"));
        free(disk);
    }
    YAMD_CHECK_INT(yamd_export_mediawiki_file(k_doc, strlen(k_doc), 0, "", err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid path");
    YAMD_CHECK_INT(yamd_export_mediawiki_file(k_doc, strlen(k_doc), 0, "/no_such_dir/x.mediawiki",
                                              err, sizeof err),
                   0);
    YAMD_CHECK(err[0] != '\0');

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "MediaWiki"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_MEDIAWIKI);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK(io_picker_rect(ui, "export-picker", "Export MediaWiki", "name", 0).w > 0.0f);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.mediawiki");
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export MediaWiki", "dlg.mediawiki"));
    YAMD_CHECK_STR(app.message, "Exported dlg.mediawiki");
    disk = io_read_bytes(dlg_mw, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "= Dialog Title ="));
        YAMD_CHECK(io_has(disk, "Body ''em''."));
        free(disk);
    }
    YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_MEDIAWIKI);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_opts.format, YAMD_EXPORT_MEDIAWIKI);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Exported note.mediawiki");
    disk = io_read_bytes(direct_mw, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(io_has(disk, "Dialog Title"));
        free(disk);
    }
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}


/* TC-IO-029: HTML import (FR-IO-006). The HTML converter produces Markdown
 * for headings, paragraphs, inline formatting, links/images, lists, nested
 * lists, ordered start, blockquotes, pre/code language, aligned tables, rules
 * and decoded entities; skips script/style/head/comments and neutralises
 * unsafe URLs. It backs both direct HTML opening and ePub chapters. */
static void case_import_html(void) {
    static const char k_html[] =
        "<!DOCTYPE html><html><head><title>T</title><style>body{}</style></head><body>\n"
        "<h1>Title &amp; More</h1>\n"
        "<p>Hello <strong>bold</strong> and <em>em</em>, <del>gone</del>, <mark>hi</mark>, "
        "H<sub>2</sub>O, x<sup>2</sup>, <code>a`b</code>, "
        "<a href=\"https://example.com/a?x=1&amp;y=2\">link</a>, "
        "<a href=\"javascript:evil()\">bad</a>, <img src=\"img/pic.png\" alt=\"alt\">.</p>\n"
        "<p>Line<br>break</p>\n"
        "<blockquote><p>Quote <b>one</b></p></blockquote>\n"
        "<ul><li>one<ul><li>nested</li></ul></li><li>two</li></ul>\n"
        "<ol start=\"3\"><li>third</li><li>fourth</li></ol>\n"
        "<pre><code class=\"language-c\">int x = 1; // &lt;ok&gt;\n</code></pre>\n"
        "<table><thead><tr><th>Left</th><th style=\"text-align:center\">Center</th>"
        "<th style=\"text-align:right\">Right</th></tr></thead><tbody>"
        "<tr><td>A</td><td>B</td><td>C</td></tr></tbody></table>\n"
        "<hr>\n<div>raw <b>x</b></div>\n<script>alert(\"no\")</script>\n"
        "<!-- comment -->\n</body></html>\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_format_for_path("dir/A.HTML"), YAMD_IMPORT_HTML);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.htm"), YAMD_IMPORT_HTML);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.XHTML"), YAMD_IMPORT_HTML);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.DOCX"), YAMD_IMPORT_DOCX);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.TeX"), YAMD_IMPORT_LATEX);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.LaTeX"), YAMD_IMPORT_LATEX);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.OPML"), YAMD_IMPORT_OPML);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.EPUB"), YAMD_IMPORT_EPUB);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.RST"), YAMD_IMPORT_RST);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.rest"), YAMD_IMPORT_RST);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.ORG"), YAMD_IMPORT_ORG);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.MediaWiki"), YAMD_IMPORT_MEDIAWIKI);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.WIKI"), YAMD_IMPORT_MEDIAWIKI);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.DokuWiki"), YAMD_IMPORT_DOKUWIKI);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.doku"), YAMD_IMPORT_DOKUWIKI);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.TEXTILE"), YAMD_IMPORT_TEXTILE);
    YAMD_CHECK_INT(yamd_import_format_for_path("x.md"), YAMD_IMPORT_NONE);
    YAMD_CHECK_INT(yamd_import_format_for_path("noext"), YAMD_IMPORT_NONE);
    YAMD_CHECK_INT(yamd_import_format_for_path("/a/.html"), YAMD_IMPORT_NONE);
    YAMD_CHECK_INT(yamd_import_format_for_path(NULL), YAMD_IMPORT_NONE);
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_HTML), "html");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_EPUB), "ePub");
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_RST), "rst");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_RST), "reStructuredText");
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_ORG), "org");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_ORG), "Org");
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_MEDIAWIKI), "mediawiki");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_MEDIAWIKI), "MediaWiki");
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_DOKUWIKI), "dokuwiki");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_DOKUWIKI), "DokuWiki");
    YAMD_CHECK_STR(yamd_import_format_name(YAMD_IMPORT_TEXTILE), "textile");
    YAMD_CHECK_STR(yamd_import_format_label(YAMD_IMPORT_TEXTILE), "Textile");
    YAMD_CHECK(yamd_import_format_name(YAMD_IMPORT_NONE) == NULL);

    YAMD_CHECK_INT(yamd_import_markdown(NULL, 3, YAMD_IMPORT_HTML, &out, &out_len, err,
                                        sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid input");
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"x", 1, YAMD_IMPORT_HTML, NULL,
                                        &out_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid input");
    out = NULL;
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"x", 1, YAMD_IMPORT_HTML, &out,
                                        NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid input");
    out = NULL;
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"x", 1, YAMD_IMPORT_NONE, &out,
                                        &out_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "unsupported import format");
    YAMD_CHECK(out == NULL);

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_html, strlen(k_html),
                                        YAMD_IMPORT_HTML, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK_STR(err, "");
        YAMD_CHECK(strncmp(out, "# Title & More\n\n", 16) == 0);
        YAMD_CHECK(io_has(out, "Hello **bold** and *em*, ~~gone~~, ==hi==, H~2~O, x^2^, "
                              "``a`b``, [link](https://example.com/a?x=1&y=2), bad, "
                              "![alt](img/pic.png)."));
        YAMD_CHECK(io_has(out, "Line  \nbreak"));
        YAMD_CHECK(io_has(out, "\n> Quote **one**\n"));
        YAMD_CHECK(io_has(out, "- one\n  - nested\n- two"));
        YAMD_CHECK(io_has(out, "3. third\n4. fourth"));
        YAMD_CHECK(io_has(out, "```c\nint x = 1; // <ok>\n```"));
        YAMD_CHECK(io_has(out, "| Left | Center | Right |\n| --- | :---: | ---: |\n"
                              "| A | B | C |"));
        YAMD_CHECK(io_has(out, "---\n\nraw **x**"));
        YAMD_CHECK_FALSE(io_has(out, "alert"));
        YAMD_CHECK_FALSE(io_has(out, "script"));
        YAMD_CHECK_FALSE(io_has(out, "body{}"));
        YAMD_CHECK_FALSE(io_has(out, "javascript:"));
        YAMD_CHECK_FALSE(io_has(out, "comment"));
        YAMD_CHECK_INT((int)out_len, (int)strlen(out));
        free(out);
        out = NULL;
    }
    {
        static const char k_ent[] = "<p>&quot;A&quot; &#66; caf&eacute;</p>";
        YAMD_CHECK_INT(yamd_import_html_to_markdown(k_ent, strlen(k_ent), &out, &out_len, err,
                                                   sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
        if (out) {
            YAMD_CHECK_STR(out, "\"A\" B caf&eacute;\n");
            free(out);
            out = NULL;
        }
    }
    YAMD_CHECK_INT(yamd_import_html_to_markdown("", 0, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && out_len == 0);
    if (out) {
        YAMD_CHECK_STR(out, "");
        free(out);
    }
}

/* TC-IO-030: LaTeX import (FR-IO-006). Converts a standalone document body:
 * headings, escapes, inline formatting, links/images/math, hard breaks,
 * footnotes, quote/itemize/enumerate (with start counter), verbatim, display
 * math, aligned tabular and rule; preamble/comments are skipped. */
static void case_import_latex(void) {
    /* FR-IO-006 */
    static const char k_tex[] =
        "\\documentclass{article}\n\\title{Ignored}\n\\begin{document}\n\\tableofcontents\n"
        "\\section{Main Title}\n\n"
        "Text 50\\% \\& \\#tag with \\textbf{bold} \\emph{em} \\sout{del} \\hl{mark} "
        "H\\textsubscript{2}O x\\textsuperscript{2} and "
        "\\texttt{a\\_b\\$c\\#d\\textbackslash{}g} and "
        "\\href{https://example.com/a\\_b}{link} and "
        "\\includegraphics[width=\\linewidth]{img/pic.png} $E=mc^2$. "
        "Line one\\\\Line two.\\footnote{Foot body \\emph{here}}\n\n"
        "\\subsection{Sub Heading}\n\n"
        "\\begin{quote}\nQuoted \\emph{text}\n\\end{quote}\n\n"
        "\\begin{itemize}\n\\item item one\n\\item item two\n\\end{itemize}\n\n"
        "\\begin{enumerate}\n\\setcounter{enumi}{2}\n\\item third\n\\item fourth\n\\end{enumerate}\n\n"
        "\\begin{verbatim}\nint x = 1; // % & _\n\\end{verbatim}\n\n"
        "\\[\na^2 + b^2 = c^2\n\\]\n\n"
        "\\begin{tabular}{lcr}\n\\hline\n\\textbf{Left} & \\textbf{Center} & \\textbf{Right} \\\\\n"
        "\\hline\nA & B & C \\\\\n\\end{tabular}\n\n"
        "\\noindent\\rule{\\linewidth}{0.4pt}\n\n% comment removed\n\\end{document}\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_tex, strlen(k_tex),
                                        YAMD_IMPORT_LATEX, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "[TOC]\n\n# Main Title\n\n"));
        YAMD_CHECK(io_has(out, "Text 50% & #tag with **bold** *em* ~~del~~ ==mark== H~2~O "
                              "x^2^ and `a_b$c#d\\g` and [link](https://example.com/a_b) and "
                              "![](img/pic.png) $E=mc^2$. Line one  \nLine two.[^1]"));
        YAMD_CHECK(io_has(out, "## Sub Heading\n\n"));
        YAMD_CHECK(io_has(out, "\n> Quoted *text*\n"));
        YAMD_CHECK(io_has(out, "- item one\n- item two"));
        YAMD_CHECK(io_has(out, "3. third\n4. fourth"));
        YAMD_CHECK(io_has(out, "```\nint x = 1; // % & _\n```"));
        YAMD_CHECK(io_has(out, "$$\na^2 + b^2 = c^2\n$$"));
        YAMD_CHECK(io_has(out, "| **Left** | **Center** | **Right** |\n"
                              "| :--- | :---: | ---: |\n| A | B | C |"));
        YAMD_CHECK(io_has(out, "---\n\n[^1]: Foot body *here*"));
        YAMD_CHECK_FALSE(io_has(out, "Ignored"));
        YAMD_CHECK_FALSE(io_has(out, "comment removed"));
        YAMD_CHECK_FALSE(io_has(out, "nquote"));
        YAMD_CHECK_FALSE(io_has(out, "\\begin{"));
        free(out);
        out = NULL;
    }
    {
        static const char k_eq[] =
            "\\begin{document}\\begin{equation}\nE = mc^2\n\\end{equation}"
            "\\begin{lstlisting}[language=C]\nint y = 2;\n\\end{lstlisting}\\end{document}";
        YAMD_CHECK_INT(yamd_import_latex_to_markdown(k_eq, strlen(k_eq), &out, &out_len, err,
                                                     sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
        if (out) {
            YAMD_CHECK(io_has(out, "$$\nE = mc^2\n$$"));
            YAMD_CHECK(io_has(out, "```C\nint y = 2;\n```"));
            free(out);
            out = NULL;
        }
    }
    YAMD_CHECK_INT(yamd_import_latex_to_markdown("x", 1, NULL, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid input");
}

/* TC-IO-031: OPML import (FR-IO-006). Head title becomes an H1, nested
 * outlines become nested bullet items, htmlUrl/xmlUrl become links plus a
 * feed link, _note becomes indented continuation lines, entities decode and
 * unsafe URLs fall back to text. */
static void case_import_opml(void) {
    static const char k_opml[] =
        "<?xml version=\"1.0\"?>\n<opml version=\"2.0\"><head><title>My Feeds &amp; Notes</title>"
        "</head><body>\n<outline text=\"Tech\">\n"
        "  <outline text=\"News\" htmlUrl=\"https://example.com/news\" "
        "xmlUrl=\"https://example.com/rss.xml\"/>\n"
        "  <outline text=\"Local\" _note=\"Line 1&#10;Line 2\"/>\n"
        "  <outline text=\"Bad\" htmlUrl=\"javascript:alert(1)\"/>\n"
        "</outline>\n<outline text=\"Science &amp; Math\"/>\n</body></opml>\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_opml, strlen(k_opml),
                                        YAMD_IMPORT_OPML, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK_STR(out,
                       "# My Feeds &amp; Notes\n\n"
                       "- Tech\n"
                       "  - [News](https://example.com/news) ([feed](https://example.com/rss.xml))\n"
                       "  - Local\n"
                       "    Line 1\n"
                       "    Line 2\n"
                       "  - Bad\n"
                       "- Science &amp; Math\n");
        YAMD_CHECK_FALSE(io_has(out, "javascript:"));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_opml_to_markdown("<foo/>", 6, &out, &out_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid opml");
    {
        static const char k_empty[] = "<opml><body></body></opml>";
        YAMD_CHECK_INT(yamd_import_opml_to_markdown(k_empty, strlen(k_empty), &out, &out_len,
                                                    err, sizeof err),
                       0);
    }
    YAMD_CHECK_STR(err, "invalid opml");
}

/* TC-IO-032: DOCX import (FR-IO-006). The importer reads stored and deflated
 * OOXML packages: paragraphs/headings, inline styles, hyperlink relationships,
 * INCLUDEPICTURE fields, footnotes, numbering starts, tables, code/math/diagram
 * and TOC fields; invalid archives are refused. */
static void case_import_docx(void) {
    /* FR-IO-006 */
    unsigned char *docx = NULL;
    size_t docx_len = 0;
    char err[128], *out = NULL;
    size_t out_len = 0;
    static const unsigned char k_docx_deflated[] = {
        0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0xbb, 0x72,
        0x93, 0x5d, 0x6a, 0xbb, 0x43, 0x05, 0xa0, 0x00, 0x00, 0x00, 0xd7, 0x00,
        0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x77, 0x6f, 0x72, 0x64, 0x2f, 0x64,
        0x6f, 0x63, 0x75, 0x6d, 0x65, 0x6e, 0x74, 0x2e, 0x78, 0x6d, 0x6c, 0x45,
        0x8e, 0x49, 0x0e, 0xc2, 0x30, 0x0c, 0x45, 0xaf, 0x12, 0x79, 0x4f, 0x53,
        0x58, 0x20, 0x54, 0x75, 0xd8, 0x21, 0x0e, 0x00, 0x07, 0x08, 0x89, 0x3b,
        0x48, 0x89, 0x1d, 0x25, 0x81, 0xd2, 0xdb, 0x93, 0x94, 0x05, 0x9b, 0xf7,
        0x65, 0x5b, 0xff, 0xc9, 0xed, 0xf0, 0x71, 0x56, 0xbc, 0x31, 0xc4, 0x85,
        0xa9, 0x83, 0x63, 0x55, 0x83, 0x40, 0xd2, 0x6c, 0x16, 0x9a, 0x3a, 0x78,
        0xdc, 0xaf, 0x87, 0x0b, 0x88, 0x98, 0x14, 0x19, 0x65, 0x99, 0xb0, 0x83,
        0x0d, 0x23, 0x0c, 0x7d, 0xbb, 0x36, 0x86, 0xf5, 0xcb, 0x21, 0x25, 0x91,
        0x05, 0x14, 0x9b, 0xb5, 0x83, 0x39, 0x25, 0xdf, 0x48, 0x19, 0xf5, 0x8c,
        0x4e, 0xc5, 0x8a, 0x3d, 0x52, 0xbe, 0x8d, 0x1c, 0x9c, 0x4a, 0x79, 0x0c,
        0x93, 0x5c, 0x39, 0x18, 0x1f, 0x58, 0x63, 0x8c, 0xd9, 0xef, 0xac, 0x3c,
        0xd5, 0xf5, 0x59, 0x3a, 0xb5, 0x10, 0x14, 0xe5, 0x93, 0xcd, 0x56, 0xd2,
        0x17, 0x84, 0x82, 0xd4, 0xdf, 0xd0, 0x5a, 0x16, 0x06, 0x47, 0xab, 0x12,
        0x9a, 0x56, 0x96, 0x5d, 0x61, 0xd8, 0xe9, 0x77, 0xfe, 0x7a, 0xf2, 0xff,
        0x53, 0xff, 0x05, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00,
        0x00, 0x08, 0x00, 0xbb, 0x72, 0x93, 0x5d, 0x6a, 0xbb, 0x43, 0x05, 0xa0,
        0x00, 0x00, 0x00, 0xd7, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00,
        0x00, 0x77, 0x6f, 0x72, 0x64, 0x2f, 0x64, 0x6f, 0x63, 0x75, 0x6d, 0x65,
        0x6e, 0x74, 0x2e, 0x78, 0x6d, 0x6c, 0x50, 0x4b, 0x05, 0x06, 0x00, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x3f, 0x00, 0x00, 0x00, 0xcf, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };

    YAMD_CHECK_INT(yamd_export_docx(k_pkg_doc, strlen(k_pkg_doc), 0, &docx, &docx_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK(docx != NULL);
    if (docx) {
        YAMD_CHECK_INT(yamd_import_markdown(docx, docx_len, YAMD_IMPORT_DOCX, &out, &out_len,
                                            err, sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
    }
    free(docx);
    if (out) {
        YAMD_CHECK(io_has(out, "[TOC]\n\n# Main Title\n\n"));
        YAMD_CHECK(io_has(out, "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O "
                              "and x^2^. Code `a_b$c#d~e^f\\g` and "
                              "[link](https://example.com/a_b) ![alt](img/pic.png) $E=mc^2$. "
                              "Line one  \nLine two.[^1]"));
        YAMD_CHECK(io_has(out, "Unicode \xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2."));
        YAMD_CHECK(io_has(out, "## Sub Heading\n\n"));
        YAMD_CHECK(io_has(out, "\n> Quoted *text*\n"));
        YAMD_CHECK(io_has(out, "> **Note:**"));
        YAMD_CHECK(io_has(out, "> Note body"));
        YAMD_CHECK(io_has(out, "- item one\n- item two\n\n3. third\n4. fourth"));
        YAMD_CHECK(io_has(out, "- [x] done\n- [ ] todo"));
        YAMD_CHECK(io_has(out, "```\nint x = 1; // % & _\n  indented  here\n```"));
        YAMD_CHECK(io_has(out, "$$\na^2 + b^2 = c^2\n$$"));
        YAMD_CHECK(io_has(out, "```\ngraph TD\nA --> B\n```"));
        YAMD_CHECK(io_has(out, "| **Left** | **Center** | **Right** |\n"
                              "| :--- | :---: | ---: |\n| A | B | C |"));
        YAMD_CHECK(io_has(out, "```\n<div>raw & html</div>\n```"));
        YAMD_CHECK(io_has(out, "Unsafe click and [Image: pic]."));
        YAMD_CHECK(io_has(out, "# Second Chapter\n\nSecond body with **bold**."));
        YAMD_CHECK(io_has(out, "[^1]: Footnote body *here*"));
        YAMD_CHECK_FALSE(io_has(out, "javascript:"));
        YAMD_CHECK_FALSE(io_has(out, "vbscript:"));
        YAMD_CHECK_INT((int)out_len, (int)strlen(out));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown(k_docx_deflated, sizeof k_docx_deflated,
                                        YAMD_IMPORT_DOCX, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK_STR(out, "Hello deflated\n");
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_docx_to_markdown((const unsigned char *)"bad", 3, &out,
                                                &out_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid docx");
    {
        yamd_zip *zip = yamd_zip_create();
        unsigned char *bytes = NULL;
        size_t bytes_len = 0;
        YAMD_CHECK(zip != NULL);
        YAMD_CHECK_INT(yamd_zip_add(zip, "other.txt", "x", 1), 1);
        YAMD_CHECK_INT(yamd_zip_finish(zip, &bytes, &bytes_len), 1);
        YAMD_CHECK_INT(yamd_import_docx_to_markdown(bytes, bytes_len, &out, &out_len, err,
                                                    sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid docx");
        free(bytes);
        yamd_zip_free(zip);
    }
}

/* TC-IO-033: ePub import (FR-IO-006). Reads the container/OPF manifest and
 * spine, resolves relative chapter paths, converts each XHTML chapter to
 * Markdown and joins them; supports custom OPF paths and rejects non-ePubs. */
static void case_import_epub(void) {
    /* FR-IO-006 */
    unsigned char *epub = NULL;
    size_t epub_len = 0;
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_export_epub(k_pkg_doc, strlen(k_pkg_doc), 0, &epub, &epub_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK(epub != NULL);
    if (epub) {
        YAMD_CHECK_INT(yamd_import_markdown(epub, epub_len, YAMD_IMPORT_EPUB, &out, &out_len,
                                            err, sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
    }
    free(epub);
    if (out) {
        YAMD_CHECK(io_has(out, "# Main Title\n\n"));
        YAMD_CHECK(io_has(out, "Text 50% & #tag {a} with *em* **bold** ~~del~~ ==mark== H~2~O "
                              "and x^2^. Code `a_b$c#d~e^f\\g` and "
                              "[link](https://example.com/a_b) ![alt](img/pic.png) $E=mc^2$. "
                              "Line one  \nLine two.^[[1]](#fn1)^"));
        YAMD_CHECK(io_has(out, "Unicode \xe4\xb8\xad\xe6\x96\x87 caf\xc3\xa9 \xe9\x9d\xa2."));
        YAMD_CHECK(io_has(out, "## Sub Heading\n\n"));
        YAMD_CHECK(io_has(out, "\n> Quoted *text*\n"));
        YAMD_CHECK(io_has(out, "**Note:**\n\nNote body"));
        YAMD_CHECK(io_has(out, "- item one\n- item two\n\n3. third\n4. fourth"));
        YAMD_CHECK(io_has(out, "- [x] done\n- [ ] todo"));
        YAMD_CHECK(io_has(out, "```c\nint x = 1; // % & _\n  indented  here\n```"));
        YAMD_CHECK(io_has(out, "$$\na^2 + b^2 = c^2\n$$"));
        YAMD_CHECK(io_has(out, "```mermaid\ngraph TD\nA --> B\n```"));
        YAMD_CHECK(io_has(out, "| Left | Center | Right |\n| --- | :---: | ---: |\n"
                              "| A | B | C |"));
        YAMD_CHECK(io_has(out, "```html\n<div>raw & html</div>\n```"));
        YAMD_CHECK(io_has(out, "Unsafe click and [Image: pic]."));
        YAMD_CHECK(io_has(out, "[[1]](#fnref1) Footnote body *here*"));
        YAMD_CHECK(io_has(out, "# Second Chapter\n\nSecond body with **bold**."));
        YAMD_CHECK_FALSE(io_has(out, "javascript:"));
        YAMD_CHECK_FALSE(io_has(out, "vbscript:"));
        YAMD_CHECK_INT(io_count_substr(out, "# Main Title"), 1);
        YAMD_CHECK_FALSE(io_has(out, "Table of Contents"));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_epub_to_markdown((const unsigned char *)"bad", 3, &out,
                                                &out_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid epub");
    {
        yamd_zip *zip = yamd_zip_create();
        unsigned char *bytes = NULL;
        size_t bytes_len = 0;
        static const char k_container[] =
            "<?xml version=\"1.0\"?><container version=\"1.0\" "
            "xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles>"
            "<rootfile full-path=\"OPS/book.opf\" "
            "media-type=\"application/oebps-package+xml\"/></rootfiles></container>";
        static const char k_opf[] =
            "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" "
            "version=\"3.0\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
            "<dc:title>Book</dc:title></metadata><manifest>"
            "<item id=\"c1\" href=\"text/ch1.xhtml\" media-type=\"application/xhtml+xml\"/>"
            "</manifest><spine><itemref idref=\"c1\"/></spine></package>";
        static const char k_chapter[] =
            "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\">"
            "<head><title>Chapter</title></head><body><h1>Hi</h1><p>Text</p>"
            "</body></html>";
        YAMD_CHECK(zip != NULL);
        YAMD_CHECK_INT(yamd_zip_add(zip, "META-INF/container.xml", k_container,
                                    sizeof k_container - 1),
                       1);
        YAMD_CHECK_INT(yamd_zip_add(zip, "OPS/book.opf", k_opf, sizeof k_opf - 1), 1);
        YAMD_CHECK_INT(yamd_zip_add(zip, "OPS/text/ch1.xhtml", k_chapter,
                                    sizeof k_chapter - 1),
                       1);
        YAMD_CHECK_INT(yamd_zip_finish(zip, &bytes, &bytes_len), 1);
        YAMD_CHECK_INT(yamd_import_epub_to_markdown(bytes, bytes_len, &out, &out_len, err,
                                                    sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
        if (out) {
            YAMD_CHECK_STR(out, "# Hi\n\nText\n");
            free(out);
            out = NULL;
        }
        free(bytes);
        yamd_zip_free(zip);
    }
    {
        yamd_zip *zip = yamd_zip_create();
        unsigned char *bytes = NULL;
        size_t bytes_len = 0;
        YAMD_CHECK(zip != NULL);
        YAMD_CHECK_INT(yamd_zip_add(zip, "x.txt", "x", 1), 1);
        YAMD_CHECK_INT(yamd_zip_finish(zip, &bytes, &bytes_len), 1);
        YAMD_CHECK_INT(yamd_import_epub_to_markdown(bytes, bytes_len, &out, &out_len, err,
                                                    sizeof err),
                       0);
        YAMD_CHECK_STR(err, "invalid epub");
        free(bytes);
        yamd_zip_free(zip);
    }
}

/* TC-IO-034: ZIP reader/DEFLATE and file/app import integration (FR-IO-006).
 * Decodes fixed and dynamic DEFLATE blocks, checks CRC/extraction, dispatches
 * every extension through `yamd_import_file`, opens HTML directly through
 * `yamd_app_start` and `yamd_app_open` into untitled modified documents, and
 * refuses corrupt import files without opening a tab. */
static void case_import_files_app(void) {
    /* FR-IO-006 */
    static const unsigned char k_deflate_raw[] = {
        0xf3, 0x48, 0xcd, 0xc9, 0xc9, 0xd7, 0x51, 0x48, 0x49, 0x4d, 0xcb, 0x49,
        0x2c, 0x49, 0x55, 0x54, 0xf0, 0x40, 0xe5, 0x73, 0x01, 0x00,
    };
    static const unsigned char k_deflate_dyn[] = {
        0x85, 0x55, 0xd9, 0x72, 0xc3, 0x20, 0x0c, 0x7c, 0xef, 0x57, 0xf8, 0xd7,
        0xa0, 0xa6, 0x89, 0xa7, 0x10, 0x7b, 0x52, 0x77, 0x9a, 0xe1, 0xeb, 0x1b,
        0xa3, 0x83, 0x95, 0x4c, 0x26, 0x2f, 0x01, 0xa3, 0x6b, 0xb5, 0x3a, 0x52,
        0xd3, 0x1e, 0xa6, 0x4b, 0x28, 0x25, 0x4c, 0xfb, 0xf5, 0xb8, 0x2f, 0x65,
        0x5b, 0xef, 0xfb, 0x14, 0xf2, 0x76, 0x0d, 0x53, 0x3c, 0x5e, 0xe6, 0xf4,
        0x95, 0xc3, 0x9e, 0xa6, 0x12, 0xee, 0xdf, 0xf3, 0xfa, 0x77, 0xa3, 0xd7,
        0xda, 0x44, 0xeb, 0xe7, 0x6f, 0x49, 0x37, 0x51, 0x57, 0x8d, 0x39, 0xe5,
        0xa7, 0x14, 0x7c, 0x90, 0x6f, 0xfa, 0x65, 0xa7, 0x59, 0xae, 0x6a, 0x45,
        0x62, 0xb2, 0x92, 0xa0, 0x1a, 0x01, 0xac, 0x18, 0x22, 0x1f, 0x0e, 0x83,
        0x7e, 0xea, 0xc5, 0xba, 0xed, 0xc0, 0x00, 0x2d, 0xc5, 0x22, 0x1a, 0xd2,
        0xf6, 0xb3, 0xe4, 0x55, 0xd0, 0xd0, 0x9b, 0x4d, 0x5d, 0x3d, 0x8b, 0xea,
        0xc9, 0x13, 0x43, 0x23, 0x63, 0x6b, 0xa3, 0x17, 0x81, 0xdf, 0x10, 0xd5,
        0x74, 0x62, 0x23, 0x3d, 0x9a, 0x3c, 0x0e, 0x78, 0xee, 0xce, 0x9a, 0x71,
        0x0e, 0x25, 0xce, 0x4a, 0x8b, 0xa3, 0xb3, 0x2e, 0x1b, 0x79, 0x67, 0x2d,
        0xb5, 0xe5, 0xef, 0x26, 0x93, 0x44, 0x18, 0xcc, 0xd3, 0x84, 0xb9, 0x20,
        0x0c, 0xc7, 0x03, 0x14, 0xec, 0x75, 0xfe, 0xc6, 0x27, 0xd9, 0xf2, 0x93,
        0x46, 0x30, 0xf5, 0x1c, 0xd5, 0x9f, 0x22, 0x2b, 0x6c, 0xfa, 0x64, 0x2f,
        0x58, 0x4a, 0x4e, 0x37, 0x4a, 0x92, 0xbd, 0x08, 0x12, 0x82, 0x60, 0x53,
        0x45, 0xaa, 0xf6, 0xac, 0xe4, 0x64, 0x32, 0xf1, 0xe4, 0x1c, 0xa6, 0xfc,
        0x66, 0x66, 0x20, 0x22, 0x5b, 0x92, 0xda, 0x03, 0xdb, 0x31, 0x76, 0x84,
        0x2c, 0x90, 0x83, 0xad, 0x7c, 0xdb, 0x6a, 0x1f, 0x50, 0x04, 0xc7, 0x17,
        0x1b, 0x9b, 0xd9, 0xac, 0x3d, 0x04, 0x12, 0x4e, 0x4c, 0x59, 0x82, 0x59,
        0x8e, 0xcd, 0x7f, 0xa4, 0x26, 0xde, 0x4d, 0x95, 0x49, 0x8c, 0x93, 0xea,
        0x30, 0xc5, 0x17, 0xf5, 0xe8, 0x2d, 0x6b, 0xdc, 0x8a, 0xb5, 0xf5, 0x75,
        0x52, 0x36, 0x19, 0x56, 0x48, 0x53, 0xec, 0xb2, 0x46, 0x05, 0x00, 0x12,
        0x02, 0xf6, 0x01, 0xce, 0xb6, 0xd4, 0xd3, 0x6f, 0x11, 0x3b, 0xe2, 0x72,
        0x92, 0x0d, 0x6e, 0x41, 0x45, 0x59, 0xc7, 0xc3, 0x0b, 0x84, 0x2b, 0x7b,
        0x2e, 0x3f, 0x5f, 0x60, 0x3e, 0x58, 0x7d, 0x08, 0x13, 0x1b, 0x56, 0x6a,
        0x8d, 0x9d, 0x8d, 0xb5, 0x39, 0x6d, 0x54, 0xbb, 0x05, 0xce, 0x4b, 0x0f,
        0x16, 0x28, 0xab, 0x02, 0xa9, 0xa3, 0x6d, 0x0e, 0x9d, 0xec, 0xf8, 0x7b,
        0xff, 0x4f, 0x60, 0x86, 0x86, 0x82, 0xba, 0x7d, 0x4c, 0x9e, 0x84, 0x14,
        0x2e, 0x84, 0x75, 0x85, 0x6b, 0x2b, 0xc2, 0x3f, 0x87, 0x69, 0xca, 0xe1,
        0x21, 0xfe, 0xa0, 0x61, 0xa2, 0x9f, 0x7d, 0x37, 0x96, 0xae, 0x14, 0x2c,
        0x75, 0xf9, 0x22, 0x9f, 0xb6, 0x45, 0x9a, 0xe2, 0xc7, 0x3f,
    };
    unsigned char *raw = NULL, *docx = NULL, *epub = NULL, *bad = NULL;
    size_t raw_len = 0, docx_len = 0, epub_len = 0, bad_len = 0;
    char err[128], *out = NULL;
    size_t out_len = 0;
    char dir[1024], page[1200], page2[1200], tex[1200], opml[1200], docxf[1200];
    char epubf[1200], badf[1200], txtf[1200], missing[1200];
    char rstf[1200], orgf[1200], mwf[1200], dkf[1200], txf[1200];
    yamd_app app;
    yamd_ui *ui;
    FILE *dbg;

    YAMD_CHECK_INT(yamd_inflate_raw(k_deflate_raw, sizeof k_deflate_raw, &raw, &raw_len), 1);
    YAMD_CHECK(raw != NULL && raw_len == 32);
    if (raw) {
        YAMD_CHECK(memcmp(raw, "Hello, deflate! Hello, deflate!\n", 32) == 0);
        free(raw);
    }
    raw = NULL;
    YAMD_CHECK_INT(yamd_inflate_raw(k_deflate_dyn, sizeof k_deflate_dyn, &raw, &raw_len), 1);
    YAMD_CHECK(raw != NULL && raw_len == 1870);
    if (raw) {
        unsigned long long h = 0xcbf29ce484222325ull;
        size_t i;
        for (i = 0; i < raw_len; i++) {
            h ^= raw[i];
            h *= 0x100000001b3ull;
        }
        YAMD_CHECK(h == 0x9239dfccb0535991ull);
        YAMD_CHECK(memcmp(raw, "zeta gamma theta import alpha", 28) == 0);
        free(raw);
    }
    raw = NULL;
    YAMD_CHECK_INT(yamd_inflate_raw(k_deflate_raw, sizeof k_deflate_raw - 1, &raw, &raw_len),
                   0);
    YAMD_CHECK_INT(yamd_inflate_raw(NULL, 1, &raw, &raw_len), 0);
    YAMD_CHECK_INT(yamd_inflate_raw(k_deflate_raw, sizeof k_deflate_raw, NULL, &raw_len), 0);
    {
        unsigned char junk[4] = {0x07, 0xff, 0xff, 0xff};
        YAMD_CHECK_INT(yamd_inflate_raw(junk, sizeof junk, &raw, &raw_len), 0);
    }
    {
        yamd_zip *zw = yamd_zip_create();
        unsigned char *zb = NULL, *ex = NULL;
        size_t zl = 0, exl = 0;
        yamd_zip_reader *zr;
        YAMD_CHECK(zw != NULL);
        YAMD_CHECK_INT(yamd_zip_add(zw, "a.txt", "hello", 5), 1);
        YAMD_CHECK_INT(yamd_zip_finish(zw, &zb, &zl), 1);
        zr = yamd_zip_reader_open(zb, zl);
        YAMD_CHECK(zr != NULL);
        if (zr) {
            YAMD_CHECK_INT(yamd_zip_reader_count(zr), 1);
            YAMD_CHECK_STR(yamd_zip_reader_name(zr, 0), "a.txt");
            YAMD_CHECK(yamd_zip_reader_name(zr, 1) == NULL);
            YAMD_CHECK_INT(yamd_zip_reader_read(zr, "a.txt", &ex, &exl), 1);
            YAMD_CHECK(ex != NULL && exl == 5 && memcmp(ex, "hello", 5) == 0);
            free(ex);
            ex = NULL;
            YAMD_CHECK_INT(yamd_zip_reader_read(zr, "missing", &ex, &exl), 0);
            YAMD_CHECK(ex == NULL);
            YAMD_CHECK_INT(yamd_zip_reader_extract(zr, 3, &ex, &exl), 0);
            yamd_zip_reader_close(zr);
        }
        YAMD_CHECK(yamd_zip_reader_open(zb, zl - 5) == NULL);
        YAMD_CHECK(yamd_zip_reader_open((const unsigned char *)"notzip", 6) == NULL);
        /* Payload corruption is caught by CRC; central corruption by open. */
        zb[35] ^= 1;
        zr = yamd_zip_reader_open(zb, zl);
        YAMD_CHECK(zr != NULL);
        if (zr) {
            YAMD_CHECK_INT(yamd_zip_reader_extract(zr, 0, &ex, &exl), 0);
            yamd_zip_reader_close(zr);
        }
        zb[zl - 22] ^= 0xff;
        YAMD_CHECK(yamd_zip_reader_open(zb, zl) == NULL || zb[0] == 0);
        free(zb);
        yamd_zip_free(zw);
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(page, sizeof page, "%s/page.html", dir);
    snprintf(page2, sizeof page2, "%s/page2.html", dir);
    snprintf(tex, sizeof tex, "%s/note.tex", dir);
    snprintf(opml, sizeof opml, "%s/feeds.opml", dir);
    snprintf(docxf, sizeof docxf, "%s/doc.docx", dir);
    snprintf(epubf, sizeof epubf, "%s/book.epub", dir);
    snprintf(badf, sizeof badf, "%s/bad.docx", dir);
    snprintf(txtf, sizeof txtf, "%s/plain.txt", dir);
    snprintf(missing, sizeof missing, "%s/missing.html", dir);
    snprintf(rstf, sizeof rstf, "%s/doc.rst", dir);
    snprintf(orgf, sizeof orgf, "%s/notes.ORG", dir);
    snprintf(mwf, sizeof mwf, "%s/wiki.mediawiki", dir);
    snprintf(dkf, sizeof dkf, "%s/page.dokuwiki", dir);
    snprintf(txf, sizeof txf, "%s/style.textile", dir);
    {
        static const char k_page[] = "<h1>Open HTML</h1><p>Hello <b>world</b>.</p>";
        static const char k_page2[] = "<h1>Second</h1><ul><li>one</li></ul>";
        static const char k_tex[] =
            "\\begin{document}\\section{Imported TeX}\nBody \\emph{em}.\\end{document}";
        static const char k_opml[] =
            "<opml><head><title>Feeds</title></head><body><outline text=\"Feed\"/></body></opml>";
        static const char k_rst[] = "Title\n=====\n\nHello from RST.\n";
        static const char k_org[] = "* Title\nHello from Org.\n";
        static const char k_mw[] = "== Title ==\nHello from wiki.\n";
        static const char k_dk[] = "====== Title ======\nHello from Doku.\n";
        static const char k_tx[] = "h1. Title\n\nHello from Textile.\n";
        YAMD_CHECK_INT(io_write_bytes(rstf, k_rst, strlen(k_rst)), 1);
        YAMD_CHECK_INT(io_write_bytes(orgf, k_org, strlen(k_org)), 1);
        YAMD_CHECK_INT(io_write_bytes(mwf, k_mw, strlen(k_mw)), 1);
        YAMD_CHECK_INT(io_write_bytes(dkf, k_dk, strlen(k_dk)), 1);
        YAMD_CHECK_INT(io_write_bytes(txf, k_tx, strlen(k_tx)), 1);
        YAMD_CHECK_INT(io_write_bytes(page, k_page, strlen(k_page)), 1);
        YAMD_CHECK_INT(io_write_bytes(page2, k_page2, strlen(k_page2)), 1);
        YAMD_CHECK_INT(io_write_bytes(tex, k_tex, strlen(k_tex)), 1);
        YAMD_CHECK_INT(io_write_bytes(opml, k_opml, strlen(k_opml)), 1);
        YAMD_CHECK_INT(io_write_bytes(badf, "not a zip", 9), 1);
        YAMD_CHECK_INT(io_write_bytes(txtf, "plain", 5), 1);
    }
    YAMD_CHECK_INT(yamd_export_docx(k_pkg_doc, strlen(k_pkg_doc), 0, &docx, &docx_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK_INT(io_write_bytes(docxf, docx, docx_len), 1);
    free(docx);
    YAMD_CHECK_INT(yamd_export_epub(k_pkg_doc, strlen(k_pkg_doc), 0, &epub, &epub_len, err,
                                    sizeof err),
                   1);
    YAMD_CHECK_INT(io_write_bytes(epubf, epub, epub_len), 1);
    free(epub);
    /* Keep the deflated DOCX fixture in a file so the deflated path also runs
     * through yamd_zip_reader_extract with CRC verification. */
    YAMD_CHECK_INT(yamd_import_file(page, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && strcmp(out, "# Open HTML\n\nHello **world**.\n") == 0);
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(tex, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && strcmp(out, "# Imported TeX\n\nBody *em*.\n") == 0);
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(opml, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && strcmp(out, "# Feeds\n\n- Feed\n") == 0);
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(docxf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Main Title"));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(epubf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Main Title"));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(rstf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Title\n\nHello from RST."));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(orgf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Title\n\nHello from Org."));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(mwf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "## Title\n\nHello from wiki."));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(dkf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Title\n\nHello from Doku."));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(txf, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && io_has(out, "# Title\n\nHello from Textile."));
    free(out);
    out = NULL;
    YAMD_CHECK_INT(yamd_import_file(txtf, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "unsupported import format");
    YAMD_CHECK_INT(yamd_import_file(missing, &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK(io_has(err, "cannot read"));
    YAMD_CHECK_INT(yamd_import_file("", &out, &out_len, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid path");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, page), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Open HTML\n\nHello **world**.\n");
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_STR(app.message, "Imported page.html");
    YAMD_CHECK_INT(yamd_app_open(&app, page2), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Second\n\n- one\n");
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_STR(app.message, "Imported page2.html");
    YAMD_CHECK_INT(yamd_app_open(&app, orgf), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK(io_has(yamd_doc_text(&app.doc), "Hello from Org."));
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_STR(app.message, "Imported notes.ORG");
    YAMD_CHECK_INT(yamd_app_open(&app, badf), 0);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_STR(app.message, "invalid docx");
    app.doc.modified = 0;
    {
        int ti;
        for (ti = 0; ti < app.tab_count; ti++) app.tabs[ti].doc.modified = 0;
    }
    yamd_app_free(&app);
    (void)ui;
    (void)dbg;
    (void)bad;
    (void)bad_len;
    yamd_test_temp_cleanup(dir);
}

typedef struct io_ext_cancel_probe {
    int calls;
    int after;
} io_ext_cancel_probe;

static int io_ext_cancel_cb(void *user) {
    io_ext_cancel_probe *p = (io_ext_cancel_probe *)user;
    p->calls++;
    return p->calls >= p->after;
}

typedef struct io_ext_stub_probe {
    int calls;
    int return_cancelled;
    char cmdline[4096];
    char input[1400];
    char output[1400];
    char dir[1200];
} io_ext_stub_probe;

static int io_ext_stub_run(void *user, const char *cmdline, const char *input_path,
                           const char *output_path, const char *dir, int timeout_ms,
                           yamd_process_cancel_fn cancelled, void *cancel_user, char *err,
                           size_t err_cap) {
    io_ext_stub_probe *p = (io_ext_stub_probe *)user;
    size_t len = 0;
    char *data;
    FILE *f;
    (void)timeout_ms;
    (void)cancelled;
    (void)cancel_user;
    p->calls++;
    do { char *dst_p = p->cmdline; size_t mn = strlen(cmdline); if (mn >= sizeof p->cmdline) mn = sizeof p->cmdline - 1; memcpy(dst_p, cmdline, mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = p->input; size_t mn = strlen(input_path); if (mn >= sizeof p->input) mn = sizeof p->input - 1; memcpy(dst_p, input_path, mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = p->output; size_t mn = strlen(output_path); if (mn >= sizeof p->output) mn = sizeof p->output - 1; memcpy(dst_p, output_path, mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = p->dir; size_t mn = strlen(dir); if (mn >= sizeof p->dir) mn = sizeof p->dir - 1; memcpy(dst_p, dir, mn); dst_p[mn] = '\0'; } while (0);
    if (p->return_cancelled) {
        if (err && err_cap) snprintf(err, err_cap, "the external command was cancelled");
        return -1;
    }
    data = io_read_bytes(input_path, &len);
    if (!data) {
        if (err && err_cap) snprintf(err, err_cap, "cannot read the input file");
        return -1;
    }
    f = fopen(output_path, "wb");
    if (!f) {
        free(data);
        if (err && err_cap) snprintf(err, err_cap, "cannot write the output file");
        return -1;
    }
    fputs("STUB:", f);
    if (len) fwrite(data, 1, len, f);
    fclose(f);
    free(data);
    return 0;
}

/* TC-IO-012: configured external command export (FR-IO-007, NFR-SEC-003,
 * docs/04 §4.11.3). Template placeholders expand to quoted {input}, {output}
 * and {dir}; a real command receives the right arguments and its output file
 * replaces the target; failure, missing output, timeout and cancellation leave
 * the target untouched and clean temporary files; the command is configured in
 * Preferences Export, the first run shows the complete command line and only
 * runs after confirmation (persisted), later runs skip it, and the runner seam
 * receives the exact paths. */
static void case_external_command(void) {
    /* FR-IO-007 */
    char dir[1024], work[1200], docs[1200], doc_path[1300], cfg[1200];
    char out1[1400], out_nodir[1400], out_fail[1400], out_none[1400], out_sleep[1400];
    char out_cancel[1400];
    char in_tmp[1400], out_tmp[1400], in2[1400], out2[1400];
    char in3[1400], out3[1400], in4[1400], out4[1400], in5[1400], out5[1400];
    char in6[1400], out6[1400];
    char tmpl[2048], tmpl_fail[2200], tmpl_noout[2200], tmpl_sleep[2200], tmpl_stub[2048];
    char padded[2300];
    char buf[4096], err[256];
    static const char *const k_md = "# Note\n\nHello **ext**.\n";
    yamd_app app;
    yamd_ui *ui;
    yamd_settings loaded;
    io_ext_cancel_probe cancel_probe;
    io_ext_stub_probe stub;
    char *text;
    double t0;
    cui_rect r;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(work, sizeof work, "%s/ext work", dir);
    snprintf(docs, sizeof docs, "%s/ext docs", dir);
    snprintf(doc_path, sizeof doc_path, "%s/my note.md", docs);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK_INT(io_mkdir_one(work), 0);
    YAMD_CHECK_INT(io_mkdir_one(docs), 0);
    YAMD_CHECK_INT(io_write_bytes(doc_path, k_md, strlen(k_md)), 1);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    snprintf(out1, sizeof out1, "%s/out 1.txt", work);
    snprintf(out_nodir, sizeof out_nodir, "%s/out nodir.txt", work);
    snprintf(out_fail, sizeof out_fail, "%s/out fail.txt", work);
    snprintf(out_none, sizeof out_none, "%s/out none.txt", work);
    snprintf(out_sleep, sizeof out_sleep, "%s/out sleep.txt", work);
    snprintf(out_cancel, sizeof out_cancel, "%s/out cancel.txt", work);

#if defined(_WIN32)
    snprintf(tmpl, sizeof tmpl, "\"%s\" --in {input} --out {output} --dir {dir}",
             YAMD_EXTERNAL_TOOL_PATH);
#else
    snprintf(tmpl, sizeof tmpl, "'%s' --in {input} --out {output} --dir {dir}",
             YAMD_EXTERNAL_TOOL_PATH);
#endif
    snprintf(tmpl_fail, sizeof tmpl_fail, "%s --fail 7", tmpl);
    snprintf(tmpl_noout, sizeof tmpl_noout, "%s --no-output", tmpl);
    snprintf(tmpl_sleep, sizeof tmpl_sleep, "%s --sleep 3000", tmpl);
    snprintf(tmpl_stub, sizeof tmpl_stub, "stub-tool --in {input} --out {output} --dir {dir}");

    /* Template formatter: placeholders quoted for the shell, literals kept,
     * repeated placeholders and unknown braces, missing path/overlong refused. */
    YAMD_CHECK_INT(yamd_process_format_external("tool {input} {output} {dir} {dir} {x}",
                                                "a b", "o'c", "d e", buf, sizeof buf),
                   1);
#if defined(_WIN32)
    YAMD_CHECK_STR(buf, "tool \"a b\" \"o'c\" \"d e\" \"d e\" {x}");
#else
    YAMD_CHECK_STR(buf, "tool 'a b' 'o'\\''c' 'd e' 'd e' {x}");
#endif
    YAMD_CHECK_INT(yamd_process_format_external("tool {input} {missing}", "a b", "out", "d",
                                                buf, sizeof buf),
                   1);
#if defined(_WIN32)
    YAMD_CHECK_STR(buf, "tool \"a b\" {missing}");
#else
    YAMD_CHECK_STR(buf, "tool 'a b' {missing}");
#endif
    YAMD_CHECK_INT(yamd_process_format_external("tool {input}", "too-long-path", "o", "d", buf, 8),
                   0);
    YAMD_CHECK_INT(yamd_process_format_external("", "i", "o", "d", buf, sizeof buf), 0);
    YAMD_CHECK_INT(yamd_process_format_external(NULL, "i", "o", "d", buf, sizeof buf), 0);
    YAMD_CHECK_INT(yamd_process_format_external("{input} {output}", NULL, "o", "d", buf,
                                                sizeof buf),
                   0);
    YAMD_CHECK_INT(yamd_process_format_external("{output}", "i", NULL, "d", buf, sizeof buf), 0);
    YAMD_CHECK_INT(yamd_process_format_external("{dir}", "i", "o", NULL, buf, sizeof buf), 0);

    /* Unique temporary paths beside the target. */
    YAMD_CHECK_INT(yamd_external_temp_paths(out1, in_tmp, sizeof in_tmp, out_tmp,
                                            sizeof out_tmp),
                   1);
    YAMD_CHECK(strstr(in_tmp, out1) == in_tmp);
    YAMD_CHECK(strcmp(in_tmp, out_tmp) != 0);
    {
        char short_in[8], short_out[8];
        YAMD_CHECK_INT(yamd_external_temp_paths(out1, short_in, sizeof short_in, short_out,
                                                sizeof short_out),
                       0);
    }

    /* A real command receives the right arguments, its output is adopted and
     * the temporary files are cleaned up. */
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl, docs, out1, in_tmp, out_tmp,
                                        YAMD_EXTERNAL_TIMEOUT_MS, NULL, NULL, NULL, NULL, err,
                                        sizeof err),
                   1);
    YAMD_CHECK_STR(err, "");
    text = io_read_bytes(out1, NULL);
    YAMD_CHECK(text != NULL);
    if (text) {
        YAMD_CHECK(strstr(text, "EXT-BEGIN") != NULL);
        YAMD_CHECK(strstr(text, k_md) != NULL);
        YAMD_CHECK(strstr(text, "\nEXT-DIR=") != NULL);
        YAMD_CHECK(strstr(text, "ext docs") != NULL);
        YAMD_CHECK(strstr(text, "EXT-END") != NULL);
        free(text);
    }
    YAMD_CHECK_FALSE(io_file_exists(in_tmp));
    YAMD_CHECK_FALSE(io_file_exists(out_tmp));

    /* A missing document folder falls back to ".". */
    YAMD_CHECK_INT(yamd_external_temp_paths(out_nodir, in6, sizeof in6, out6, sizeof out6), 1);
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl, NULL, out_nodir, in6, out6,
                                        10000, NULL, NULL, NULL, NULL, err, sizeof err),
                   1);
    text = io_read_bytes(out_nodir, NULL);
    YAMD_CHECK(text != NULL && strstr(text, "\nEXT-DIR=.\n") != NULL);
    free(text);
    YAMD_CHECK_FALSE(io_file_exists(in6));
    YAMD_CHECK_FALSE(io_file_exists(out6));

    /* Empty command or paths are refused with readable errors. */
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), "", docs, out1, in_tmp, out_tmp, 1000,
                                        NULL, NULL, NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "No external command configured");
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl, docs, "", in_tmp, out_tmp, 1000,
                                        NULL, NULL, NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid path");

    /* A failing command leaves an existing target untouched (even when it
     * wrote a partial file) and removes the temporary files. */
    YAMD_CHECK_INT(io_write_bytes(out_fail, "OLD TARGET", 10), 1);
    YAMD_CHECK_INT(yamd_external_temp_paths(out_fail, in2, sizeof in2, out2, sizeof out2), 1);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl_fail, docs, out_fail, in2, out2,
                                        10000, NULL, NULL, NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "the external command failed (exit code 7)");
    text = io_read_bytes(out_fail, NULL);
    YAMD_CHECK(text != NULL && strcmp(text, "OLD TARGET") == 0);
    free(text);
    YAMD_CHECK_FALSE(io_file_exists(in2));
    YAMD_CHECK_FALSE(io_file_exists(out2));

    /* Success without an output file fails and a stale temporary file is
     * never adopted. */
    YAMD_CHECK_INT(yamd_external_temp_paths(out_none, in3, sizeof in3, out3, sizeof out3), 1);
    YAMD_CHECK_INT(io_write_bytes(out3, "STALE", 5), 1);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl_noout, docs, out_none, in3, out3,
                                        10000, NULL, NULL, NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "the external command did not produce an output file");
    YAMD_CHECK_FALSE(io_file_exists(out_none));
    YAMD_CHECK_FALSE(io_file_exists(in3));
    YAMD_CHECK_FALSE(io_file_exists(out3));

    /* A command exceeding the timeout is terminated and reported. */
    YAMD_CHECK_INT(yamd_external_temp_paths(out_sleep, in4, sizeof in4, out4, sizeof out4), 1);
    t0 = yamd_clock_system();
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl_sleep, docs, out_sleep, in4, out4,
                                        120, NULL, NULL, NULL, NULL, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "the external command timed out");
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
    YAMD_CHECK_FALSE(io_file_exists(out_sleep));
    YAMD_CHECK_FALSE(io_file_exists(in4));
    YAMD_CHECK_FALSE(io_file_exists(out4));

    /* Cancellation terminates the child early and discards the output. */
    YAMD_CHECK_INT(yamd_external_temp_paths(out_cancel, in5, sizeof in5, out5, sizeof out5), 1);
    cancel_probe.calls = 0;
    cancel_probe.after = 3;
    t0 = yamd_clock_system();
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_external_export(k_md, strlen(k_md), tmpl_sleep, docs, out_cancel, in5,
                                        out5, 10000, io_ext_cancel_cb, &cancel_probe, NULL, NULL,
                                        err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "cancelled");
    YAMD_CHECK(yamd_clock_system() - t0 < 2.0);
    YAMD_CHECK(cancel_probe.calls >= 3);
    YAMD_CHECK_FALSE(io_file_exists(out_cancel));
    YAMD_CHECK_FALSE(io_file_exists(in5));
    YAMD_CHECK_FALSE(io_file_exists(out5));

    /* Settings keys persist the template and confirmation flag. */
    {
        yamd_settings s;
        char text_cfg[2048];
        yamd_settings_defaults(&s);
        YAMD_CHECK_STR(s.export_command, "");
        YAMD_CHECK_INT(s.export_command_confirmed, 0);
        do { char *dst_p = s.export_command; size_t mn = strlen(tmpl); if (mn >= sizeof s.export_command) mn = sizeof s.export_command - 1; memcpy(dst_p, tmpl, mn); dst_p[mn] = '\0'; } while (0);
        s.export_command_confirmed = 1;
        YAMD_CHECK_INT(yamd_settings_save(&s, cfg), 1);
        text_cfg[0] = '\0';
        text = io_read_bytes(cfg, NULL);
        YAMD_CHECK(text != NULL);
        if (text) {
            do { char *dst_p = text_cfg; size_t mn = strlen(text); if (mn >= sizeof text_cfg) mn = sizeof text_cfg - 1; memcpy(dst_p, text, mn); dst_p[mn] = '\0'; } while (0);
            free(text);
        }
        YAMD_CHECK(strstr(text_cfg, "\"export_command\"") != NULL);
        YAMD_CHECK(strstr(text_cfg, "\"export_command_confirmed\": true") != NULL);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_STR(loaded.export_command, tmpl);
        YAMD_CHECK_INT(loaded.export_command_confirmed, 1);
    }
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);

    /* App flow. */
    ui = yamd_ui_create(1000, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    io_frame_n(&app, ui, 3);

    /* Preferences Export page: configure the template, reject a newline,
     * trim surrounding spaces and keep the confirmation flag off. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_export_command, "");
    snprintf(padded, sizeof padded, "  %s  ", tmpl);
    YAMD_CHECK(io_pref_input(&app, ui, "export-command", padded));
    YAMD_CHECK_STR(app.shell.preferences_export_command, padded);
    r = io_pref_rect(ui, "Save");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_STR(app.settings.export_command, tmpl);
    YAMD_CHECK_INT(app.settings.export_command_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_command, tmpl);
    YAMD_CHECK_INT(loaded.export_command_confirmed, 0);

    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    snprintf(app.shell.preferences_export_command,
             sizeof app.shell.preferences_export_command, "bad\nline");
    r = io_pref_rect(ui, "Save");
    if (r.w > 0.0f && r.h > 0.0f) io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Invalid external command");
    YAMD_CHECK_FALSE(app.shell.preferences_open);
    YAMD_CHECK_STR(app.settings.export_command, tmpl);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_command, tmpl);

    /* Export dialog: with a separate export folder configured, the External
     * command button opens the output picker there with <stem>.out, while the
     * command's {dir} still names the document folder. */
    do { char *dst_p = app.settings.export_dir; size_t mn = strlen(work); if (mn >= sizeof app.settings.export_dir) mn = sizeof app.settings.export_dir - 1; memcpy(dst_p, work, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "External command"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.shell.export_external, 1);
    YAMD_CHECK_STR(app.shell.export_picker_start, work);
    YAMD_CHECK_STR(app.shell.export_picker_name, "my note.out");
    r = io_picker_rect(ui, "export-picker", "External Command Output", "name", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK(io_picker_type_title(&app, ui, "External Command Output", "ext result.txt"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK(app.shell.external_confirm_open);
    YAMD_CHECK_INT(app.shell.export_external, 0);
    YAMD_CHECK(app.export_job == NULL);
    YAMD_CHECK(app.external_pending_job != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "--in") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "--out") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "--dir") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "yamd_external_tool") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "{input}") == NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "{output}") == NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "{dir}") == NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "ext result.txt.yamd-in-") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "ext result.txt.yamd-out-") != NULL);
    YAMD_CHECK(strstr(app.shell.external_confirm_text, "ext docs") != NULL);
    {
        char target[1300];
        snprintf(target, sizeof target, "%s/ext result.txt", work);
        YAMD_CHECK_FALSE(io_file_exists(target));
    }

    /* Cancel: nothing runs, no confirmation is saved, no target appears. */
    r = io_dialog_rect(ui, "Run External Command", "Cancel");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.external_confirm_open);
    YAMD_CHECK_STR(app.message, "External command cancelled");
    YAMD_CHECK(app.external_pending_job == NULL);
    YAMD_CHECK_INT(app.settings.export_command_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_command_confirmed, 0);

    /* Run: the full command line is confirmed, persisted, the command runs
     * and its output file is adopted at the chosen path. */
    {
        char target[1300];
        snprintf(target, sizeof target, "%s/ext result.txt", work);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_export_click(&app, ui, "External command"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_picker_type_title(&app, ui, "External Command Output", "ext result.txt"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(app.shell.external_confirm_open);
        r = io_dialog_rect(ui, "Run External Command", "Run");
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        if (r.w > 0.0f && r.h > 0.0f) io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_FALSE(app.shell.external_confirm_open);
        yamd_app_flush_export(&app);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.message, "Exported ext result.txt");
        YAMD_CHECK_INT(app.settings.export_command_confirmed, 1);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_INT(loaded.export_command_confirmed, 1);
        YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_HTML);
        text = io_read_bytes(target, NULL);
        YAMD_CHECK(text != NULL);
        if (text) {
            YAMD_CHECK(strstr(text, "EXT-BEGIN") != NULL);
            YAMD_CHECK(strstr(text, "# Note") != NULL);
            YAMD_CHECK(strstr(text, "Hello **ext**.") != NULL);
            YAMD_CHECK(strstr(text, "ext docs") != NULL);
            YAMD_CHECK(strstr(text, "EXT-END") != NULL);
            free(text);
        }
        /* A second run is already confirmed: no dialog appears. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_export_click(&app, ui, "External command"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_picker_type_title(&app, ui, "External Command Output", "ext result2.txt"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_FALSE(app.shell.external_confirm_open);
        YAMD_CHECK(app.external_pending_job == NULL);
        yamd_app_flush_export(&app);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.message, "Exported ext result2.txt");
        snprintf(target, sizeof target, "%s/ext result2.txt", work);
        text = io_read_bytes(target, NULL);
        YAMD_CHECK(text != NULL && strstr(text, "EXT-END") != NULL);
        free(text);
    }

    /* Editing the command in Preferences again clears the saved confirmation
     * so the next run asks for the new complete command line. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
    io_frame_n(&app, ui, 2);
    app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.preferences_export_command, tmpl);
    YAMD_CHECK(io_pref_input(&app, ui, "export-command", "other-tool {input}"));
    r = io_pref_rect(ui, "Save");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.message, "Preferences saved");
    YAMD_CHECK_STR(app.settings.export_command, "other-tool {input}");
    YAMD_CHECK_INT(app.settings.export_command_confirmed, 0);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.export_command, "other-tool {input}");
    YAMD_CHECK_INT(loaded.export_command_confirmed, 0);

    /* Runner seam: exact command line and paths reach the runner; the stub's
     * output is adopted and taking the cancelled branch reports cancellation. */
    do { char *dst_p = app.settings.export_command; size_t mn = strlen(tmpl_stub); if (mn >= sizeof app.settings.export_command) mn = sizeof app.settings.export_command - 1; memcpy(dst_p, tmpl_stub, mn); dst_p[mn] = '\0'; } while (0);
    app.settings.export_command_confirmed = 1;
    memset(&stub, 0, sizeof stub);
    yamd_app_set_external_runner(&app, io_ext_stub_run, &stub);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "External command"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_type_title(&app, ui, "External Command Output", "stub result.bin"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.external_confirm_open);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(stub.calls, 1);
    YAMD_CHECK_STR(stub.dir, docs);
    YAMD_CHECK(strstr(stub.cmdline, "stub-tool --in ") != NULL);
    YAMD_CHECK(strstr(stub.cmdline, "--out ") != NULL);
    YAMD_CHECK(strstr(stub.cmdline, "--dir ") != NULL);
    YAMD_CHECK(strstr(stub.cmdline, "stub result.bin.yamd-in-") != NULL);
    YAMD_CHECK(strstr(stub.cmdline, "stub result.bin.yamd-out-") != NULL);
    YAMD_CHECK(strstr(stub.input, "stub result.bin.yamd-in-") != NULL);
    YAMD_CHECK(strstr(stub.output, "stub result.bin.yamd-out-") != NULL);
    YAMD_CHECK_FALSE(io_file_exists(stub.input));
    YAMD_CHECK_FALSE(io_file_exists(stub.output));
    {
        char target[1300];
        snprintf(target, sizeof target, "%s/stub result.bin", work);
        text = io_read_bytes(target, NULL);
        YAMD_CHECK(text != NULL && strcmp(text, "STUB:# Note\n\nHello **ext**.\n") == 0);
        free(text);
    }
    stub.return_cancelled = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "External command"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_type_title(&app, ui, "External Command Output", "stub cancel.bin"));
    io_frame_n(&app, ui, 3);
    yamd_app_flush_export(&app);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(stub.calls, 2);
    YAMD_CHECK_STR(app.message, "Export cancelled");
    {
        char target[1300];
        snprintf(target, sizeof target, "%s/stub cancel.bin", work);
        YAMD_CHECK_FALSE(io_file_exists(target));
    }
    yamd_app_set_external_runner(&app, NULL, NULL);

    /* A stored template containing a line break (e.g. from config.jsonc) is
     * refused before any picker opens. */
    snprintf(app.settings.export_command, sizeof app.settings.export_command, "bad\nline");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "External command"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.message, "Invalid external command");
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.shell.export_external, 0);

    /* No template configured: the button reports it instead of opening a
     * picker. */
    app.settings.export_command[0] = '\0';
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "External command"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(app.message, "No external command configured");
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_INT(app.shell.export_external, 0);

    app.doc.modified = 0;
    if (app.tab_count > 0) app.tabs[0].doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}


/* TC-IO-035: reStructuredText import (FR-IO-005/006 1.x). Headings (overline and
 * underline), inline emphasis/roles/links/targets/footnotes, lists with
 * nesting, directives (code-block, math, note, image), literal blocks, rules
 * and comments; entities/escapes and unsafe links. */
static void case_import_rst(void) {
    static const char k_rst[] =
        "==================\nMain &amp; Title\n==================\n\n"
        "Section Two\n-----------\n\n"
        "A paragraph with **bold**, *italic*, ``code *x*``, :math:`a^2`, "
        ":code:`z`, H\\ :sub:`2`\\ O, x\\ :sup:`2`, and `a link <https://example.com/a_b>`_ "
        "plus `named`_ and named_ and [1]_ and :sup:`3`.\n\n"
        ".. _named: https://example.org/named\n\n"
        "- bullet one\n- bullet two\n  - nested one\n\n"
        "1. first\n2. second\n\n"
        ".. code-block:: python\n\n"
        "   def f(x):\n       return x + 1\n\n"
        ".. note::\n   Note body with *em*.\n\n"
        ".. image:: img/pic.png\n   :alt: A picture\n\n"
        "A literal::\n\n"
        "    int a = 1 < 2;\n\n"
        ".. math::\n\n"
        "   E = mc^2\n\n"
        "----\n\n"
        ".. [1] Footnote **body**.\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_rst, strlen(k_rst),
                                        YAMD_IMPORT_RST, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(strncmp(out, "# Main & Title\n\n", 16) == 0);
        YAMD_CHECK(io_has(out, "## Section Two\n\n"));
        YAMD_CHECK(io_has(out, "A paragraph with **bold**, *italic*, `code *x*`, $a^2$, "
                              "`z`, H ~2~ O, x ^2^, and [a link](https://example.com/a_b) "
                              "plus [named](https://example.org/named) and "
                              "[named](https://example.org/named) and [^1] and ^3^."));
        YAMD_CHECK(io_has(out, "- bullet one\n- bullet two\n  - nested one\n"));
        YAMD_CHECK(io_has(out, "1. first\n2. second"));
        YAMD_CHECK(io_has(out, "```python\ndef f(x):\n    return x + 1\n```"));
        YAMD_CHECK(io_has(out, "> [!NOTE]\n> Note body with *em*.\n\n"));
        YAMD_CHECK(io_has(out, "![A picture](img/pic.png)\n\n"));
        YAMD_CHECK(io_has(out, "A literal:\n\n```\nint a = 1 < 2;\n```"));
        YAMD_CHECK(io_has(out, "$$\nE = mc^2\n$$\n"));
        YAMD_CHECK(io_has(out, "---\n\n"));
        YAMD_CHECK(io_has(out, "[^1]: Footnote **body**."));
        YAMD_CHECK_FALSE(io_has(out, ".. _named"));
        YAMD_CHECK_FALSE(io_has(out, ".. code-block"));
        YAMD_CHECK_INT((int)out_len, (int)strlen(out));
        free(out);
        out = NULL;
    }
    {
        static const char k_ent[] =
            "A &amp; B &#66; &#x43; &mdash; &#8212; ``a`b`` and **x**.\n";
        YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_ent, strlen(k_ent),
                                            YAMD_IMPORT_RST, &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(out != NULL);
        if (out) {
            YAMD_CHECK(io_has(out, "A & B B C \xE2\x80\x94 \xE2\x80\x94 ``a`b`` and **x**."));
            free(out);
            out = NULL;
        }
    }
    {
        static const char k_cjk[] =
            "\xE5\xAF\xBC\xE5\x85\xA5reST\xE6\xA0\x87\xE9\xA2\x98\n"
            "=============\n\n\xE6\xAD\xA3\xE6\x96\x87\xE3\x80\x82\n";
        YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_cjk, strlen(k_cjk),
                                            YAMD_IMPORT_RST, &out, &out_len, err, sizeof err),
                       1);
        YAMD_CHECK(out != NULL && strncmp(out, "# \xE5\xAF\xBC\xE5\x85\xA5reST\xE6\xA0\x87\xE9\xA2\x98\n\n", 20) == 0);
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"", 0, YAMD_IMPORT_RST, &out,
                                        &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len == 0);
    free(out);
}

/* TC-IO-036: Org-mode import (FR-IO-005/006 1.x). Headings, drawers/metadata,
 * inline emphasis/code/links/images/sub-sup, footnotes, nested and task lists,
 * ordered lists, src/quote/comment blocks, tables and rules. */
static void case_import_org(void) {
    static const char k_org[] =
        "#+TITLE: Ignored Title\n#+OPTIONS: toc:nil\n\n"
        "* Main Title\n:PROPERTIES:\n:ID: abc\n:END:\n"
        "Paragraph with *bold*, /italic/, _under_, +strike+, =code *x*=, ~tilde~,\n"
        "[[https://example.com/a_b][link text]], [[file:img/pic.png]], [[img/pic2.png]],\n"
        "a^{2} and b_{1}, [fn:1] and line\\\\\nbreak.\n\n"
        "** Sub & Heading\n\n"
        "- item one\n- item two\n  - nested one\n- [ ] todo\n- [X] done\n\n"
        "1. first\n2. second\n\n"
        "#+BEGIN_SRC python\ndef f(x):\n    return x * 2\n#+END_SRC\n\n"
        "#+BEGIN_QUOTE\nQuoted *text*\n#+END_QUOTE\n\n"
        "#+BEGIN_COMMENT\nhidden comment\n#+END_COMMENT\n\n"
        "| Name | Value |\n|------+-------|\n| a | 1 |\n| b | 2 |\n\n"
        "-----\n\n"
        "[fn:1] Footnote /body/.\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_org, strlen(k_org),
                                        YAMD_IMPORT_ORG, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "# Main Title\n\n"));
        YAMD_CHECK(io_has(out, "Paragraph with **bold**, *italic*, <u>under</u>, ~~strike~~, "
                              "`code *x*`, `tilde`, [link text](https://example.com/a_b), "
                              "![](img/pic.png), ![](img/pic2.png), a^2^ and b~1~, [^1] and "
                              "line  \nbreak."));
        YAMD_CHECK(io_has(out, "## Sub & Heading\n\n"));
        YAMD_CHECK(io_has(out, "- item one\n- item two\n  - nested one\n- [ ] todo\n- [x] done\n"));
        YAMD_CHECK(io_has(out, "1. first\n2. second\n"));
        YAMD_CHECK(io_has(out, "```python\ndef f(x):\n    return x * 2\n```"));
        YAMD_CHECK(io_has(out, "> Quoted **text**\n"));
        YAMD_CHECK(io_has(out, "| **Name** | **Value** |\n| --- | --- |\n| a | 1 |\n| b | 2 |\n"));
        YAMD_CHECK(io_has(out, "---\n\n"));
        YAMD_CHECK(io_has(out, "[^1]: Footnote *body*."));
        YAMD_CHECK_FALSE(io_has(out, "Ignored Title"));
        YAMD_CHECK_FALSE(io_has(out, "hidden comment"));
        YAMD_CHECK_FALSE(io_has(out, ":PROPERTIES:"));
        YAMD_CHECK_FALSE(io_has(out, "ID: abc"));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"", 0, YAMD_IMPORT_ORG, &out,
                                        &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len == 0);
    free(out);
}

/* TC-IO-037: MediaWiki wikitext import (FR-IO-005/006 1.x). Comment/template
 * stripping, headings, quote emphasis, inline tags/math/code, wiki and
 * external links, images, named refs, nested lists, wikitable alignment,
 * pre/code/blockquote blocks, magic TOC and skipped categories. */
static void case_import_mediawiki(void) {
    static const char k_mw[] =
        "<!-- hidden comment -->\n{{Infobox|name=x}}\n"
        "= Main & Title =\n"
        "Text with '''bold''', ''italic'', '''''both''''', <s>gone</s>, <u>under</u>, "
        "H<sub>2</sub>O, x<sup>2</sup>, <code>a*b</code>, <math>E=mc^2</math>, and "
        "[[Page Name|label]] and [[File:img/pic.png|alt text]] and "
        "[https://example.com/a_b ext link] and [https://plain.example] and "
        "a<ref name=\"r1\">Ref ''body''</ref> reuse<ref name=\"r1\" /> and done.\n"
        "<!-- comment collapsed -->\n\n"
        "== Section Two ==\n\n"
        "* one\n* two\n** nested\n# ordered\n\n"
        "----\n\n"
        "{| class=\"wikitable\"\n|-\n"
        "! style=\"text-align:center\" | Name\n! align=\"right\" | Value\n|-\n"
        "| A\n| 1\n|-\n| B\n| 2\n|}\n\n"
        " Leading pre code\n line two\n\n"
        "<pre>\nint x = 1; // & <\n</pre>\n\n"
        "<blockquote>\nQuoted '''text'''\n</blockquote>\n\n"
        "__TOC__\n[[Category:Hidden]]\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_mw, strlen(k_mw),
                                        YAMD_IMPORT_MEDIAWIKI, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "# Main & Title\n"));
        YAMD_CHECK(io_has(out, "Text with **bold**, *italic*, ***both***, ~~gone~~, "
                              "<u>under</u>, H~2~O, x^2^, `a*b`, $E=mc^2$, and "
                              "[label](<Page Name>) and ![alt text](img/pic.png) and "
                              "[ext link](https://example.com/a_b) and "
                              "[https://plain.example](https://plain.example) and "
                              "a[^1] reuse[^1] and done."));
        YAMD_CHECK(io_has(out, "## Section Two\n\n"));
        YAMD_CHECK(io_has(out, "- one\n- two\n  - nested\n1. ordered\n"));
        YAMD_CHECK(io_has(out, "---\n\n"));
        YAMD_CHECK(io_has(out, "| **Name** | **Value** |\n| :---: | ---: |\n| A | 1 |\n"
                              "| B | 2 |\n"));
        YAMD_CHECK(io_has(out, "```\nLeading pre code\nline two\n```"));
        YAMD_CHECK(io_has(out, "```\nint x = 1; // & <\n```"));
        YAMD_CHECK(io_has(out, "> Quoted **text**\n"));
        YAMD_CHECK(io_has(out, "[TOC]\n"));
        YAMD_CHECK(io_has(out, "[^1]: Ref *body*\n"));
        YAMD_CHECK_FALSE(io_has(out, "hidden comment"));
        YAMD_CHECK_FALSE(io_has(out, "Infobox"));
        YAMD_CHECK_FALSE(io_has(out, "Category"));
        YAMD_CHECK_FALSE(io_has(out, "comment collapsed"));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"", 0, YAMD_IMPORT_MEDIAWIKI, &out,
                                        &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len == 0);
    free(out);
}

/* TC-IO-038: DokuWiki import (FR-IO-005/006 1.x). Headings, inline
 * emphasis/code/links/media/footnotes/tags, nested lists, code/html blocks,
 * blockquotes, tables and rules. */
static void case_import_dokuwiki(void) {
    static const char k_dk[] =
        "====== Main & Title ======\n\n"
        "Text with **bold**, //italic//, __under__, ''mono'', ~~gone~~, ^sup^, "
        ",,sub,, ((Note **body**)), [[https://example.com/a_b|ext link]], "
        "[[internal:page]], {{img/pic.png|pic alt}}, "
        "{{javascript:alert(1)|badpic}}, "
        "[[javascript:alert(1)|bad]], and <code>a*b</code> and "
        "<nowiki>**raw**</nowiki> and <del>old</del> and <br>next.\n\n"
        "===== Section Two =====\n\n"
        "  * item one\n    * nested\n  - ordered\n\n"
        "<code python>\ndef f(x):\n    return x * 2\n</code>\n\n"
        "> Quoted //text//\n> second line\n\n"
        "^ Name ^ Value ^\n| A ^ 1 |\n| B ^ 2 |\n\n"
        "----\n\n"
        "<html>\n<p>hidden</p>\n</html>\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_dk, strlen(k_dk),
                                        YAMD_IMPORT_DOKUWIKI, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "# Main & Title\n\n"));
        YAMD_CHECK(io_has(out, "Text with **bold**, *italic*, <u>under</u>, `mono`, ~~gone~~, "
                              "^sup^, ~sub~ [^1], [ext link](https://example.com/a_b), "
                              "[internal:page](internal:page), ![pic alt](img/pic.png), badpic, bad, "
                              "and `a*b` and \\*\\*raw\\*\\* and ~~old~~ and"));
        YAMD_CHECK(io_has(out, "~~old~~ and   \nnext."));
        YAMD_CHECK(io_has(out, "## Section Two\n\n"));
        YAMD_CHECK(io_has(out, "- item one\n  - nested\n1. ordered\n"));
        YAMD_CHECK(io_has(out, "```python\ndef f(x):\n    return x * 2\n```"));
        YAMD_CHECK(io_has(out, "> Quoted *text*\n> second line\n"));
        YAMD_CHECK(io_has(out, "| **Name** | **Value** |\n| --- | --- |\n| A | 1 |\n| B | 2 |"));
        YAMD_CHECK(io_has(out, "---\n\n"));
        YAMD_CHECK(io_has(out, "[^1]: Note **body**"));
        YAMD_CHECK_FALSE(io_has(out, "javascript:"));
        YAMD_CHECK_FALSE(io_has(out, "hidden"));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"", 0, YAMD_IMPORT_DOKUWIKI, &out,
                                        &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len == 0);
    free(out);
}

/* TC-IO-039: Textile import (FR-IO-005/006 1.x). Headings with attributes,
 * inline emphasis/cite/ties/code/links/images, footnote refs and definitions,
 * nested lists, header-cell tables, bc/pre blocks, bq, notextile and rules. */
static void case_import_textile(void) {
    static const char k_tx[] =
        "h1. Main & Title\n\n"
        "h2(class). Section *Two*\n\n"
        "A paragraph with *bold*, _italic_, ??citation??, -strike-, +under+, ^sup^, "
        "~sub~, @code *x*@, \"a link\":https://example.com/a_b, "
        "!img/pic.png(alt text)!, and [1].\n\n"
        "* item one\n** nested\n# ordered\n## nested ordered\n\n"
        "|_. Name |_. Value |\n| A | 1 |\n\n"
        "bc. int x = 1 < 2;\nline two\n\n"
        "bq. Quoted _text_\n\n"
        "notextile. Raw **text**\n\n"
        "----\n\n"
        "fn1. Footnote *body*.\n";
    char err[128], *out = NULL;
    size_t out_len = 0;

    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)k_tx, strlen(k_tx),
                                        YAMD_IMPORT_TEXTILE, &out, &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL);
    if (out) {
        YAMD_CHECK(io_has(out, "# Main & Title\n\n"));
        YAMD_CHECK(io_has(out, "## Section **Two**\n"));
        YAMD_CHECK(io_has(out, "A paragraph with **bold**, *italic*, <cite>citation</cite>, "
                              "~~strike~~, <u>under</u>, ^sup^, ~sub~, `code *x*`, "
                              "[a link](https://example.com/a_b), ![alt text](img/pic.png), "
                              "and [^1]."));
        YAMD_CHECK(io_has(out, "- item one\n  - nested\n1. ordered\n  1. nested ordered\n"));
        YAMD_CHECK(io_has(out, "| Name | Value |\n| --- | --- |\n| A | 1 |\n"));
        YAMD_CHECK(io_has(out, "```\nint x = 1 < 2;\nline two\n```"));
        YAMD_CHECK(io_has(out, "> Quoted *text*\n"));
        YAMD_CHECK(io_has(out, "Raw \\*\\*text\\*\\*\n"));
        YAMD_CHECK(io_has(out, "\n\n---\n\n"));
        YAMD_CHECK(io_has(out, "[^1]: Footnote **body**."));
        free(out);
        out = NULL;
    }
    YAMD_CHECK_INT(yamd_import_markdown((const unsigned char *)"", 0, YAMD_IMPORT_TEXTILE, &out,
                                        &out_len, err, sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len == 0);
    free(out);
}


/* TC-IO-040 helper: image export's optional source range is line-expanded,
 * matched byte-for-byte by exporting the line as a whole document, and rejects
 * an empty/reversed range or one past the source end. */
static void io_check_image_range_semantics(yamd_font_chain *fonts) {
    static const char k_doc[] = "Intro &amp; one\n\nAlpha **beta**\nGamma\n\nOmega\n";
    const char *line = strstr(k_doc, "Alpha");
    size_t line_len, rs, re;
    char err[128];
    yamd_image_export_options opts;
    unsigned char *whole = NULL, *ranged = NULL;
    size_t whole_len = 0, ranged_len = 0;

    YAMD_CHECK(line != NULL);
    if (!line) return;
    line_len = (size_t)(strchr(line, '\n') - line) + 1;
    rs = (size_t)(line - k_doc) + 3; /* inside "Alpha" */
    re = rs + 2;
    yamd_image_export_options_init(&opts);
    YAMD_CHECK_INT(yamd_export_image(line, line_len, &opts, fonts, NULL, NULL, NULL, &whole,
                                     &whole_len, err, sizeof err),
                   1);
    opts.range_start = rs;
    opts.range_end = re;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, fonts, NULL, NULL, NULL,
                                     &ranged, &ranged_len, err, sizeof err),
                   1);
    YAMD_CHECK(whole != NULL && ranged != NULL && whole_len > 0 && whole_len == ranged_len &&
               memcmp(whole, ranged, whole_len) == 0);
    free(whole);
    free(ranged);
    whole = NULL;
    ranged = NULL;

    /* A range starting at byte 0 ends inside the first line: same first line. */
    {
        const char *first_nl = strchr(k_doc, '\n');
        size_t first_len = first_nl ? (size_t)(first_nl - k_doc) + 1 : strlen(k_doc);
        yamd_image_export_options_init(&opts);
        YAMD_CHECK_INT(yamd_export_image(k_doc, first_len, &opts, fonts, NULL, NULL, NULL,
                                         &whole, &whole_len, err, sizeof err),
                       1);
        yamd_image_export_options_init(&opts);
        opts.range_start = 0;
        opts.range_end = first_len > 1 ? first_len - 1 : 1;
        YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, fonts, NULL, NULL, NULL,
                                         &ranged, &ranged_len, err, sizeof err),
                       1);
        YAMD_CHECK(whole != NULL && ranged != NULL && whole_len == ranged_len &&
                   memcmp(whole, ranged, whole_len) == 0);
        free(whole);
        free(ranged);
    }

    yamd_image_export_options_init(&opts);
    opts.range_start = 0;
    opts.range_end = strlen(k_doc) + 1;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, fonts, NULL, NULL, NULL,
                                     &ranged, &ranged_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid image range");
    YAMD_CHECK(ranged == NULL);
    yamd_image_export_options_init(&opts);
    opts.range_start = 5;
    opts.range_end = 5;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, fonts, NULL, NULL, NULL,
                                     &ranged, &ranged_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid image range");
    yamd_image_export_options_init(&opts);
    opts.range_start = 5;
    opts.range_end = 0;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, fonts, NULL, NULL, NULL,
                                     &ranged, &ranged_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid image range");
}


/* Selection pixel-crop semantics (crop_selection): an uncropped line-expanded
 * slice paints the whole page width; crop_selection renders only the selected
 * glyph box plus padding, matching the same region of the uncropped render
 * pixel for pixel; a selection covering no drawn content falls back to the
 * uncropped slice and crop_selection without a range is ignored. Uses no
 * fonts so the only foreground is the inline-code background run. */
static void io_check_selection_crop_semantics(void) {
    static const char k_doc[] = "Top\n\nAAA lorem ipsum dolor sit `CODE` tail\n";
    static const char k_marker[] = "**bold** tail\n";
    static const char k_imgdoc[] = "Top\n\n![alt text](missing.png) tail\n";
    static const char k_two[] = "A `CO` m `DE` B\n";
    const char *code = strstr(k_doc, "CODE");
    const char *imgtok = strstr(k_imgdoc, "![");
    size_t coff;
    yamd_image_export_options opts;
    unsigned char *raw_full = NULL, *raw_crop = NULL, *raw_part = NULL, *raw_marker = NULL;
    unsigned char *raw_norange = NULL, *raw_imgcrop = NULL, *raw_part2 = NULL;
    size_t len_full = 0, len_crop = 0, len_part = 0, len_marker = 0, len_norange = 0;
    size_t len_imgcrop = 0, len_part2 = 0;
    char err[128];
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *full = NULL, *crop = NULL, *part = NULL, *marker = NULL, *norange = NULL;
    yamd_image *imgcrop = NULL, *part2 = NULL;
    yamd_theme theme;
    yamd_rgba bg;
    int bx0 = -1, by0 = -1, bx1 = -1, by1 = -1, x, y;
    int pad = YAMD_IMAGE_EXPORT_SELECTION_PADDING;
    int ex0, ey0, ex1, ey1;

    YAMD_CHECK(code != NULL);
    if (!code) return;
    coff = (size_t)(code - k_doc);
    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    bg = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);

    /* Whole line-expanded slice, uncropped: page width. */
    yamd_image_export_options_init(&opts);
    opts.width = 200;
    opts.range_start = coff;
    opts.range_end = coff + 4;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, NULL, NULL, NULL, NULL,
                                     &raw_full, &len_full, err, sizeof err),
                   1);
    full = raw_full ? yamd_png_decode(raw_full, len_full, &perr) : NULL;
    YAMD_CHECK(full != NULL);
    if (!full) {
        free(raw_full);
        return;
    }
    YAMD_CHECK_INT((int)full->width, 200);
    for (y = 0; y < (int)full->height && by0 < 0; y++) {
        for (x = 0; x < (int)full->width; x++) {
            const unsigned char *p = full->pixels + ((size_t)y * full->width + (size_t)x) * 4u;
            if (p[0] != bg.r || p[1] != bg.g || p[2] != bg.b) {
                by0 = y;
                break;
            }
        }
    }
    for (y = 0; y < (int)full->height; y++) {
        for (x = 0; x < (int)full->width; x++) {
            const unsigned char *p = full->pixels + ((size_t)y * full->width + (size_t)x) * 4u;
            if (p[0] != bg.r || p[1] != bg.g || p[2] != bg.b) {
                if (bx0 < 0 || x < bx0) bx0 = x;
                if (x + 1 > bx1) bx1 = x + 1;
                if (y < by0) by0 = y;
                if (y + 1 > by1) by1 = y + 1;
            }
        }
    }
    YAMD_CHECK(bx0 >= 0 && by0 >= 0 && bx1 > bx0 && by1 > by0);

    opts.crop_selection = 1;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, NULL, NULL, NULL, NULL,
                                     &raw_crop, &len_crop, err, sizeof err),
                   1);
    crop = raw_crop ? yamd_png_decode(raw_crop, len_crop, &perr) : NULL;
    YAMD_CHECK(crop != NULL);
    if (crop && bx0 >= 0) {
        int found = 0, dx, dy;
        ex0 = bx0 - pad < 0 ? 0 : bx0 - pad;
        ey0 = by0 - pad < 0 ? 0 : by0 - pad;
        ex1 = bx1 + pad > (int)full->width ? (int)full->width : bx1 + pad;
        ey1 = by1 + pad > (int)full->height ? (int)full->height : by1 + pad;
        YAMD_CHECK((int)crop->width >= ex1 - ex0 - 2 && (int)crop->width <= ex1 - ex0 + 2);
        YAMD_CHECK((int)crop->height >= ey1 - ey0 - 2 && (int)crop->height <= ey1 - ey0 + 2);
        YAMD_CHECK((int)crop->width < (int)full->width);
        for (dy = 0; dy <= 0 && !found; dy++) {
            for (dx = 0; dx <= 0 && !found; dx++) {
                int ox = ex0 + dx, oy = ey0 + dy, same = 1;
                if (ox < 0 || oy < 0 || ox + (int)crop->width > (int)full->width ||
                    oy + (int)crop->height > (int)full->height)
                    continue;
                for (y = 0; y < (int)crop->height && same; y++) {
                    const unsigned char *a = crop->pixels + (size_t)y * crop->width * 4u;
                    const unsigned char *b =
                        full->pixels + ((size_t)(oy + y) * full->width + (size_t)ox) * 4u;
                    if (memcmp(a, b, (size_t)crop->width * 4u) != 0) same = 0;
                }
                if (same) found = 1;
            }
        }
        YAMD_CHECK(found);
    }

    /* Partial selection inside the inline-code run crops narrower than the
     * whole run, still anchored at the run's left edge plus padding. */
    opts.range_start = coff;
    opts.range_end = coff + 2;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, NULL, NULL, NULL, NULL,
                                     &raw_part, &len_part, err, sizeof err),
                   1);
    part = raw_part ? yamd_png_decode(raw_part, len_part, &perr) : NULL;
    YAMD_CHECK(part != NULL && crop != NULL);
    if (part && crop && bx0 >= 0) {
        int found = 0, dx, dy;
        ex0 = bx0 - pad < 0 ? 0 : bx0 - pad;
        ey0 = by0 - pad < 0 ? 0 : by0 - pad;
        YAMD_CHECK((int)part->width > 0 && (int)part->width < (int)crop->width - 4);
        YAMD_CHECK((int)part->height >= (int)crop->height - 2 &&
                   (int)part->height <= (int)crop->height + 2);
        for (dy = 0; dy <= 0 && !found; dy++) {
            for (dx = 0; dx <= 0 && !found; dx++) {
                int ox = ex0 + dx, oy = ey0 + dy, same = 1;
                if (ox < 0 || oy < 0 || ox + (int)part->width > (int)full->width ||
                    oy + (int)part->height > (int)full->height)
                    continue;
                for (y = 0; y < (int)part->height && same; y++) {
                    const unsigned char *a = part->pixels + (size_t)y * part->width * 4u;
                    const unsigned char *b =
                        full->pixels + ((size_t)(oy + y) * full->width + (size_t)ox) * 4u;
                    if (memcmp(a, b, (size_t)part->width * 4u) != 0) same = 0;
                }
                if (same) found = 1;
            }
        }
        YAMD_CHECK(found);
    }

    /* Two clusters at a different position in the run have the same crop
     * width within rounding, so the span starts and ends at the selected
     * clusters rather than the run edges. */
    opts.range_start = coff + 1;
    opts.range_end = coff + 3;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, NULL, NULL, NULL, NULL,
                                     &raw_part2, &len_part2, err, sizeof err),
                   1);
    part2 = raw_part2 ? yamd_png_decode(raw_part2, len_part2, &perr) : NULL;
    YAMD_CHECK(part2 != NULL && part != NULL);
    if (part2 && part) {
        int dw = (int)part2->width - (int)part->width;
        YAMD_CHECK(dw >= -2 && dw <= 2);
        YAMD_CHECK((int)part2->height >= (int)part->height - 2 &&
                   (int)part2->height <= (int)part->height + 2);
    }

    /* Two separate inline-code runs: the crop spans both (min left and max
     * right), matched against the non-background rectangle of the uncropped
     * slice. */
    {
        const char *c1 = strstr(k_two, "CO");
        const char *c2 = strstr(k_two, "DE");
        size_t s1, e2;
        unsigned char *rfull = NULL, *rcrop = NULL;
        size_t lfull = 0, lcrop = 0;
        yamd_image *imfull = NULL, *imcrop = NULL;
        int tx0 = -1, ty0 = -1, tx1 = -1, ty1 = -1, x2, y2, found = 0, dx, dy;
        YAMD_CHECK(c1 != NULL && c2 != NULL);
        if (c1 && c2) {
            s1 = (size_t)(c1 - k_two);
            e2 = (size_t)(c2 - k_two) + 2;
            yamd_image_export_options_init(&opts);
            opts.width = 320;
            opts.range_start = s1;
            opts.range_end = e2;
            YAMD_CHECK_INT(yamd_export_image(k_two, strlen(k_two), &opts, NULL, NULL, NULL,
                                             NULL, &rfull, &lfull, err, sizeof err),
                           1);
            imfull = rfull ? yamd_png_decode(rfull, lfull, &perr) : NULL;
            YAMD_CHECK(imfull != NULL);
            if (imfull) {
                yamd_theme_init(&theme, YAMD_THEME_LIGHT);
                bg = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
                for (y2 = 0; y2 < (int)imfull->height; y2++)
                    for (x2 = 0; x2 < (int)imfull->width; x2++) {
                        const unsigned char *px =
                            imfull->pixels + ((size_t)y2 * imfull->width + (size_t)x2) * 4u;
                        if (px[0] != bg.r || px[1] != bg.g || px[2] != bg.b) {
                            if (tx0 < 0 || x2 < tx0) tx0 = x2;
                            if (x2 + 1 > tx1) tx1 = x2 + 1;
                            if (ty0 < 0 || y2 < ty0) ty0 = y2;
                            if (y2 + 1 > ty1) ty1 = y2 + 1;
                        }
                    }
                YAMD_CHECK(tx0 >= 0 && tx1 > tx0);
                opts.crop_selection = 1;
                YAMD_CHECK_INT(yamd_export_image(k_two, strlen(k_two), &opts, NULL, NULL, NULL,
                                                 NULL, &rcrop, &lcrop, err, sizeof err),
                               1);
                imcrop = rcrop ? yamd_png_decode(rcrop, lcrop, &perr) : NULL;
                YAMD_CHECK(imcrop != NULL);
                if (imcrop && tx0 >= 0) {
                    ex0 = tx0 - pad < 0 ? 0 : tx0 - pad;
                    ey0 = ty0 - pad < 0 ? 0 : ty0 - pad;
                    ex1 = tx1 + pad > (int)imfull->width ? (int)imfull->width : tx1 + pad;
                    ey1 = ty1 + pad > (int)imfull->height ? (int)imfull->height : ty1 + pad;
                    YAMD_CHECK((int)imcrop->width >= ex1 - ex0 - 2 &&
                               (int)imcrop->width <= ex1 - ex0 + 2);
                    YAMD_CHECK((int)imcrop->height >= ey1 - ey0 - 2 &&
                               (int)imcrop->height <= ey1 - ey0 + 2);
                    for (dy = -1; dy <= 1 && !found; dy++)
                        for (dx = -1; dx <= 1 && !found; dx++) {
                            int ox = ex0 + dx, oy = ey0 + dy, same = 1;
                            if (ox < 0 || oy < 0 || ox + (int)imcrop->width > (int)imfull->width ||
                                oy + (int)imcrop->height > (int)imfull->height)
                                continue;
                            for (y2 = 0; y2 < (int)imcrop->height && same; y2++) {
                                const unsigned char *a =
                                    imcrop->pixels + (size_t)y2 * imcrop->width * 4u;
                                const unsigned char *b =
                                    imfull->pixels + ((size_t)(oy + y2) * imfull->width +
                                                      (size_t)ox) * 4u;
                                if (memcmp(a, b, (size_t)imcrop->width * 4u) != 0) same = 0;
                            }
                            if (same) found = 1;
                        }
                    YAMD_CHECK(found);
                }
            }
        }
        yamd_image_free(imfull);
        yamd_image_free(imcrop);
        free(rfull);
        free(rcrop);
    }

    /* Selecting only hidden markers leaves no drawn run: fall back to the
     * full-width slice. */
    yamd_image_export_options_init(&opts);
    opts.width = 320;
    opts.range_start = 0;
    opts.range_end = 2;
    opts.crop_selection = 1;
    YAMD_CHECK_INT(yamd_export_image(k_marker, strlen(k_marker), &opts, NULL, NULL, NULL, NULL,
                                     &raw_marker, &len_marker, err, sizeof err),
                   1);
    marker = raw_marker ? yamd_png_decode(raw_marker, len_marker, &perr) : NULL;
    YAMD_CHECK(marker != NULL);
    if (marker) YAMD_CHECK_INT((int)marker->width, 320);

    /* crop_selection without a range is ignored. */
    yamd_image_export_options_init(&opts);
    opts.width = 200;
    opts.crop_selection = 1;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &opts, NULL, NULL, NULL, NULL,
                                     &raw_norange, &len_norange, err, sizeof err),
                   1);
    norange = raw_norange ? yamd_png_decode(raw_norange, len_norange, &perr) : NULL;
    YAMD_CHECK(norange != NULL);
    if (norange) YAMD_CHECK_INT((int)norange->width, 200);

    /* An image box intersecting the selection contributes its box rectangle. */
    YAMD_CHECK(imgtok != NULL);
    if (imgtok) {
        size_t io = (size_t)(imgtok - k_imgdoc);
        size_t il = strcspn(imgtok, ")") + 1;
        yamd_image_export_options_init(&opts);
        opts.width = 200;
        opts.range_start = io;
        opts.range_end = io + il;
        opts.crop_selection = 1;
        YAMD_CHECK_INT(yamd_export_image(k_imgdoc, strlen(k_imgdoc), &opts, NULL, NULL, NULL,
                                         NULL, &raw_imgcrop, &len_imgcrop, err, sizeof err),
                       1);
        imgcrop = raw_imgcrop ? yamd_png_decode(raw_imgcrop, len_imgcrop, &perr) : NULL;
        YAMD_CHECK(imgcrop != NULL);
        if (imgcrop) {
            YAMD_CHECK((int)imgcrop->width > 0 && (int)imgcrop->width < 200);
            YAMD_CHECK((int)imgcrop->height > 0);
        }
    }

    yamd_image_free(full);
    yamd_image_free(crop);
    yamd_image_free(part);
    yamd_image_free(marker);
    yamd_image_free(norange);
    yamd_image_free(imgcrop);
    yamd_image_free(part2);
    free(raw_full);
    free(raw_crop);
    free(raw_part);
    free(raw_marker);
    free(raw_norange);
    free(raw_imgcrop);
    free(raw_part2);
}

/* TC-IO-040: image export of a selection. The Export command snapshots the
 * selection range (NFR-PERF-039: a long document exports the selection rather
 * than the whole document); the worker passes it plus crop_selection so the
 * result is cropped to the selected pixels (narrow and short), not the whole
 * line-expanded width. */
static void case_image_selection_export(void) {
    /* FR-MATH-005 */
    static const char k_sel[] = "# Title\n\nAAA\n\nBBB\n\nCCC\n";
    char dir[1024], cfg[1100], note[1200], out_whole[1300], out_sel[1300];
    yamd_app app;
    yamd_ui *ui;
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *img;
    char *disk;
    size_t disk_len = 0, off;
    int whole_h = 0, sel_h = 0, sel_w = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(out_whole, sizeof out_whole, "%s/whole.png", dir);
    snprintf(out_sel, sizeof out_sel, "%s/sel.png", dir);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(io_write_bytes(note, k_sel, strlen(k_sel)), 1);

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);
    io_check_image_range_semantics(app.view_fonts);

    /* Whole document first. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Image"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "whole.png"));
    YAMD_CHECK_STR(app.message, "Exported whole.png");
    disk = io_read_bytes(out_whole, &disk_len);
    YAMD_CHECK(disk != NULL);
    img = disk ? yamd_png_decode((const unsigned char *)disk, disk_len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        whole_h = (int)img->height;
        YAMD_CHECK_INT((int)img->width, 640);
        yamd_image_free(img);
    }
    free(disk);

    /* Select "BBB" (mid-line) and export again: only the selected pixels plus
     * padding are rendered. */
    off = (size_t)(strstr(k_sel, "BBB") - k_sel);
    app.doc.anchor = off;
    app.doc.caret = off + 3;
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT((int)app.shell.view.sel_start, (int)off);
    YAMD_CHECK_INT((int)app.shell.view.sel_end, (int)(off + 3));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Image"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "sel.png"));
    YAMD_CHECK_STR(app.message, "Exported sel.png");
    disk = io_read_bytes(out_sel, &disk_len);
    YAMD_CHECK(disk != NULL);
    img = disk ? yamd_png_decode((const unsigned char *)disk, disk_len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        sel_h = (int)img->height;
        sel_w = (int)img->width;
        YAMD_CHECK(sel_w > 0 && sel_w < 640);
        YAMD_CHECK(whole_h > 0 && sel_h > 0 && sel_h < whole_h / 2);
        yamd_image_free(img);
    }
    if (disk) {
        yamd_image_export_options dopts;
        unsigned char *direct = NULL, *wide = NULL;
        size_t direct_len = 0, wide_len = 0;
        char derr[128];
        yamd_image_export_options_init(&dopts);
        dopts.range_start = off;
        dopts.range_end = off + 3;
        dopts.crop_selection = 1;
        YAMD_CHECK_INT(yamd_export_image(k_sel, strlen(k_sel), &dopts, app.view_fonts, NULL, NULL,
                                         NULL, &direct, &direct_len, derr, sizeof derr),
                       1);
        YAMD_CHECK(direct != NULL && direct_len == disk_len &&
                   memcmp(direct, disk, direct_len) == 0);
        free(direct);
        dopts.crop_selection = 0;
        YAMD_CHECK_INT(yamd_export_image(k_sel, strlen(k_sel), &dopts, app.view_fonts, NULL, NULL,
                                         NULL, &wide, &wide_len, derr, sizeof derr),
                       1);
        YAMD_CHECK(wide != NULL && wide_len > 0 && wide_len != disk_len);
        {
            yamd_image *wi = wide ? yamd_png_decode(wide, wide_len, &perr) : NULL;
            YAMD_CHECK(wi != NULL);
            if (wi) {
                YAMD_CHECK_INT((int)wi->width, 640);
                yamd_image_free(wi);
            }
        }
        free(wide);
    }
    free(disk);
    yamd_test_note("selection image: whole height=%d, selection %dx%d", whole_h, sel_w, sel_h);
    app.doc.modified = 0;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}



/* TC-041: PDF page content streams above the compress threshold are written
 * with /Filter /FlateDecode when that shrinks them; the test helper inflates
 * them back so page text/operators stay inspectable and valid, and the raw
 * stream no longer carries the plain text. */
static void case_pdf_compression(void) {
    char *md = NULL;
    size_t md_len = 0, out_len = 0, cap = 64000;
    int i, off = 0;
    unsigned char *out = NULL;
    char err[256], text[4096];
    yamd_pdf_options po;
    io_pdf pdf;

    md = (char *)malloc(cap);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    off += snprintf(md + off, cap - (size_t)off, "# Compressed stream\n\n");
    for (i = 0; i < 180; i++)
        off += snprintf(md + off, cap - (size_t)off,
                        "Compression line %03d: repeated text for the zlib stream check.\n\n", i);
    md_len = (size_t)off;
    yamd_pdf_options_init(&po);
    po.title = "Compressed";
    YAMD_CHECK_INT(yamd_export_pdf(md, md_len, &po, NULL, NULL, NULL, NULL, &out, &out_len, err,
                                   sizeof err),
                   1);
    YAMD_CHECK(out != NULL && out_len > 0);
    if (out) {
        YAMD_CHECK(memcmp(out, "%PDF-1.7", 8) == 0);
        YAMD_CHECK(io_mem_find(out, out_len, "/Filter /FlateDecode", 0) != (size_t)-1);
        YAMD_CHECK(io_mem_find(out, out_len, "Compression line 000", 0) == (size_t)-1);
        YAMD_CHECK(io_mem_find(out, out_len, " Tj ET", 0) == (size_t)-1);
        YAMD_CHECK(out_len < md_len * 12);
        YAMD_CHECK_INT(io_pdf_load(&pdf, out, out_len), 1);
        YAMD_CHECK_INT(io_pdf_has(&pdf, "Compression line 000"), 1);
        YAMD_CHECK_INT(io_pdf_has(&pdf, "Compression line 179"), 1);
        YAMD_CHECK_INT(io_pdf_page_text(&pdf, 0, text, sizeof text), 1);
        YAMD_CHECK(strstr(text, "Compression line 000") != NULL);
        YAMD_CHECK_INT(io_pdf_page_count(&pdf) > 1, 1);
        io_pdf_free(&pdf);
    }
    free(out);
    free(md);
}

/* TC-042: tall image export splits into vertical slices instead of failing;
 * explicit max_height is validated, stacks of decoded slices equal the full
 * render row for row, single images stay byte-identical, page paths are
 * numbered, and the app writes <stem>-1.png/<stem>-2.png for a tall document. */
static void case_image_slices(void) {
    static const char k_doc[] =
        "# Slice Test\n\n"
        "Alpha line one.\nBeta line two.\nGamma line three.\n\n"
        "Delta line four.\nEpsilon line five.\nZeta line six.\n\n"
        "Eta line seven.\nTheta line eight.\nIota line nine.\n\n"
        "Kappa line ten.\nLambda line eleven.\nMu line twelve.\n\n"
        "Nu line thirteen.\nXi line fourteen.\nOmicron line fifteen.\n\n"
        "Pi line sixteen.\nRho line seventeen.\nSigma line eighteen.\n\n"
        "```\ncode line one\ncode line two\ncode line three\ncode line four\n"
        "code line five\ncode line six\ncode line seven\ncode line eight\n```\n";
    static const char k_small[] = "# Small\n\nHello world.\n";
    yamd_image_export_options o;
    yamd_image_page *pages = NULL;
    int count = 0, slice, total_h = 0, i;
    unsigned char *single = NULL, *base = NULL;
    size_t single_len = 0, base_len = 0;
    char err[256], pathbuf[256];
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *full = NULL;

    /* Invalid max height values are rejected. */
    yamd_image_export_options_init(&o);
    o.max_height = YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN - 1;
    YAMD_CHECK_INT(yamd_export_image_pages(k_small, strlen(k_small), &o, NULL, NULL, NULL, NULL,
                                           &pages, &count, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid image max height");
    YAMD_CHECK(pages == NULL && count == 0);
    o.max_height = YAMD_IMAGE_EXPORT_MAX_HEIGHT + 1;
    YAMD_CHECK_INT(yamd_export_image_pages(k_small, strlen(k_small), &o, NULL, NULL, NULL, NULL,
                                           &pages, &count, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid image max height");
    YAMD_CHECK_INT(yamd_export_image_pages(k_small, strlen(k_small), NULL, NULL, NULL, NULL, NULL,
                                           NULL, &count, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "invalid output");

    /* A single-page export matches yamd_export_image byte for byte. */
    yamd_image_export_options_init(&o);
    YAMD_CHECK_INT(yamd_export_image_pages(k_small, strlen(k_small), &o, NULL, NULL, NULL, NULL,
                                           &pages, &count, err, sizeof err),
                   1);
    YAMD_CHECK(pages != NULL && count == 1);
    YAMD_CHECK_INT(yamd_export_image(k_small, strlen(k_small), &o, NULL, NULL, NULL, NULL, &single,
                                     &single_len, err, sizeof err),
                   1);
    YAMD_CHECK(pages && single && pages[0].len == single_len &&
               memcmp(pages[0].data, single, single_len) == 0);
    YAMD_CHECK_INT(yamd_image_page_path("out.png", 0, 1, pathbuf, sizeof pathbuf), 1);
    YAMD_CHECK_STR(pathbuf, "out.png");
    YAMD_CHECK_INT(yamd_image_page_path("out.png", 0, 2, pathbuf, sizeof pathbuf), 1);
    YAMD_CHECK_STR(pathbuf, "out-1.png");
    YAMD_CHECK_INT(yamd_image_page_path("out.png", 1, 2, pathbuf, sizeof pathbuf), 1);
    YAMD_CHECK_STR(pathbuf, "out-2.png");
    YAMD_CHECK_INT(yamd_image_page_path("C://docs//note", 2, 3, pathbuf, sizeof pathbuf), 1);
    YAMD_CHECK_STR(pathbuf, "C://docs//note-3");
    YAMD_CHECK_INT(yamd_image_page_path("a.b/c.d", 0, 2, pathbuf, sizeof pathbuf), 1);
    YAMD_CHECK_STR(pathbuf, "a.b/c-1.d");
    YAMD_CHECK_INT(yamd_image_page_path("out.png", 2, 2, pathbuf, sizeof pathbuf), 0);
    YAMD_CHECK_INT(yamd_image_page_path("out.png", 0, 2, pathbuf, 4), 0);
    yamd_image_pages_free(pages, count);
    pages = NULL;
    free(single);
    single = NULL;

    /* Full render gives the reference height and pixels. */
    yamd_image_export_options_init(&o);
    o.width = 320;
    o.font_size = 14;
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &o, NULL, NULL, NULL, NULL, &base,
                                     &base_len, err, sizeof err),
                   1);
    YAMD_CHECK(base != NULL);
    if (!base) return;
    full = yamd_png_decode(base, base_len, &perr);
    YAMD_CHECK(full != NULL);
    if (full) {
        total_h = (int)full->height;
        YAMD_CHECK_INT((int)full->width, 320);
    }
    slice = total_h / 2;
    if (slice < YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN) slice = YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN;
    if (slice > 160) slice = 160;
    YAMD_CHECK(total_h > slice);
    o.max_height = slice;
    YAMD_CHECK_INT(yamd_export_image_pages(k_doc, strlen(k_doc), &o, NULL, NULL, NULL, NULL,
                                           &pages, &count, err, sizeof err),
                   1);
    YAMD_CHECK(pages != NULL && count == (total_h + slice - 1) / slice && count >= 2);
    if (pages && full && count >= 2) {
        int yoff = 0;
        for (i = 0; i < count; i++) {
            yamd_image *img = yamd_png_decode(pages[i].data, pages[i].len, &perr);
            int expect_h = (i == count - 1) ? total_h - i * slice : slice;
            YAMD_CHECK(img != NULL);
            if (!img) continue;
            YAMD_CHECK_INT((int)img->width, 320);
            YAMD_CHECK_INT((int)img->height, expect_h);
            YAMD_CHECK(yoff + (int)img->height <= total_h);
            if (yoff + (int)img->height <= total_h) {
                int r, same = 1;
                for (r = 0; r < (int)img->height; r++) {
                    if (memcmp(img->pixels + (size_t)r * 320u * 4u,
                               full->pixels + (size_t)(yoff + r) * 320u * 4u, 320u * 4u) != 0) {
                        same = 0;
                        break;
                    }
                }
                YAMD_CHECK(same);
            }
            yoff += (int)img->height;
            yamd_image_free(img);
        }
        YAMD_CHECK_INT(yoff, total_h);
    }
    yamd_image_pages_free(pages, count);
    pages = NULL;

    /* Single-buffer entry refuses a multi-slice result. */
    YAMD_CHECK_INT(yamd_export_image(k_doc, strlen(k_doc), &o, NULL, NULL, NULL, NULL, &single,
                                     &single_len, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "image is too tall");
    YAMD_CHECK(single == NULL);

    /* JPEG slices share the same partition and encode each slice. */
    o.format = YAMD_IMAGE_FORMAT_JPEG;
    YAMD_CHECK_INT(yamd_export_image_pages(k_doc, strlen(k_doc), &o, NULL, NULL, NULL, NULL,
                                           &pages, &count, err, sizeof err),
                   1);
    YAMD_CHECK(pages != NULL && count == (total_h + slice - 1) / slice && count >= 2);
    if (pages) {
        for (i = 0; i < count; i++) {
            YAMD_CHECK(pages[i].len > 100 && pages[i].data[0] == 0xFF &&
                       pages[i].data[1] == 0xD8 && pages[i].data[2] == 0xFF);
        }
    }
    yamd_image_pages_free(pages, count);
    pages = NULL;
    free(base);
    base = NULL;
    if (full) yamd_image_free(full);
    full = NULL;

    /* App integration: a code block tall enough to exceed the default 16384
     * height renders two numbered PNG files and reports the extra slice. */
    {
        char dir[1024], cfg[1100], note[1200], out1[1300], out2[1300], out3[1300];
        yamd_app app;
        yamd_ui *ui;
        FILE *f;
        char *disk;
        size_t disk_len = 0;
        yamd_image *img;

        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
        snprintf(note, sizeof note, "%s/tall.md", dir);
        snprintf(out1, sizeof out1, "%s/tall-1.png", dir);
        snprintf(out2, sizeof out2, "%s/tall-2.png", dir);
        snprintf(out3, sizeof out3, "%s/tall-3.png", dir);
        YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
        f = fopen(note, "wb");
        YAMD_CHECK(f != NULL);
        if (f) {
            fputs("```\n", f);
            for (i = 0; i < 900; i++) fprintf(f, "line %03d\n", i);
            fputs("```\n", f);
            fclose(f);
        }
        ui = yamd_ui_create(1000, 860, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (!ui) {
            yamd_test_temp_cleanup(dir);
            return;
        }
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_export_click(&app, ui, "Image"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_export_click(&app, ui, "Export"));
        io_frame_n(&app, ui, 3);
        YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "tall.png"));
        YAMD_CHECK_STR(app.message, "Exported tall-1.png (+1 more)");
        YAMD_CHECK(io_file_exists(out1));
        YAMD_CHECK(io_file_exists(out2));
        YAMD_CHECK_FALSE(io_file_exists(out3));
        {
            char base_path[1300];
            snprintf(base_path, sizeof base_path, "%s/tall.png", dir);
            YAMD_CHECK_FALSE(io_file_exists(base_path));
        }
        disk = io_read_bytes(out1, &disk_len);
        img = disk ? yamd_png_decode((const unsigned char *)disk, disk_len, &perr) : NULL;
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 640);
            YAMD_CHECK_INT((int)img->height, YAMD_IMAGE_EXPORT_MAX_HEIGHT);
            yamd_image_free(img);
        }
        free(disk);
        disk = io_read_bytes(out2, &disk_len);
        img = disk ? yamd_png_decode((const unsigned char *)disk, disk_len, &perr) : NULL;
        YAMD_CHECK(img != NULL);
        if (img) {
            YAMD_CHECK_INT((int)img->width, 640);
            YAMD_CHECK((int)img->height > 0 && (int)img->height < YAMD_IMAGE_EXPORT_MAX_HEIGHT);
            yamd_image_free(img);
        }
        free(disk);
        app.doc.modified = 0;
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(dir);
    }
}


/* TC-IO-043: selection pixel-crop rules against a reference render. */
static void case_image_selection_crop(void) { io_check_selection_crop_semantics(); }

/* TC-IO-044: visible-range export (NFR-PERF-039). The doc view reports the
 * source range of visible blocks, the command opens the Export dialog in
 * visible mode, HTML/Image exports contain only those blocks, a normal export
 * afterward is whole again, and closing the dialog drops the flag. */
static void case_export_visible_range(void) {
    char *md = NULL;
    size_t cap = 8192, mdlen = 0;
    char dir[1024], cfg[1100], note[1200], out_html[1300], out_all[1300], out_img[1300];
    yamd_app app;
    yamd_ui *ui;
    yamd_doc_view fresh;
    size_t vs0 = 0, ve0 = 0, vs = 0, ve = 0, off25 = 0, off00 = 0, off39 = 0;
    int i, off = 0;
    char *disk;
    size_t disk_len = 0;
    yamd_png_error perr = YAMD_PNG_OK;
    yamd_image *img = NULL, *whole = NULL;
    unsigned char *wbytes = NULL;
    size_t wlen = 0;
    char err[128];
    const yamd_cmd_entry *entry;
    int whole_h = 0, vis_h = 0;

    md = (char *)malloc(cap);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    for (i = 0; i < 80; i++)
        off += snprintf(md + off, cap - (size_t)off, "Paragraph %02d text.\n\n", i);
    mdlen = (size_t)off;

    entry = yamd_cmd_find(YAMD_CMD_EXPORT_VISIBLE);
    YAMD_CHECK(entry != NULL);
    if (entry) {
        YAMD_CHECK_STR(entry->label, "Export visible range...");
        YAMD_CHECK_INT(entry->menu, YAMD_CMD_MENU_FILE);
        YAMD_CHECK(entry->place & YAMD_CMD_IN_MENU);
    }
    YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_EXPORT_VISIBLE), "export-visible");
    YAMD_CHECK_INT(yamd_cmd_from_name("export-visible"), YAMD_CMD_EXPORT_VISIBLE);
    YAMD_CHECK_INT(yamd_cmd_modifies(YAMD_CMD_EXPORT_VISIBLE), 0);

    /* Before any index exists the view reports no visible range. */
    yamd_doc_view_init(&fresh);
    YAMD_CHECK_INT(yamd_doc_view_visible_range(&fresh, &vs, &ve), 0);
    yamd_doc_view_free(&fresh);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(note, sizeof note, "%s/long.md", dir);
    snprintf(out_html, sizeof out_html, "%s/vis.html", dir);
    snprintf(out_all, sizeof out_all, "%s/all.html", dir);
    snprintf(out_img, sizeof out_img, "%s/vis.png", dir);
    YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
    YAMD_CHECK_INT(io_write_bytes(note, md, mdlen), 1);

    ui = yamd_ui_create(1000, 860, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        free(md);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
    io_frame_n(&app, ui, 3);

    YAMD_CHECK_INT(yamd_doc_view_visible_range(&app.shell.view, &vs0, &ve0), 1);
    YAMD_CHECK(vs0 < ve0 && ve0 < mdlen);
    off25 = (size_t)(strstr(md, "Paragraph 50") - md);
    off00 = (size_t)(strstr(md, "Paragraph 00") - md);
    off39 = (size_t)(strstr(md, "Paragraph 79") - md);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to_offset(&app.shell.view, off25), 0);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_doc_view_visible_range(&app.shell.view, &vs, &ve), 1);
    YAMD_CHECK(vs > off00);
    YAMD_CHECK(vs <= off25 && off25 < ve);
    YAMD_CHECK(ve < mdlen && ve < off39);
    {
        int nb = yamd_lazy_block_count(app.shell.view.lazy), bi, first = -1, last = -1;
        double btop = app.shell.view.scroll_y;
        double bbot = btop + app.shell.view.viewport;
        size_t es = 0, ee = 0;
        for (bi = 0; bi < nb; bi++) {
            double tt = yamd_lazy_block_top(app.shell.view.lazy, bi);
            double hh = yamd_lazy_block_height(app.shell.view.lazy, bi);
            if (tt + hh > btop && tt < bbot) {
                if (first < 0) first = bi;
                last = bi;
            }
        }
        YAMD_CHECK(first >= 0 && last >= first);
        if (first >= 0 && last >= first) {
            YAMD_CHECK_INT(yamd_doc_view_block_range(&app.shell.view, first, &es, &ee), 0);
            YAMD_CHECK_INT(vs, es);
            YAMD_CHECK_INT(yamd_doc_view_block_range(&app.shell.view, last, &es, &ee), 0);
            YAMD_CHECK_INT(ve, ee);
        }
    }

    /* Visible command opens the dialog in visible mode and exports the slice. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_VISIBLE), 1);
    YAMD_CHECK(app.shell.export_dialog_open);
    YAMD_CHECK_INT(app.shell.export_visible, 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export HTML", "vis.html"));
    YAMD_CHECK_STR(app.message, "Exported vis.html");
    YAMD_CHECK_INT(app.shell.export_visible, 0);
    disk = io_read_bytes(out_html, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        const char *lastp = NULL;
        char lastline[32];
        const char *qp;
        size_t ql;
        YAMD_CHECK(strstr(disk, "Paragraph 50") != NULL);
        YAMD_CHECK(strstr(disk, "Paragraph 00") == NULL);
        YAMD_CHECK(strstr(disk, "Paragraph 79") == NULL);
        for (qp = md + vs; qp + 10 <= md + ve; qp++)
            if (memcmp(qp, "Paragraph ", 10) == 0) lastp = qp;
        YAMD_CHECK(lastp != NULL);
        if (lastp) {
            ql = strcspn(lastp, "\n");
            if (ql > sizeof lastline - 1) ql = sizeof lastline - 1;
            memcpy(lastline, lastp, ql);
            lastline[ql] = '\0';
            YAMD_CHECK(strstr(disk, lastline) != NULL);
        }
        free(disk);
        disk = NULL;
    }

    /* A normal Export afterwards is the whole document again. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.export_visible, 0);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export HTML", "all.html"));
    YAMD_CHECK_STR(app.message, "Exported all.html");
    disk = io_read_bytes(out_all, &disk_len);
    YAMD_CHECK(disk != NULL);
    if (disk) {
        YAMD_CHECK(strstr(disk, "Paragraph 00") != NULL);
        YAMD_CHECK(strstr(disk, "Paragraph 79") != NULL);
        free(disk);
        disk = NULL;
    }

    /* Visible range as an image: only the visible slice height, not the doc.
     * A non-empty selection must not crop a visible-range export. */
    YAMD_CHECK_INT(yamd_doc_view_visible_range(&app.shell.view, &vs, &ve), 1);
    app.doc.anchor = vs + 2;
    app.doc.caret = vs + 12;
    io_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.shell.view.sel_end > app.shell.view.sel_start, 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_VISIBLE), 1);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Image"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_picker_save_title(&app, ui, "Export Image", "vis.png"));
    YAMD_CHECK_STR(app.message, "Exported vis.png");
    disk = io_read_bytes(out_img, &disk_len);
    img = disk ? yamd_png_decode((const unsigned char *)disk, disk_len, &perr) : NULL;
    YAMD_CHECK(img != NULL);
    if (img) {
        vis_h = (int)img->height;
        YAMD_CHECK_INT((int)img->width, 640);
        YAMD_CHECK(vis_h > 200);
        yamd_image_free(img);
        img = NULL;
    }
    app.doc.anchor = app.doc.caret = 0;
    free(disk);
    disk = NULL;
    {
        yamd_image_export_options wo;
        yamd_image_export_options_init(&wo);
        YAMD_CHECK_INT(yamd_export_image(md, mdlen, &wo, app.view_fonts, NULL, NULL, NULL,
                                         &wbytes, &wlen, err, sizeof err),
                       1);
        whole = wbytes ? yamd_png_decode(wbytes, wlen, &perr) : NULL;
        YAMD_CHECK(whole != NULL);
        if (whole) {
            whole_h = (int)whole->height;
            YAMD_CHECK(whole_h > vis_h && vis_h > 0);
            YAMD_CHECK_INT((int)whole->width, 640);
            yamd_image_free(whole);
        }
        free(wbytes);
    }

    /* Esc closes the visible dialog and clears the flag on that frame. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_VISIBLE), 1);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_visible, 1);
    io_key(ui, CUI_KEY_ESCAPE);
    io_frame(&app, ui);
    YAMD_CHECK_FALSE(app.shell.export_dialog_open);
    YAMD_CHECK_INT(app.shell.export_visible, 0);
    io_frame_n(&app, ui, 2);

    /* Close button clears the flag on the click frame itself, before the
     * next frame's closed-dialog cleanup could run. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_VISIBLE), 1);
    io_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.export_visible, 1);
    {
        cui_rect r = io_export_rect(ui, "Close", 0);
        cui_ctx *ctx = yamd_ui_ctx(ui);
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        if (r.w > 0.0f) {
            cui_input_mouse_move(ctx, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
            io_frame_n(&app, ui, 2);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
            io_frame(&app, ui);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
            io_frame(&app, ui);
            YAMD_CHECK_FALSE(app.shell.export_dialog_open);
            YAMD_CHECK_INT(app.shell.export_visible, 0);
        }
    }
    io_frame_n(&app, ui, 2);

    /* A closed dialog with visible still armed (no export pending) is cleaned
     * up on the next frame when the dialog builder runs. */
    app.shell.export_visible = 1;
    app.shell.export_dialog_open = false;
    io_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.export_visible, 0);

    app.doc.modified = 0;
    yamd_app_free(&app);

    /* An empty document has no visible range: the export fails readably and
     * creates no target. */
    {
        char empty[1200], outnone[1300];
        yamd_app eapp;
        snprintf(empty, sizeof empty, "%s/empty.md", dir);
        snprintf(outnone, sizeof outnone, "%s/empty.html", dir);
        YAMD_CHECK_INT(io_write_bytes(empty, "", 0), 1);
        yamd_app_init(&eapp);
        do { char *dst_p = eapp.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof eapp.settings_path) mn = sizeof eapp.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&eapp, empty), 1);
        io_frame_n(&eapp, ui, 2);
        YAMD_CHECK_INT(yamd_doc_view_visible_range(&eapp.shell.view, &vs, &ve), 0);
        YAMD_CHECK_INT(yamd_app_command(&eapp, YAMD_CMD_EXPORT_VISIBLE), 1);
        io_frame_n(&eapp, ui, 2);
        if (io_export_click(&eapp, ui, "Export")) {
            io_frame_n(&eapp, ui, 2);
            YAMD_CHECK(io_picker_enter(&eapp, ui, "empty.html"));
            io_frame_n(&eapp, ui, 2);
            YAMD_CHECK_STR(eapp.message, "No visible range to export");
        }
        YAMD_CHECK_FALSE(io_file_exists(outnone));
        eapp.doc.modified = 0;
        yamd_app_free(&eapp);
    }

    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    free(md);
}


/* ---- TC-IO-045: custom export menu (FR-IO-010) ------------------------- */

static yamd_shell_command io_frame_cmd(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

/* A control inside one export-menu row on the Preferences Export page. */
static cui_rect io_export_menu_rect(yamd_ui *ui, int fmt, const char *id_str,
                                    unsigned xor_salt) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    cui_push_id_int(ctx, fmt);
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ (cui_id)xor_salt);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static int io_export_menu_click(yamd_app *app, yamd_ui *ui, int fmt, const char *id_str,
                                unsigned xor_salt) {
    cui_rect r = io_export_menu_rect(ui, fmt, id_str, xor_salt);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    return 1;
}

static int io_export_menu_input(yamd_app *app, yamd_ui *ui, int fmt, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = io_export_menu_rect(ui, fmt, "label", 0);
    if (r.w <= 0.0f || r.h <= 0.0f) return 0;
    io_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(app, ui);
    io_release_mods(ui);
    cui_input_text(ctx, text);
    io_frame_n(app, ui, 2);
    return 1;
}

/* Drives the menu bar to `item_index` of `menu` (separators are not items). */
static yamd_shell_command io_menu_pick(yamd_app *app, yamd_ui *ui, yamd_cmd_menu menu,
                                       int item_index) {
    int m = (int)menu - 1, i;
    io_key(ui, CUI_KEY_F10);
    (void)io_frame_cmd(app, ui);
    for (i = 0; i < m; i++) {
        io_key(ui, CUI_KEY_RIGHT);
        (void)io_frame_cmd(app, ui);
    }
    io_key(ui, CUI_KEY_DOWN);
    (void)io_frame_cmd(app, ui);
    for (i = 0; i < item_index; i++) {
        io_key(ui, CUI_KEY_DOWN);
        (void)io_frame_cmd(app, ui);
    }
    io_key(ui, CUI_KEY_ENTER);
    return io_frame_cmd(app, ui);
}

static void case_export_menu(void) {
    /* FR-IO-010 */
    char dir[1024], cfg[1100], kb[1100], note[1100], outdir[1100], fwd_out[1100];
    char config_text[2048], order[256], sub[600];
    yamd_export_menu menu;
    yamd_settings settings, loaded;
    yamd_keymap km;
    yamd_hotkey hk;
    int i;

    /* 1. Menu model: defaults, labels, order and visibility edits. */
    yamd_export_menu_init(&menu);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        YAMD_CHECK_INT(menu.order[i], i);
        YAMD_CHECK_INT(menu.shown[i], 1);
        YAMD_CHECK_STR(yamd_export_menu_label(&menu, i), yamd_export_format_label(i));
        YAMD_CHECK(yamd_export_menu_is_shown(&menu, i));
    }
    YAMD_CHECK(yamd_export_menu_label(&menu, -1) == NULL);
    YAMD_CHECK(yamd_export_menu_label(&menu, YAMD_EXPORT_FORMAT_COUNT) == NULL);
    YAMD_CHECK(!yamd_export_menu_is_shown(&menu, -1));
    YAMD_CHECK_INT(yamd_export_menu_clean_label("  My PDF  ", sub, sizeof sub), 1);
    YAMD_CHECK_STR(sub, "My PDF");
    YAMD_CHECK_INT(yamd_export_menu_clean_label("   ", sub, sizeof sub), 1);
    YAMD_CHECK_STR(sub, "");
    YAMD_CHECK_INT(yamd_export_menu_clean_label("a\nb", sub, sizeof sub), 0);
    YAMD_CHECK_INT(yamd_export_menu_clean_label("a\tb", sub, sizeof sub), 0);
    YAMD_CHECK_INT(yamd_export_menu_clean_label("01234567890123456789012345678901234567890123456789012345678901234",
                                                sub, 64), 0);
    YAMD_CHECK_INT(yamd_export_menu_clean_label("012345678901234567890123456789012345678901234567890123456789012",
                                                sub, 64), 1);
    YAMD_CHECK_STR(sub, "012345678901234567890123456789012345678901234567890123456789012");
    YAMD_CHECK_INT(yamd_export_menu_set_label(&menu, YAMD_EXPORT_PDF, "  PDF Doc  "), 1);
    YAMD_CHECK_STR(yamd_export_menu_label(&menu, YAMD_EXPORT_PDF), "PDF Doc");
    YAMD_CHECK_INT(yamd_export_menu_set_label(&menu, YAMD_EXPORT_PDF, "bad\nlabel"), 0);
    YAMD_CHECK_STR(yamd_export_menu_label(&menu, YAMD_EXPORT_PDF), "PDF Doc");
    YAMD_CHECK_INT(yamd_export_menu_set_label(&menu, YAMD_EXPORT_PDF, "   "), 1);
    YAMD_CHECK_STR(yamd_export_menu_label(&menu, YAMD_EXPORT_PDF), "PDF");
    YAMD_CHECK_INT(yamd_export_menu_set_label(&menu, -1, "x"), 0);
    YAMD_CHECK_INT(yamd_export_menu_move(&menu, YAMD_EXPORT_HTML, -1), 0);
    YAMD_CHECK_INT(yamd_export_menu_move(&menu, YAMD_EXPORT_MEDIAWIKI, 1), 0);
    YAMD_CHECK_INT(yamd_export_menu_move(&menu, YAMD_EXPORT_HTML, 1), 1);
    YAMD_CHECK_INT(menu.order[0], YAMD_EXPORT_PDF);
    YAMD_CHECK_INT(menu.order[1], YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(yamd_export_menu_move(&menu, YAMD_EXPORT_HTML, -1), 1);
    YAMD_CHECK_INT(menu.order[0], YAMD_EXPORT_HTML);
    yamd_export_menu_set_order(&menu, " pdf , html,pdf,bogus,docx ");
    YAMD_CHECK_INT(menu.order[0], YAMD_EXPORT_PDF);
    YAMD_CHECK_INT(menu.order[1], YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(menu.order[2], YAMD_EXPORT_DOCX);
    YAMD_CHECK_INT(menu.order[3], YAMD_EXPORT_IMAGE);
    YAMD_CHECK_INT(menu.shown[YAMD_EXPORT_PDF], 1);
    YAMD_CHECK_INT(menu.shown[YAMD_EXPORT_HTML], 1);
    YAMD_CHECK_INT(menu.shown[YAMD_EXPORT_DOCX], 1);
    YAMD_CHECK_INT(menu.shown[YAMD_EXPORT_RTF], 0);
    YAMD_CHECK_INT(yamd_export_menu_order_string(&menu, order, sizeof order), 1);
    YAMD_CHECK_STR(order, "pdf,html,docx");
    YAMD_CHECK_INT(yamd_export_menu_order_string(&menu, sub, 4), 0);
    yamd_export_menu_set_order(&menu, "");
    YAMD_CHECK_INT(yamd_export_menu_order_string(&menu, order, sizeof order), 1);
    YAMD_CHECK_STR(order, "");
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) YAMD_CHECK_INT(menu.shown[i], 0);
    menu.order[0] = menu.order[1];
    yamd_export_menu_normalize(&menu);
    YAMD_CHECK_INT(menu.order[0], YAMD_EXPORT_HTML);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) YAMD_CHECK_INT(menu.order[i], i);
    {
        /* The shell's setter normalises a malformed working copy too. */
        yamd_shell shell;
        yamd_export_menu bad;
        yamd_shell_init(&shell);
        yamd_export_menu_init(&bad);
        bad.order[0] = bad.order[1];
        bad.order[2] = YAMD_EXPORT_FORMAT_COUNT + 3;
        bad.shown[YAMD_EXPORT_PDF] = 0;
        yamd_shell_set_export_menu(&shell, &bad);
        for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)
            YAMD_CHECK_INT(shell.export_menu.order[i], i);
        YAMD_CHECK_INT(shell.export_menu.shown[YAMD_EXPORT_PDF], 0);
        YAMD_CHECK_INT(shell.export_menu.shown[YAMD_EXPORT_HTML], 1);
        yamd_shell_free(&shell);
    }

    /* 2. Command table: one export command per format plus export-last. */
    YAMD_CHECK_STR(yamd_cmd_name(YAMD_CMD_EXPORT_LAST), "export-last");
    YAMD_CHECK_INT(yamd_cmd_from_name("export-last"), YAMD_CMD_EXPORT_LAST);
    YAMD_CHECK_INT(yamd_cmd_modifies(YAMD_CMD_EXPORT_LAST), 0);
    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
        yamd_command cmd = yamd_cmd_for_export_format(i);
        char name[64];
        const yamd_cmd_entry *e = yamd_cmd_find(cmd);
        snprintf(name, sizeof name, "export-%s", yamd_export_format_name(i));
        YAMD_CHECK(e != NULL);
        if (!e) continue;
        YAMD_CHECK_INT(yamd_cmd_export_format(cmd), i);
        YAMD_CHECK_STR(yamd_cmd_name(cmd), name);
        YAMD_CHECK_INT(yamd_cmd_from_name(name), cmd);
        YAMD_CHECK_STR(e->label, yamd_export_format_label(i));
        YAMD_CHECK_INT(e->menu, YAMD_CMD_MENU_EXPORT);
        YAMD_CHECK_INT(e->avail, YAMD_CMD_AVAIL_EXPORT_ITEM);
        YAMD_CHECK_INT(e->group, 2);
        YAMD_CHECK_INT(yamd_cmd_modifies(cmd), 0);
    }
    YAMD_CHECK_INT(yamd_cmd_export_format(YAMD_CMD_EXPORT), -1);
    YAMD_CHECK_INT(yamd_cmd_export_format(YAMD_CMD_EXPORT_LAST), -1);
    YAMD_CHECK_INT(yamd_cmd_for_export_format(-1), YAMD_CMD_NONE);
    YAMD_CHECK_INT(yamd_cmd_for_export_format(YAMD_EXPORT_FORMAT_COUNT), YAMD_CMD_NONE);
    {
        const yamd_cmd_entry *last = yamd_cmd_find(YAMD_CMD_EXPORT_LAST);
        YAMD_CHECK(last != NULL);
        if (last) {
            YAMD_CHECK_STR(last->label, "Export with last settings");
            YAMD_CHECK_INT(last->menu, YAMD_CMD_MENU_EXPORT);
            YAMD_CHECK_INT(last->group, 1);
        }
    }

    /* 3. config.jsonc keys: order, labels, unknown and invalid values. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(kb, sizeof kb, "%s/keybindings.jsonc", dir);
    snprintf(note, sizeof note, "%s/note.md", dir);
    snprintf(outdir, sizeof outdir, "%s/out", dir);
    (void)io_mkdir_one(outdir);
    {
        /* Build the config with the expanded directory (no format placeholders). */
        char body[1500];
        snprintf(body, sizeof body,
                 "{\n"
                 "  \"export_menu_order\": \"pdf, html, pdf, nope, docx\",\n"
                 "  \"export_menu_label_pdf\": \"  PDF Document  \",\n"
                 "  \"export_menu_label_html\": \"Bad\\nName\",\n"
                 "  \"export_menu_label_docx\": \"0123456789012345678901234567890123456789012345678901234567890123\",\n"
                 "  \"export_menu_label_bogus\": \"Ignored\"\n"
                 "}\n");
        YAMD_CHECK_INT(io_write_bytes(cfg, body, strlen(body)), 1);
    }
    (void)config_text;
    YAMD_CHECK_INT(yamd_settings_load(&settings, cfg), 1);
    YAMD_CHECK_INT(settings.export_menu.order[0], YAMD_EXPORT_PDF);
    YAMD_CHECK_INT(settings.export_menu.order[1], YAMD_EXPORT_HTML);
    YAMD_CHECK_INT(settings.export_menu.order[2], YAMD_EXPORT_DOCX);
    YAMD_CHECK_INT(settings.export_menu.shown[YAMD_EXPORT_PDF], 1);
    YAMD_CHECK_INT(settings.export_menu.shown[YAMD_EXPORT_HTML], 1);
    YAMD_CHECK_INT(settings.export_menu.shown[YAMD_EXPORT_DOCX], 1);
    YAMD_CHECK_INT(settings.export_menu.shown[YAMD_EXPORT_RTF], 0);
    YAMD_CHECK_STR(yamd_export_menu_label(&settings.export_menu, YAMD_EXPORT_PDF),
                   "PDF Document");
    YAMD_CHECK_STR(yamd_export_menu_label(&settings.export_menu, YAMD_EXPORT_HTML), "HTML");
    YAMD_CHECK_STR(yamd_export_menu_label(&settings.export_menu, YAMD_EXPORT_DOCX),
                   "Word (DOCX)");
    YAMD_CHECK_INT(yamd_settings_save(&settings, cfg), 1);
    {
        char *txt = io_read_bytes(cfg, NULL);
        YAMD_CHECK(txt != NULL);
        if (txt) {
            YAMD_CHECK(io_has(txt, "\"export_menu_order\": \"pdf,html,docx\""));
            YAMD_CHECK(io_has(txt, "\"export_menu_label_pdf\": \"PDF Document\""));
            YAMD_CHECK(io_has(txt, "\"export_menu_label_html\": \"\""));
            YAMD_CHECK(io_has(txt, "\"export_menu_label_mediawiki\": \"\""));
            free(txt);
        }
    }
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.export_menu.order[0], YAMD_EXPORT_PDF);
    YAMD_CHECK_STR(yamd_export_menu_label(&loaded.export_menu, YAMD_EXPORT_PDF),
                   "PDF Document");
    YAMD_CHECK_INT(loaded.export_menu.shown[YAMD_EXPORT_RTF], 0);
    YAMD_CHECK_INT(yamd_export_menu_order_string(&loaded.export_menu, order, sizeof order), 1);
    YAMD_CHECK_STR(order, "pdf,html,docx");

    /* 4. Command behaviour and shortcuts through a started app. */
    {
        yamd_app app;
        yamd_ui *ui;
        yamd_shell_command got;
        char *pdf;
        size_t pdf_len = 0;
        int rc;

        snprintf(config_text, sizeof config_text,
                 "{\n"
                 "  \"export_menu_order\": \"pdf,html\",\n"
                 "  \"export_menu_label_pdf\": \"My PDF\",\n"
                 "  \"export_dir\": \"%s\"\n"
                 "}\n", outdir);
        /* JSON needs escaped backslashes on Windows; use a forward-slash path. */
        {
            char fwd[1100], body[1600];
            size_t k;
            do { char *dst_p = fwd; size_t mn = strlen(outdir); if (mn >= sizeof fwd) mn = sizeof fwd - 1; memcpy(dst_p, outdir, mn); dst_p[mn] = '\0'; } while (0);
            for (k = 0; fwd[k]; k++)
                if (fwd[k] == '\\') fwd[k] = '/';
            do { char *dst_p = fwd_out; size_t mn = strlen(fwd); if (mn >= sizeof fwd_out) mn = sizeof fwd_out - 1; memcpy(dst_p, fwd, mn); dst_p[mn] = '\0'; } while (0);
            snprintf(body, sizeof body,
                     "{\n"
                     "  \"export_menu_order\": \"pdf,html\",\n"
                     "  \"export_menu_label_pdf\": \"My PDF\",\n"
                     "  \"export_dir\": \"%s\"\n"
                     "}\n", fwd);
            YAMD_CHECK_INT(io_write_bytes(cfg, body, strlen(body)), 1);
        }
        YAMD_CHECK_INT(io_write_bytes(kb,
                                      "{\n  \"export-pdf\": \"Ctrl+Alt+P\",\n"
                                      "  \"export-last\": \"Ctrl+Alt+L\"\n}\n",
                                      strlen("{\n  \"export-pdf\": \"Ctrl+Alt+P\",\n"
                                             "  \"export-last\": \"Ctrl+Alt+L\"\n}\n")),
                       1);
        YAMD_CHECK_INT(io_write_bytes(note, "hello export menu\n",
                                      strlen("hello export menu\n")), 1);
        ui = yamd_ui_create(1000, 700, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (!ui) {
            yamd_test_temp_cleanup(dir);
            return;
        }
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
        io_frame_n(&app, ui, 2);

        YAMD_CHECK_INT(app.settings.export_menu.order[0], YAMD_EXPORT_PDF);
        YAMD_CHECK_INT(app.settings.export_menu.shown[YAMD_EXPORT_IMAGE], 0);
        YAMD_CHECK_INT(app.shell.export_menu.order[0], YAMD_EXPORT_PDF);
        YAMD_CHECK_STR(yamd_export_menu_label(&app.shell.export_menu, YAMD_EXPORT_PDF),
                       "My PDF");
        YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc,
                                              YAMD_CMD_EXPORT_PDF));
        YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc,
                                                    YAMD_CMD_EXPORT_IMAGE));

        /* Preferences opens with a working copy of the saved export menu. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.order[0], YAMD_EXPORT_PDF);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.order[1], YAMD_EXPORT_HTML);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.shown[YAMD_EXPORT_IMAGE], 0);
        YAMD_CHECK_STR(app.shell.preferences_export_menu.label[YAMD_EXPORT_PDF], "My PDF");
        {
            cui_rect cr = io_pref_rect(ui, "Close");
            YAMD_CHECK(cr.w > 0.0f && cr.h > 0.0f);
            if (cr.w > 0.0f && cr.h > 0.0f)
                io_click_at(&app, ui, cr.x + cr.w * 0.5f, cr.y + cr.h * 0.5f);
        }
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.preferences_open);

        /* The real Export menu follows config order: PDF before HTML. */
        got = io_menu_pick(&app, ui, YAMD_CMD_MENU_EXPORT, 1);
        YAMD_CHECK_INT(got, YAMD_CMD_EXPORT_PDF);
        got = io_menu_pick(&app, ui, YAMD_CMD_MENU_EXPORT, 2);
        YAMD_CHECK_INT(got, YAMD_CMD_EXPORT_HTML);
        /* The Export dialog lists the same order and custom label. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 2);
        {
            cui_rect pr = io_export_rect(ui, "My PDF", 0);
            cui_rect hr = io_export_rect(ui, "HTML", 0);
            YAMD_CHECK(pr.w > 0.0f && pr.h > 0.0f);
            YAMD_CHECK(hr.w > 0.0f && hr.h > 0.0f);
            if (pr.w > 0.0f && hr.w > 0.0f) YAMD_CHECK(pr.y < hr.y);
        }
        YAMD_CHECK(io_export_click(&app, ui, "Close"));
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.export_dialog_open);

        /* Hidden item: the command refuses and opens no picker. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_IMAGE), 0);
        YAMD_CHECK_STR(app.message, "Export item is hidden");
        YAMD_CHECK_FALSE(app.shell.export_picker_open);

        /* export-pdf shortcut fires, then the command opens the PDF picker. */
        km = app.shell.keymap;
        hk = yamd_keymap_binding(&km, YAMD_CMD_EXPORT_PDF);
        YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_P);
        YAMD_CHECK_INT(hk.mods, YAMD_HOTKEY_MOD_PRIMARY | YAMD_HOTKEY_MOD_ALT);
        hk = yamd_keymap_binding(&km, YAMD_CMD_EXPORT_LAST);
        YAMD_CHECK_INT(hk.key, YAMD_HOTKEY_KEY_L);
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_P, true, CUI_MOD_PRIMARY | CUI_MOD_ALT);
        got = io_frame_cmd(&app, ui);
        cui_input_key(yamd_ui_ctx(ui), CUI_KEY_P, false, CUI_MOD_PRIMARY | CUI_MOD_ALT);
        (void)io_frame_cmd(&app, ui);
        YAMD_CHECK_INT(got, YAMD_CMD_EXPORT_PDF);
        YAMD_CHECK_INT(yamd_app_command(&app, got), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.export_picker_open);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_PDF);
        YAMD_CHECK_STR(app.shell.export_picker_name, "note.pdf");
        YAMD_CHECK_STR(app.shell.export_picker_start, fwd_out);
        /* Saving through the picker writes a PDF and remembers it as last. */
        YAMD_CHECK_INT(io_picker_save_title(&app, ui, "Export PDF", "menu-out.pdf"), 1);
        io_frame_n(&app, ui, 2);
        {
            char path[1300];
            snprintf(path, sizeof path, "%s/menu-out.pdf", outdir);
            pdf = io_read_bytes(path, &pdf_len);
            YAMD_CHECK(pdf != NULL && pdf_len > 100);
            if (pdf) YAMD_CHECK(strncmp(pdf, "%PDF-", 5) == 0);
            free(pdf);
        }
        YAMD_CHECK_INT(app.settings.export_opts.format, YAMD_EXPORT_PDF);
        YAMD_CHECK_STR(app.message, "Exported menu-out.pdf");

        /* export-last writes straight to the default export folder when the
         * target does not exist yet ... */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_LAST), 1);
        yamd_app_flush_export(&app);
        io_frame_n(&app, ui, 2);
        {
            char path[1300];
            snprintf(path, sizeof path, "%s/note.pdf", outdir);
            pdf = io_read_bytes(path, &pdf_len);
            YAMD_CHECK(pdf != NULL && pdf_len > 100);
            if (pdf) YAMD_CHECK(strncmp(pdf, "%PDF-", 5) == 0);
            free(pdf);
            YAMD_CHECK_STR(app.message, "Exported note.pdf");
        }
        /* ... and falls back to the picker when the target exists. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT_LAST), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.export_picker_open);
        YAMD_CHECK_STR(app.shell.export_picker_name, "note.pdf");
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 3);
        if (app.shell.export_picker_open) {
            io_key(ui, CUI_KEY_ESCAPE);
            io_frame_n(&app, ui, 3);
        }
        YAMD_CHECK_FALSE(app.shell.export_picker_open);
        app.doc.modified = 0;
        yamd_app_free(&app);

        /* 5. Preferences Export page edits order, visibility and label; Save
         * persists and updates the live menu. */
        YAMD_CHECK_INT(io_write_bytes(cfg, "{}\n", 3), 1);
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, note), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(yamd_export_menu_label(&app.shell.export_menu, YAMD_EXPORT_PDF), "PDF");
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        io_frame_n(&app, ui, 2);
        app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
        io_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.preferences_export_menu.shown[YAMD_EXPORT_PDF] == 1);
        YAMD_CHECK_STR(app.shell.preferences_export_menu.label[YAMD_EXPORT_PDF], "");
        /* A label with a control character is rejected on Save; nothing is
         * persisted and the dialog follows the normal error-close path. */
        snprintf(app.shell.preferences_export_menu.label[YAMD_EXPORT_PDF],
                 sizeof app.shell.preferences_export_menu.label[YAMD_EXPORT_PDF], "bad\nname");
        {
            cui_rect sr = io_pref_rect(ui, "Save");
            YAMD_CHECK(sr.w > 0.0f && sr.h > 0.0f);
            if (sr.w > 0.0f && sr.h > 0.0f)
                io_click_at(&app, ui, sr.x + sr.w * 0.5f, sr.y + sr.h * 0.5f);
        }
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.message, "Invalid export menu label");
        YAMD_CHECK_FALSE(app.shell.preferences_open);
        YAMD_CHECK_INT(app.settings.export_menu.shown[YAMD_EXPORT_PDF], 1);
        YAMD_CHECK_STR(yamd_export_menu_label(&app.shell.export_menu, YAMD_EXPORT_HTML), "HTML");
        /* Reopen: the working copy starts clean from the unchanged settings. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        io_frame_n(&app, ui, 2);
        app.shell.preferences_page = YAMD_PREF_PAGE_EXPORT;
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.shell.preferences_export_menu.label[YAMD_EXPORT_PDF], "");
        /* Row 0 is HTML: move it down below PDF. */
        YAMD_CHECK_INT(io_export_menu_click(&app, ui, YAMD_EXPORT_HTML, "Down", 0), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.order[0], YAMD_EXPORT_PDF);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.order[1], YAMD_EXPORT_HTML);
        /* Row 1 is HTML: give it a custom label. */
        YAMD_CHECK_INT(io_export_menu_input(&app, ui, YAMD_EXPORT_HTML, "Web Page"), 1);
        YAMD_CHECK_STR(app.shell.preferences_export_menu.label[YAMD_EXPORT_HTML], "Web Page");
        /* Row 0 is PDF: remove it from the menu. */
        YAMD_CHECK_INT(io_export_menu_click(&app, ui, YAMD_EXPORT_PDF, "Show", 0xC0EC0001u), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.preferences_export_menu.shown[YAMD_EXPORT_PDF], 0);
        YAMD_CHECK(io_export_menu_rect(ui, YAMD_EXPORT_PDF, "label", 0).w > 0.0f);
        {
            cui_rect sr = io_pref_rect(ui, "Save");
            YAMD_CHECK(sr.w > 0.0f && sr.h > 0.0f);
            if (sr.w > 0.0f && sr.h > 0.0f)
                io_click_at(&app, ui, sr.x + sr.w * 0.5f, sr.y + sr.h * 0.5f);
        }
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(app.message, "Preferences saved");
        YAMD_CHECK_FALSE(app.shell.preferences_open);
        YAMD_CHECK_INT(app.settings.export_menu.shown[YAMD_EXPORT_PDF], 0);
        YAMD_CHECK_INT(app.settings.export_menu.shown[YAMD_EXPORT_HTML], 1);
        YAMD_CHECK_STR(yamd_export_menu_label(&app.settings.export_menu, YAMD_EXPORT_HTML),
                       "Web Page");
        YAMD_CHECK_STR(yamd_export_menu_label(&app.shell.export_menu, YAMD_EXPORT_HTML),
                       "Web Page");
        YAMD_CHECK_INT(yamd_export_menu_order_string(&app.settings.export_menu, order,
                                                     sizeof order),
                       1);
        YAMD_CHECK_STR(order, "html,image,docx,odt,rtf,epub,latex,mediawiki");
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_INT(loaded.export_menu.shown[YAMD_EXPORT_PDF], 0);
        YAMD_CHECK_STR(yamd_export_menu_label(&loaded.export_menu, YAMD_EXPORT_HTML),
                       "Web Page");
        YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc,
                                                    YAMD_CMD_EXPORT_PDF));
        YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc,
                                              YAMD_CMD_EXPORT_HTML));

        /* The Export dialog lists only shown items, in menu order and with
         * custom labels; removed HTML is gone although it was last used. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.export_dialog_open);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
        YAMD_CHECK(io_export_rect(ui, "Web Page", 0).w > 0.0f);
        YAMD_CHECK(io_export_rect(ui, "Image", 0).w > 0.0f);
        YAMD_CHECK(io_export_rect(ui, "PDF", 0).w <= 0.0f);
        /* Re-open after hiding HTML too: dialog starts on the first shown. */
        YAMD_CHECK(io_export_click(&app, ui, "Web Page"));
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_HTML);
        YAMD_CHECK(io_export_click(&app, ui, "Close"));
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.export_dialog_open);
        app.settings.export_menu.shown[YAMD_EXPORT_HTML] = 0;
        app.settings.export_opts.format = YAMD_EXPORT_HTML;
        yamd_shell_set_export_menu(&app.shell, &app.settings.export_menu);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_IMAGE);
        YAMD_CHECK(io_export_click(&app, ui, "Close"));
        io_frame_n(&app, ui, 2);

        /* 6. The real Export menu reflects order, removal and labels: after
         * PDF and HTML are removed the second item (after Export with last
         * settings and the separator) is Image. */
        got = io_menu_pick(&app, ui, YAMD_CMD_MENU_EXPORT, 1);
        YAMD_CHECK_INT(got, YAMD_CMD_EXPORT_IMAGE);
        got = io_menu_pick(&app, ui, YAMD_CMD_MENU_EXPORT, 2);
        YAMD_CHECK_INT(got, YAMD_CMD_EXPORT_DOCX);
        /* command opens the picker for the chosen format and then writes it */
        rc = yamd_app_command(&app, got);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(rc, 1);
        YAMD_CHECK(app.shell.export_picker_open);
        YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_DOCX);
        YAMD_CHECK_STR(app.shell.export_picker_name, "note.docx");
        io_key(ui, CUI_KEY_ESCAPE);
        io_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.export_picker_open);

        app.doc.modified = 0;
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }

    yamd_test_temp_cleanup(dir);
}

/* Build a minimal synthetic PNG header carrying the given pixel dimensions
 * (the shared loader sniffs signature + IHDR and package exporters store the
 * bytes verbatim, so byte-identical round-trip assertions apply). */
static size_t img_embed_png(unsigned char *buf, unsigned w, unsigned h, unsigned char tag) {
    static const unsigned char sig[24] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
                                          0x00, 0x00, 0x00, 0x0D, 'I', 'H', 'D', 'R',
                                          0, 0, 0, 0, 0, 0, 0, 0};
    size_t i;
    memcpy(buf, sig, sizeof sig);
    buf[16] = (unsigned char)(w >> 24);
    buf[17] = (unsigned char)(w >> 16);
    buf[18] = (unsigned char)(w >> 8);
    buf[19] = (unsigned char)w;
    buf[20] = (unsigned char)(h >> 24);
    buf[21] = (unsigned char)(h >> 16);
    buf[22] = (unsigned char)(h >> 8);
    buf[23] = (unsigned char)h;
    for (i = 24; i < 40; i++) buf[i] = (unsigned char)(tag + (unsigned char)i);
    return 40;
}

static int img_embed_count_prefix(const io_zip *z, const char *prefix) {
    int i, n = 0;
    size_t plen = strlen(prefix);
    for (i = 0; i < z->count; i++)
        if (strncmp(z->entries[i].name, prefix, plen) == 0) n++;
    return n;
}

static void img_embed_fixture(char dir[1024], unsigned char p1[40], size_t *p1n,
                              unsigned char p2[40], size_t *p2n, int *ok) {
    static char s_dir[1024];
    char path[1100];
    if (!s_dir[0]) {
        YAMD_CHECK_INT(yamd_test_temp_dir(s_dir, sizeof s_dir), 0);
        if (!s_dir[0]) return;
    }
    memcpy(dir, s_dir, strlen(s_dir) + 1);
    *p1n = img_embed_png(p1, 4, 3, 0x10);
    *p2n = img_embed_png(p2, 6, 5, 0x40);
    snprintf(path, sizeof path, "%s/pic.png", dir);
    YAMD_CHECK_INT(io_write_bytes(path, p1, *p1n), 1);
    snprintf(path, sizeof path, "%s/my pic.png", dir);
    YAMD_CHECK_INT(io_write_bytes(path, p2, *p2n), 1);
    *ok = 1;
}

static const char k_img_embed_md[] =
    "![first](pic.png)\n\n"
    "![again](pic.png)\n\n"
    "![second](my%20pic.png)\n\n"
    "![missing](nope.png)\n\n"
    "![remote](https://example.com/r.png)\n";

static void case_docx_embed_local_images(void) {
    char dir[1024], path[1100], err[256];
    unsigned char p1[40], p2[40], *out = NULL, *legacy = NULL;
    size_t p1n = 0, p2n = 0, out_len = 0, legacy_len = 0;
    int ok = 0;
    io_zip z, legacy_z;

    img_embed_fixture(dir, p1, &p1n, p2, &p2n, &ok);
    if (!ok) return;
    YAMD_CHECK_INT(yamd_export_docx_in_dir(k_img_embed_md, strlen(k_img_embed_md), 0, dir,
                                           &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && out_len > 0);
    YAMD_CHECK_INT(io_zip_load(&z, out, out_len), 1);

    const io_zip_entry *e1 = io_zip_find(&z, "word/media/image1.png");
    const io_zip_entry *e2 = io_zip_find(&z, "word/media/image2.png");
    YAMD_CHECK(e1 != NULL && e1->size == p1n && memcmp(e1->data, p1, p1n) == 0);
    YAMD_CHECK(e2 != NULL && e2->size == p2n && memcmp(e2->data, p2, p2n) == 0);
    YAMD_CHECK_INT(img_embed_count_prefix(&z, "word/media/"), 2);

    YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "<w:drawing>"), 3);
    YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "r:embed=\"rIdImg1\""), 2);
    YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "r:embed=\"rIdImg2\""), 1);
    YAMD_CHECK(io_zip_has(&z, "word/document.xml", "cx=\"38100\""));
    YAMD_CHECK(io_zip_has(&z, "word/document.xml", "cy=\"28575\""));
    YAMD_CHECK_INT(io_zip_count(&z, "word/document.xml", "INCLUDEPICTURE"), 2);
    YAMD_CHECK(io_zip_has(&z, "word/document.xml", "nope.png"));

    YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels", "Id=\"rIdImg1\""));
    YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels", "Target=\"media/image1.png\""));
    YAMD_CHECK(io_zip_has(&z, "word/_rels/document.xml.rels", "Id=\"rIdImg2\""));
    YAMD_CHECK_INT(io_zip_count(&z, "word/_rels/document.xml.rels", "TargetMode=\"External\""), 0);
    YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "Extension=\"png\""));
    YAMD_CHECK(io_zip_has(&z, "[Content_Types].xml", "image/png"));

    YAMD_CHECK_INT(yamd_export_docx(k_img_embed_md, strlen(k_img_embed_md), 0, &legacy, &legacy_len,
                                    err, sizeof err), 1);
    YAMD_CHECK_INT(io_zip_load(&legacy_z, legacy, legacy_len), 1);
    YAMD_CHECK(io_zip_find(&legacy_z, "word/media/image1.png") == NULL);
    YAMD_CHECK(io_zip_has(&legacy_z, "word/document.xml", "INCLUDEPICTURE"));

    snprintf(path, sizeof path, "%s/out-embed.docx", dir);
    YAMD_CHECK_INT(yamd_export_docx_in_dir_file(k_img_embed_md, strlen(k_img_embed_md), 0, dir,
                                                path, err, sizeof err), 1);

    free(out);
    free(legacy);
}

static void case_epub_embed_local_images(void) {
    char dir[1024], err[256];
    unsigned char p1[40], p2[40], *out = NULL, *legacy = NULL;
    size_t p1n = 0, p2n = 0, out_len = 0, legacy_len = 0;
    int ok = 0;
    io_zip z, legacy_z;

    img_embed_fixture(dir, p1, &p1n, p2, &p2n, &ok);
    if (!ok) return;
    YAMD_CHECK_INT(yamd_export_epub_in_dir(k_img_embed_md, strlen(k_img_embed_md), 0, dir,
                                           &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && out_len > 0);
    YAMD_CHECK_INT(io_zip_load(&z, out, out_len), 1);

    const io_zip_entry *e1 = io_zip_find(&z, "OEBPS/images/image1.png");
    const io_zip_entry *e2 = io_zip_find(&z, "OEBPS/images/image2.png");
    YAMD_CHECK(e1 != NULL && e1->size == p1n && memcmp(e1->data, p1, p1n) == 0);
    YAMD_CHECK(e2 != NULL && e2->size == p2n && memcmp(e2->data, p2, p2n) == 0);
    YAMD_CHECK_INT(img_embed_count_prefix(&z, "OEBPS/images/"), 2);

    YAMD_CHECK_INT(io_zip_count(&z, "OEBPS/chapter1.xhtml", "src=\"images/image1.png\""), 2);
    YAMD_CHECK_INT(io_zip_count(&z, "OEBPS/chapter1.xhtml", "src=\"images/image2.png\""), 1);
    YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "alt=\"first\""));
    YAMD_CHECK_FALSE(io_zip_has(&z, "OEBPS/chapter1.xhtml", "src=\"pic.png\""));
    YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "src=\"nope.png\""));
    YAMD_CHECK(io_zip_has(&z, "OEBPS/chapter1.xhtml", "src=\"https://example.com/r.png\""));

    YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "href=\"images/image1.png\""));
    YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "href=\"images/image2.png\""));
    YAMD_CHECK_INT(io_zip_count(&z, "OEBPS/content.opf", "media-type=\"image/png\""), 2);
    YAMD_CHECK(io_zip_has(&z, "OEBPS/content.opf", "id=\"img1\""));

    YAMD_CHECK_INT(yamd_export_epub(k_img_embed_md, strlen(k_img_embed_md), 0, &legacy, &legacy_len,
                                    err, sizeof err), 1);
    YAMD_CHECK_INT(io_zip_load(&legacy_z, legacy, legacy_len), 1);
    YAMD_CHECK(io_zip_find(&legacy_z, "OEBPS/images/image1.png") == NULL);
    YAMD_CHECK(io_zip_has(&legacy_z, "OEBPS/chapter1.xhtml", "src=\"pic.png\""));

    free(out);
    free(legacy);
}

static void case_odt_pack_local_images(void) {
    char dir[1024], err[256];
    unsigned char p1[40], p2[40], *out = NULL, *legacy = NULL;
    size_t p1n = 0, p2n = 0, out_len = 0, legacy_len = 0;
    int ok = 0;
    io_zip z, legacy_z;

    img_embed_fixture(dir, p1, &p1n, p2, &p2n, &ok);
    if (!ok) return;
    YAMD_CHECK_INT(yamd_export_odt_in_dir(k_img_embed_md, strlen(k_img_embed_md), 0, dir,
                                          &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK(out != NULL && out_len > 0);
    YAMD_CHECK_INT(io_zip_load(&z, out, out_len), 1);

    const io_zip_entry *e1 = io_zip_find(&z, "Pictures/image1.png");
    const io_zip_entry *e2 = io_zip_find(&z, "Pictures/image2.png");
    YAMD_CHECK(e1 != NULL && e1->size == p1n && memcmp(e1->data, p1, p1n) == 0);
    YAMD_CHECK(e2 != NULL && e2->size == p2n && memcmp(e2->data, p2, p2n) == 0);
    YAMD_CHECK_INT(img_embed_count_prefix(&z, "Pictures/"), 2);

    YAMD_CHECK_INT(io_zip_count(&z, "content.xml", "xlink:href=\"Pictures/image1.png\""), 2);
    YAMD_CHECK_INT(io_zip_count(&z, "content.xml", "xlink:href=\"Pictures/image2.png\""), 1);
    YAMD_CHECK_FALSE(io_zip_has(&z, "content.xml", "xlink:href=\"pic.png\""));
    YAMD_CHECK(io_zip_has(&z, "content.xml", "xlink:href=\"nope.png\""));

    YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml",
                          "manifest:full-path=\"Pictures/image1.png\" manifest:media-type=\"image/png\""));
    YAMD_CHECK(io_zip_has(&z, "META-INF/manifest.xml",
                          "manifest:full-path=\"Pictures/image2.png\" manifest:media-type=\"image/png\""));

    YAMD_CHECK_INT(yamd_export_odt(k_img_embed_md, strlen(k_img_embed_md), 0, &legacy, &legacy_len,
                                   err, sizeof err), 1);
    YAMD_CHECK_INT(io_zip_load(&legacy_z, legacy, legacy_len), 1);
    YAMD_CHECK(io_zip_find(&legacy_z, "Pictures/image1.png") == NULL);
    YAMD_CHECK(io_zip_has(&legacy_z, "content.xml", "xlink:href=\"pic.png\""));

    free(out);
    free(legacy);
}

/* SA regression (import_mediawiki.c): passing text == NULL with len > 0 used
 * to run mw_preprocess on the 1-byte literal "" for len bytes. */
static void case_import_mediawiki_null_guard(void) {
    char err[128] = {0};
    char *out = NULL;
    size_t out_len = 99;
    YAMD_CHECK_INT(yamd_import_mediawiki_to_markdown(NULL, 16, &out, &out_len, err, sizeof err), 0);
    out = NULL;
    out_len = 0;
    YAMD_CHECK_INT(yamd_import_mediawiki_to_markdown(NULL, 0, &out, &out_len, err, sizeof err), 1);
    YAMD_CHECK_INT(out_len, 0);
    free(out);
}

/* SA regression (import_docx.c): bold+italic+strike+highlight+subscript writes
 * 8 visible delimiter bytes + NUL into what used to be char open[8]/close[8]. */
static void case_import_docx_five_styles(void) {
    static const char k_doc_xml[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:body><w:p><w:r><w:rPr><w:b/><w:i/><w:strike/>"
        "<w:highlight w:val=\"yellow\"/><w:vertAlign w:val=\"subscript\"/></w:rPr>"
        "<w:t>x</w:t></w:r></w:p><w:sectPr/></w:body></w:document>";
    yamd_zip *zip = yamd_zip_create();
    unsigned char *bytes = NULL;
    size_t bytes_len = 0;
    char err[128] = {0}, *out = NULL;
    size_t out_len = 0;
    YAMD_CHECK(zip != NULL);
    if (!zip) return;
    YAMD_CHECK_INT(yamd_zip_add(zip, "word/document.xml", k_doc_xml, strlen(k_doc_xml)), 1);
    YAMD_CHECK_INT(yamd_zip_finish(zip, &bytes, &bytes_len), 1);
    if (bytes) {
        YAMD_CHECK_INT(yamd_import_docx_to_markdown(bytes, bytes_len, &out, &out_len, err, sizeof err), 1);
        YAMD_CHECK(out != NULL);
        if (out) YAMD_CHECK(strstr(out, "***~~==~x~~***==~") != NULL);
    }
    free(out);
    free(bytes);
    yamd_zip_free(zip);
}

static const yamd_test_case k_cases[] = {
    { "TC-IO-001", "HTML 导出：全部块类型、文档壳、主题 CSS、大纲侧栏、head/body 附加、严格模式与图片内嵌/相对路径、原子写文件", 1,
      case_html_export },
    { "TC-IO-002", "HTML 导出安全：文本与原始 HTML 转义、脚本不进入输出、危险链接/图片协议置 #、标题与大纲转义", 1,
      case_html_escape },
    { "TC-IO-015", "File > Export 菜单命令：Export... 行、导出对话框、HTML 保存选择器、Esc 取消、覆盖确认、只读可导出、未命名默认 Untitled.html 与写入结果", 3,
      case_export_command },
    { "TC-IO-016", "多格式导出对话框：九种格式全部可用、HTML 选项（主题 CSS/大纲/内嵌图片/严格模式/多行 head 与 body 附加/按格式主题）、上次设置记忆与重启、按上次设置直接导出、取消不改设置、浅深主题选择", 3,
      case_export_dialog },
    { "TC-IO-012", "外部命令导出：命令模板 {input}/{output}/{dir} 引用与引号、真实命令参数与输出文件采用、失败/缺输出/超时/取消不留残缺、Preferences 配置与换行拒绝、首次确认与记忆、后续免确认、运行器替身与未配置提示", 5,
      case_external_command },
    { "TC-IO-013", "后台导出进度与取消：状态栏进度与 Cancel export、运行中拒绝再次导出、门控取消与状态栏取消不留残缺目标、失败异步报错", 3,
      case_export_background },
    { "TC-IO-017", "默认导出目录与按上次设置直接导出：Preferences Export 页预填/丢弃/保存/非法拒绝、选择器起始目录、直接写目标文件、已存在回退覆盖确认、未命名文档", 3,
      case_export_dir_pref },
    { "TC-IO-018", "Front Matter 导出设置：格式/主题/开关/附加片段覆盖对话框默认与导出结果、非法值忽略、按上次设置与直接导出应用且不写回配置、不可用格式拒绝", 3,
      case_export_front_matter },
    { "TC-IO-003", "PDF 结构：头部/xref/对象偏移/trailer、纸张与页边距、自定义尺寸、元数据、Type0 嵌入字体与 ToUnicode、原子写文件与取消", 1,
      case_pdf_structure },
    { "TC-IO-004", "PDF 文本：嵌入 TrueType 字体的 ToUnicode 反解文字与原文一致，无字体链时 Helvetica ASCII 文本", 1,
      case_pdf_text },
    { "TC-IO-005", "PDF 分页：长文档按行分页、页眉页脚变量（标题/页码/总页数）、一级标题前分页选项与 h2 不分页", 1,
      case_pdf_pagination },
    { "TC-IO-006", "PDF 附加内容：本地 PNG 作为图片 XObject、缺失图片回退替代文字、外链 URI 与内部锚点注释、危险协议丢弃、书签大纲与元数据", 1,
      case_pdf_extras },
    { "TC-IO-019", "PDF 导出对话框：PDF 选项控件与默认值、纸张/边距/分页/书签/页眉页脚/元数据、PDF 选择器与导出文件、上次设置直接导出、非法选项失败与 Front Matter 覆盖", 3,
      case_export_pdf_dialog },
    { "TC-IO-007", "图片导出：默认 640px PNG 与屏幕像素一致（含本地图片）、宽度/字号/质量/深色/主题文件/严格模式、非法选项、取消与原子写文件", 4,
      case_image_export },
    { "TC-IO-020", "图片导出对话框：Image 选项控件与默认值、PNG 选择器与导出文件、主题与深色、上次设置直接导出、Front Matter 覆盖", 3,
      case_export_image_dialog },
    { "TC-IO-021", "PDF 公式与图表：公式文本与分式线、流程图节点/边框/标签与箭头、时序图参与者/生命线/消息、非法公式回退代码块、深色主题颜色", 1,
      case_pdf_math_diagrams },
    { "TC-IO-022", "HTML 导出公式与图表：内联 SVG（公式文本/分式线、流程图节点与箭头、时序图生命线与消息）、精确主题色与字体栈、边标签与自消息、非法公式回退源码、标签转义", 1,
      case_html_visual_svg },
    { "TC-IO-023", "LaTeX 导出：标题/段落/转义/强调/代码/链接图片/公式/脚注/引用/提示/列表/代码块/图表/表格/分隔线/HTML 注释/TOC/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_latex },
    { "TC-IO-024", "RTF 导出：字体/颜色表、Unicode 转义、段落/标题/行内格式/字段链接图片/脚注/列表/引用提示/代码与图表/表格/分隔线/TOC/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_rtf },
    { "TC-IO-025", "MediaWiki 导出：维基标记与 HTML 转义、标题/行内格式/链接文件/公式/脚注/列表/引用提示/代码与图表/表格/分隔线/TOC/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_mediawiki },
    { "TC-IO-025-MWLIST", "MediaWiki 列表连续性：嵌套列表后不加空行拆断外层列表，顶层列表结束保留单个空行分隔", 1,
      case_export_mediawiki_list_continuity },
    { "TC-IO-026", "DOCX 导出：OOXML 包结构、WordprocessingML 标题/行内格式/链接字段/图片字段/脚注/列表与编号/引用提示/代码公式图表/表格/分隔线/TOC/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_docx },
    { "TC-IO-027", "ODT 导出：ODF 包结构、mimetype 首位、manifest/styles/meta、标题/行内格式/链接图片框/脚注/列表与起始样式/引用提示/预格式化代码公式图表/表格/分隔线/TOC/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_odt },
    { "TC-IO-028", "ePub 导出：EPUB 3 包结构、mimetype 首位、container/OPF/nav/NCX/CSS、按一级标题分章 XHTML、行内格式/链接图片/脚注/列表/引用提示/代码公式图表/表格/分隔线/严格模式与对话框、选择器、后台写盘、记忆", 3,
      case_export_epub },
    { "TC-IO-029", "HTML 导入：标题/段落/行内格式/链接图片/列表嵌套与起始/引用/代码围栏/对齐表格/分隔线/实体解码/跳过脚本样式注释与危险链接", 1,
      case_import_html },
    { "TC-IO-030", "LaTeX 导入：文档体/标题/转义/行内格式/链接图片公式/硬换行/脚注/引用/列表起始/verbatim/行间公式/表格/分隔线/注释跳过", 1,
      case_import_latex },
    { "TC-IO-031", "OPML 导入：标题 H1、嵌套 outline 列表、htmlUrl/xmlUrl 链接与 feed、_note 续行、实体解码与不安全 URL 回退、非法拒绝", 1,
      case_import_opml },
    { "TC-IO-032", "DOCX 导入：OOXML 关系/超链接/图片字段/脚注/编号起始/表格/代码公式图表/严格内容/压缩包解压与非法包拒绝", 1,
      case_import_docx },
    { "TC-IO-033", "ePub 导入：container/OPF spine 读取、相对路径章节、XHTML 转 Markdown、自定义 OPF 路径与非法包拒绝", 1,
      case_import_epub },
    { "TC-IO-034", "导入集成与解压：ZIP 读取/CRC、fix 与 dynamic DEFLATE、文件分派、HTML 直接打开与新建标签导入、坏文件不建标签", 3,
      case_import_files_app },
    { "TC-IO-035", "reStructuredText 导入：上/下划线标题、行内强调/角色/链接/目标/脚注、嵌套列表、指令（code-block/math/note/image）、字面块、分隔线与注释", 1,
      case_import_rst },
    { "TC-IO-036", "Org 导入：标题/抽屉与元数据、行内强调/代码/链接图片/上下标、脚注、嵌套与任务列表、有序列表、src/quote/comment 块、表格与分隔线", 1,
      case_import_org },
    { "TC-IO-037", "MediaWiki 导入：注释模板剥离、标题、引用强调、行内标签/公式/代码、内链外链图片、命名引用、嵌套列表、wikitable 对齐、pre/blockquote 块、TOC 与分类跳过", 1,
      case_import_mediawiki },
    { "TC-IO-038", "DokuWiki 导入：标题、行内强调/代码/链接媒体/脚注/标签、嵌套列表、code/html 块、引用、表格与分隔线", 1,
      case_import_dokuwiki },
    { "TC-IO-039", "Textile 导入：带属性标题、行内强调/cite/上下标/代码/链接图片、脚注引用与定义、嵌套列表、表头表格、bc/bq/notextile 与分隔线", 1,
      case_import_textile },
    { "TC-IO-040", "图片导出选区范围：选区按整行解析并像素级裁剪到选区边界（输出宽度缩小、高度小于整篇），应用自动裁剪，未裁剪模式仍宽 640，整篇导出仍可用", 4,
      case_image_selection_export },
    { "TC-IO-041", "PDF 内容流压缩：大页面内容流 FlateDecode 压缩、测试助手解压仍可检索文本与操作符、原始流不含明文、显著减小输出", 1,
      case_pdf_compression },
    { "TC-IO-042", "图片分片导出：max_height 校验、单页与单图逐字节一致、多片逐行拼回整图相等（PNG/JPEG）、页路径编号、应用长文档写 tall-1/tall-2 并报数量", 4,
      case_image_slices },
    { "TC-IO-043", "选区像素级裁剪：裁剪到选中字形包围盒加内边距并与未裁剪整行渲染对应区域逐像素一致、部分选区更窄、隐藏标记回退整行、无范围忽略裁剪", 1,
      case_image_selection_crop },
    { "TC-IO-044", "可见范围导出：视图可见块源范围随滚动变化、File > Export visible range 命令与对话框标志、HTML/图片仅含可见块、后续普通导出恢复整篇、Esc/Close 清除标志", 4,
      case_export_visible_range },
    { "TC-IO-045", "自定义导出菜单：格式项顺序/可见性/标签与配置读写、非法标签回退、export-* 与 export-last 命令及快捷键、隐藏项拒绝、按上次设置直接导出、偏好 Export 页编辑保存、对话框与真实 Export 菜单随配置变化", 5,
      case_export_menu },
    { "TC-IO-026-IMG", "DOCX 本地图片内嵌：base_dir 解析图片到 word/media、DrawingML r:embed、按 URL 去重、Content_Types/rels 内部关系、远端/缺失回退 INCLUDEPICTURE，旧接口不变", 5,
      case_docx_embed_local_images },
    { "TC-IO-028-IMG", "ePub 本地图片内嵌：base_dir 解析图片打包到 OEBPS/images 并写入 OPF manifest、同图去重引用、远端/缺失回退原 src，旧接口不变", 5,
      case_epub_embed_local_images },
    { "TC-IO-027-IMG", "ODT 本地图片打包：base_dir 解析图片打包到 Pictures/ 并声明进 manifest、content.xml 包内引用，远端/缺失回退原 href，旧接口不变", 5,
      case_odt_pack_local_images },
    { "TC-IO-MW-NULL", "MediaWiki 导入边界：NULL 指针配非零长度拒绝且不读空字面量越界，NULL+0 空文档正常返回", 1,
      case_import_mediawiki_null_guard },
    { "TC-IO-DOCX-STYLE5", "DOCX 导入行内样式叠加：粗斜体+删除线+高亮+下标五重叠加不溢出栈缓冲且标记完整", 1,
      case_import_docx_five_styles }
};

const yamd_test_suite yamd_suite_io = { "io", k_cases,
                                        (int)(sizeof k_cases / sizeof k_cases[0]) };
