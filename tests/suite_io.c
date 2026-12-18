/* Import/export cases (docs/06 §6.5.10): TC-IO-001 HTML export covers every
 * block type, the complete document shell, optional theme CSS, outline,
 * head/body additions and image embedding; TC-IO-002 proves document content
 * is escaped and never becomes executable, unsafe URL schemes are neutralised,
 * and the file writer is atomic. */
#include "test.h"

#include "core/md.h"
#include "service/file.h"
#include "service/io.h"
#include "shell/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * (label Export..., name export, always available), opens the HTML save
 * picker with a sibling .html default name, Esc cancels without writing, the
 * chosen file receives the exported HTML without touching the document, an
 * existing target asks for Replace first, export works in read-only mode, and
 * an untitled document defaults to Untitled.html. */
static void case_export_command(void) {
    char dir[1024], note[1100], cfg[1100], out[1100], bad[1100];
    static const char *const k_note = "# Exported Title\n\nHello **world**.\n";
    const yamd_cmd_entry *entry;
    yamd_app app;
    yamd_ui *ui;
    cui_rect r;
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

    /* Command opens the picker with the sibling HTML name; nothing is edited. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_start, dir);
    YAMD_CHECK_STR(app.shell.export_picker_name, "note.html");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), k_note);
    YAMD_CHECK_STR(app.doc.path, note);
    YAMD_CHECK_INT(app.doc.modified, 0);
    /* A second Export while the picker is open is refused. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 0);
    YAMD_CHECK(app.shell.export_picker_open);
    io_frame_n(&app, ui, 3);
    r = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK_FALSE(io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0).w > 0.0f);
    /* Esc cancels: the dialog closes and no file is created. */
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
    r = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(&app, ui);
    io_release_mods(ui);
    cui_input_text(yamd_ui_ctx(ui), "out.html");
    io_frame_n(&app, ui, 2);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(&app, ui, 4);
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
    r = io_picker_rect(ui, "export-picker", "Export HTML", "name", 0);
    io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 1);
    io_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    io_frame(&app, ui);
    io_release_mods(ui);
    cui_input_text(yamd_ui_ctx(ui), "out.html");
    io_frame_n(&app, ui, 2);
    io_key(ui, CUI_KEY_ENTER);
    io_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.export_picker_open);
    {
        char *still = io_read_bytes(out, NULL);
        YAMD_CHECK(still != NULL);
        if (still) YAMD_CHECK_STR(still, "OLD");
        free(still);
    }
    r = io_picker_rect(ui, "export-picker", "Export HTML", "Replace", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    io_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    io_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.export_picker_open);
    html = io_read_bytes(out, NULL);
    YAMD_CHECK(html != NULL);
    if (html) YAMD_CHECK(io_has(html, "<title>note</title>"));
    free(html);

    /* Read-only documents can still be exported (the command does not edit). */
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_EXPORT), 1);
    YAMD_CHECK(app.shell.export_picker_open);
    io_frame_n(&app, ui, 2);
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
    YAMD_CHECK(app.shell.export_picker_open);
    YAMD_CHECK_STR(app.shell.export_picker_name, "Untitled.html");
    io_frame_n(&app, ui, 2);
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

static const yamd_test_case k_cases[] = {
    { "TC-IO-001", "HTML 导出：全部块类型、文档壳、主题 CSS、大纲侧栏、head/body 附加、严格模式与图片内嵌/相对路径、原子写文件", 1,
      case_html_export },
    { "TC-IO-002", "HTML 导出安全：文本与原始 HTML 转义、脚本不进入输出、危险链接/图片协议置 #、标题与大纲转义", 1,
      case_html_escape },
    { "TC-IO-015", "File > Export 菜单命令：Export... 行、HTML 保存选择器、Esc 取消、覆盖确认、只读可导出、未命名默认 Untitled.html 与写入结果", 3,
      case_export_command }
};

const yamd_test_suite yamd_suite_io = { "io", k_cases,
                                        (int)(sizeof k_cases / sizeof k_cases[0]) };
