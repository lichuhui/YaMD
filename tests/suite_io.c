/* Import/export cases (docs/06 §6.5.10): TC-IO-001 HTML export covers every
 * block type, the complete document shell, optional theme CSS, outline,
 * head/body additions and image embedding; TC-IO-002 proves document content
 * is escaped and never becomes executable, unsafe URL schemes are neutralised,
 * and the file writer is atomic. */
#include "test.h"

#include "core/md.h"
#include "service/file.h"
#include "service/image_manage.h"
#include "service/io.h"
#include "service/theme.h"
#include "shell/app.h"
#include "support/clock.h"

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

/* Types `name` into the export save picker, presses Enter and waits for the
 * background export result. */
static int io_picker_save(yamd_app *app, yamd_ui *ui, const char *name) {
    if (!io_picker_enter(app, ui, name)) return 0;
    yamd_app_flush_export(app);
    io_frame_n(app, ui, 2);
    return 1;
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
 * Left side lists every export format; only HTML is available, other formats
 * show a note and disable Export. HTML options (theme CSS, outline, embedded
 * images, strict GFM, extra head/body) reach the exported file; the active
 * theme's cascade files follow light/dark mode; the last successful export is
 * saved to config.jsonc and restored by the dialog and after a restart;
 * "Export with last settings" ignores the dialog's edits; cancelling the
 * picker does not remember the options; unavailable formats are refused by
 * the app. */
static void case_export_dialog(void) {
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
            YAMD_CHECK_INT(yamd_export_format_available(i), i == YAMD_EXPORT_HTML ? 1 : 0);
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
     * disabled; HTML comes back. */
    for (i = 1; i < YAMD_EXPORT_FORMAT_COUNT; i++) {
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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

    /* Unavailable formats are refused by the app's pending request path and
     * by the direct export helper. */
    app.shell.export_dialog_open = false;
    app.shell.export_work.format = YAMD_EXPORT_PDF;
    app.shell.export_request_pending = 1;
    io_frame(&app, ui);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "PDF export is not available yet");
    app.shell.export_work.format = -1;
    app.shell.export_request_pending = 1;
    io_frame(&app, ui);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "This export is not available yet");
    app.shell.export_work.format = YAMD_EXPORT_HTML;
    app.settings.export_opts.format = YAMD_EXPORT_PDF;
    YAMD_CHECK_INT(yamd_app_export_html(&app, out1), 0);
    YAMD_CHECK_STR(app.message, "PDF export is not available yet");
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
    snprintf(app.settings.export_dir, sizeof app.settings.export_dir, "%s/no_such_dir", dir);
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
    snprintf(app.workspace.root, sizeof app.workspace.root, "%s", docs);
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
    snprintf(app.settings.export_dir, sizeof app.settings.export_dir, "%s", outdir);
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
 * them back to config.jsonc. An unavailable format from front matter keeps
 * Export disabled and is refused. */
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
    static const char *const k_pdf = "---\nyamd-export-format: pdf\n---\n\nBody.\n";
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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

    /* Front matter asking for an unavailable format: the dialog selects it,
     * Export is disabled, and Export with last settings reports the refusal. */
    YAMD_CHECK(yamd_doc_set_text(&app.doc, k_pdf, strlen(k_pdf)));
    app.doc.caret = app.doc.anchor = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK_INT(app.shell.export_work.format, YAMD_EXPORT_PDF);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(io_export_click(&app, ui, "Export"));
    io_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.export_dialog_open);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK(io_export_click(&app, ui, "Export with last settings"));
    io_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.message, "PDF export is not available yet");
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

static const yamd_test_case k_cases[] = {
    { "TC-IO-001", "HTML 导出：全部块类型、文档壳、主题 CSS、大纲侧栏、head/body 附加、严格模式与图片内嵌/相对路径、原子写文件", 1,
      case_html_export },
    { "TC-IO-002", "HTML 导出安全：文本与原始 HTML 转义、脚本不进入输出、危险链接/图片协议置 #、标题与大纲转义", 1,
      case_html_escape },
    { "TC-IO-015", "File > Export 菜单命令：Export... 行、导出对话框、HTML 保存选择器、Esc 取消、覆盖确认、只读可导出、未命名默认 Untitled.html 与写入结果", 3,
      case_export_command },
    { "TC-IO-016", "多格式导出对话框：格式列表与不可用格式禁用导出、HTML 选项（主题 CSS/大纲/内嵌图片/严格模式/多行 head 与 body 附加/按格式主题）、上次设置记忆与重启、按上次设置直接导出、取消不改设置、浅深主题选择", 3,
      case_export_dialog },
    { "TC-IO-013", "后台导出进度与取消：状态栏进度与 Cancel export、运行中拒绝再次导出、门控取消与状态栏取消不留残缺目标、失败异步报错", 3,
      case_export_background },
    { "TC-IO-017", "默认导出目录与按上次设置直接导出：Preferences Export 页预填/丢弃/保存/非法拒绝、选择器起始目录、直接写目标文件、已存在回退覆盖确认、未命名文档", 3,
      case_export_dir_pref },
    { "TC-IO-018", "Front Matter 导出设置：格式/主题/开关/附加片段覆盖对话框默认与导出结果、非法值忽略、按上次设置与直接导出应用且不写回配置、不可用格式拒绝", 3,
      case_export_front_matter }
};

const yamd_test_suite yamd_suite_io = { "io", k_cases,
                                        (int)(sizeof k_cases / sizeof k_cases[0]) };
