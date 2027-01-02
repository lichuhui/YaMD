/* Step 03 (FR-MD-026): shared heading anchors, UTF-8 path normalization,
 * Markdown link serialization/round-trip and link extraction. */
#include "test.h"

#include "core/md.h"
#include "core/md_link.h"
#include "service/wiki_index.h"
#include "shell/app.h"
#include "shell/ui_cui.h"
#include "support/path.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dl_write(const char *path, const char *text) {
    FILE *f = yamd_path_fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    YAMD_CHECK_INT(fwrite(text, 1, strlen(text), f), strlen(text));
    fclose(f);
}

static void dl_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static const yamd_md_node *dl_first_link(const yamd_md_node *node) {
    const yamd_md_node *c, *hit;
    if (!node) return NULL;
    if (node->type == YAMD_MD_LINK) return node;
    if (node->type == YAMD_MD_IMAGE || node->type == YAMD_MD_CODE_BLOCK) return NULL;
    for (c = node->first_child; c; c = c->next) {
        hit = dl_first_link(c);
        if (hit) return hit;
    }
    return NULL;
}

static char *dl_slurp(const char *path) {
    FILE *f = yamd_path_fopen(path, "rb");
    long n;
    char *p;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    p = (char *)malloc((size_t)n + 1);
    if (p) {
        if (fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); fclose(f); return NULL; }
        p[n] = '\0';
    }
    fclose(f);
    return p;
}

/* Checks that HTML heading ids and TOC hrefs match the anchor list item by
 * item. */
static void dl_check_html_matches(const char *src, const yamd_md_anchor_list *list) {
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_buf html;
    const char *p;
    size_t idx = 0;
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    opt.toc = 1;
    md = yamd_md_parse(src, strlen(src), &opt);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    yamd_md_buf_init(&html);
    yamd_md_render_html(md, &html);
    p = html.data ? html.data : "";
    /* <hN id="..."> in document order */
    while ((p = strstr(p, "<h")) != NULL) {
        char n = p[2];
        const char *id;
        if (n < '1' || n > '6') { p += 2; continue; }
        id = strstr(p, " id=\"");
        if (!id) break;
        id += 5;
        {
            const char *end = strchr(id, '"');
            YAMD_CHECK(end != NULL);
            if (!end) break;
            YAMD_CHECK(idx < list->count);
            if (idx < list->count) {
                YAMD_CHECK_INT((size_t)(end - id), strlen(list->items[idx].anchor_id));
                YAMD_CHECK(memcmp(id, list->items[idx].anchor_id, (size_t)(end - id)) == 0);
            }
            idx++;
            p = end;
        }
    }
    YAMD_CHECK_INT(idx, list->count);
    /* TOC href="#..." order matches too (only when the document has [TOC]). */
    if (!strstr(src, "[TOC]")) {
        yamd_md_buf_free(&html);
        yamd_md_free(md);
        return;
    }
    idx = 0;
    p = html.data ? html.data : "";
    while ((p = strstr(p, "href=\"#")) != NULL) {
        const char *id = p + 7;
        const char *end = strchr(id, '"');
        YAMD_CHECK(end != NULL);
        if (!end) break;
        YAMD_CHECK(idx < list->count);
        if (idx < list->count) {
            YAMD_CHECK(memcmp(id, list->items[idx].anchor_id, (size_t)(end - id)) == 0);
        }
        idx++;
        p = end;
    }
    YAMD_CHECK_INT(idx, list->count);
    yamd_md_buf_free(&html);
    yamd_md_free(md);
}

/* FR-MD-026: shared heading anchors match HTML ids/TOC, support duplicates,
 * nested containers, emoji/punctuation, long Chinese titles; repeated builds
 * over two documents do not leak state. */
static void case_dl_anchors(void) {
    static const char *src1 =
        "[TOC]\n\n"
        "# 中文 标题\n"
        "## A  --  B\n"
        "## -首尾-\n"
        "## !!!\n"
        "## foo\n"
        "## foo\n"
        "## foo\n"
        "## foo-1\n"
        "## *强调* 和 `code` 与 [链接](a.md)\n"
        "> ## 引用标题\n"
        "- ## 列表标题\n";
    static const char *expect[] = { "中文-标题", "a-b", "首尾", "section", "foo", "foo-1",
                                    "foo-2", "foo-1-1", "强调-和-code-与-链接",
                                    "引用标题", "列表标题" };
    static const char *src2 = "# Alpha\n## Beta\n## Alpha\n";
    char long_src[2300];
    yamd_md_document *md1, *md2;
    yamd_md_anchor_list a1, a2;
    yamd_md_options opt;
    int i;

    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    md1 = yamd_md_parse(src1, strlen(src1), &opt);
    YAMD_CHECK(md1 != NULL);
    md2 = yamd_md_parse(src2, strlen(src2), &opt);
    YAMD_CHECK(md2 != NULL);
    if (!md1 || !md2) { yamd_md_free(md1); yamd_md_free(md2); return; }
    memset(&a1, 0, sizeof a1);
    memset(&a2, 0, sizeof a2);
    YAMD_CHECK_INT(yamd_md_heading_anchors_build(md1, src1, strlen(src1), &a1), 1);
    YAMD_CHECK_INT(yamd_md_heading_anchors_build(md2, src2, strlen(src2), &a2), 1);
    YAMD_CHECK_INT(a1.count, 11);
    YAMD_CHECK_INT(a2.count, 3);
    for (i = 0; i < 11 && (size_t)i < a1.count; i++) {
        YAMD_CHECK_STR(a1.items[i].anchor_id, expect[i]);
        YAMD_CHECK(a1.items[i].start <= strlen(src1));
        YAMD_CHECK_INT((int)a1.items[i].content_offset, (int)a1.items[i].start);
        YAMD_CHECK(a1.items[i].title && a1.items[i].title[0] != '\0');
    }
    YAMD_CHECK_STR(a2.items[0].anchor_id, "alpha");
    YAMD_CHECK_STR(a2.items[1].anchor_id, "beta");
    YAMD_CHECK_STR(a2.items[2].anchor_id, "alpha-1");
    dl_check_html_matches(src1, &a1);
    dl_check_html_matches(src2, &a2);

    /* Alternating 1000 builds across two documents: no cross-document state. */
    for (i = 0; i < 1000; i++) {
        yamd_md_anchor_list x1, x2;
        memset(&x1, 0, sizeof x1);
        memset(&x2, 0, sizeof x2);
        YAMD_CHECK_INT(yamd_md_heading_anchors_build(md1, src1, strlen(src1), &x1), 1);
        YAMD_CHECK_INT(yamd_md_heading_anchors_build(md2, src2, strlen(src2), &x2), 1);
        YAMD_CHECK_INT(x1.count, 11);
        YAMD_CHECK_STR(x1.items[8].anchor_id, "强调-和-code-与-链接");
        YAMD_CHECK_INT(x2.count, 3);
        YAMD_CHECK_STR(x2.items[2].anchor_id, "alpha-1");
        yamd_md_anchor_list_free(&x1);
        yamd_md_anchor_list_free(&x2);
    }
    yamd_md_anchor_list_free(&a1);
    yamd_md_anchor_list_free(&a2);
    yamd_md_free(md1);
    yamd_md_free(md2);

    /* Over-2KB Chinese heading (700 chars = 2100 UTF-8 bytes) builds and matches HTML. */
    strcpy(long_src, "# ");
    for (i = 0; i < 700; i++) strcat(long_src, "长");
    strcat(long_src, "\n");
    md1 = yamd_md_parse(long_src, strlen(long_src), &opt);
    YAMD_CHECK(md1 != NULL);
    if (md1) {
        memset(&a1, 0, sizeof a1);
        YAMD_CHECK_INT(yamd_md_heading_anchors_build(md1, long_src, strlen(long_src), &a1), 1);
        YAMD_CHECK_INT(a1.count, 1);
        YAMD_CHECK_INT(strlen(a1.items[0].anchor_id), 2100);
        dl_check_html_matches(long_src, &a1);
        yamd_md_anchor_list_free(&a1);
        yamd_md_free(md1);
    }
    YAMD_CHECK_STR(yamd_md_slug_from_text("  --- !!!  "), "section");
    YAMD_CHECK_STR(yamd_md_slug_from_text("Hello  World"), "hello-world");
}

/* FR-MD-026: UTF-8 path normalization, same-file, relative and dirname. */
static void case_dl_paths(void) {
    char *p = NULL, *rel = NULL, *dir = NULL;
#if defined(_WIN32)
    YAMD_CHECK_INT(yamd_path_resolve_full_utf8("D:\\工作 目录\\子", "..\\笔记.md", &p), 1);
    YAMD_CHECK(p != NULL);
    if (p) {
        YAMD_CHECK(strstr(p, "工作 目录/笔记.md") != NULL);
        YAMD_CHECK(strstr(p, "\\") == NULL);
    }
    free(p); p = NULL;
    YAMD_CHECK_INT(yamd_path_same_file_utf8("D:\\工作 目录\\子\\笔记.md",
                                            "d:/工作 目录/子/../子/./笔记.md"), 1);
    YAMD_CHECK_INT(yamd_path_same_file_utf8("D:\\工作 目录\\a.md", "D:\\工作 目录\\b.md"), 0);
    rel = yamd_path_relative_to_utf8("D:\\工作 目录\\子", "D:\\工作 目录\\笔记.md");
    YAMD_CHECK_STR(rel, "../笔记.md");
    free(rel); rel = NULL;
    rel = yamd_path_relative_to_utf8("D:\\工作 目录\\子", "D:\\工作 目录\\子\\a\\b.md");
    YAMD_CHECK_STR(rel, "a/b.md");
    free(rel); rel = NULL;
    rel = yamd_path_relative_to_utf8("D:\\工作 目录\\子", "C:\\其他\\x.md");
    YAMD_CHECK(rel && strstr(rel, "C:/其他/x.md") != NULL);
    free(rel); rel = NULL;
    dir = yamd_path_dirname_utf8("D:\\工作 目录\\子\\笔记.md");
    YAMD_CHECK_STR(dir, "D:/工作 目录/子");
    free(dir); dir = NULL;
    dir = yamd_path_dirname_utf8("D:\\a.md");
    YAMD_CHECK_STR(dir, "D:/");
    free(dir); dir = NULL;
    YAMD_CHECK_INT(yamd_path_resolve_full_utf8(NULL, "C:/a/../../b.md", &p), 1);
    if (p) YAMD_CHECK_STR(p, "C:/b.md");
    free(p); p = NULL;
#else
    YAMD_CHECK_INT(yamd_path_resolve_full_utf8("/工作 目录/子", "../笔记.md", &p), 1);
    YAMD_CHECK_STR(p, "/工作 目录/笔记.md");
    free(p); p = NULL;
    YAMD_CHECK_INT(yamd_path_same_file_utf8("/tmp/A.md", "/tmp/A.md"), 1);
    YAMD_CHECK_INT(yamd_path_same_file_utf8("/tmp/A.md", "/tmp/a.md"), 0);
    rel = yamd_path_relative_to_utf8("/工作 目录/子", "/工作 目录/笔记.md");
    YAMD_CHECK_STR(rel, "../笔记.md");
    free(rel); rel = NULL;
    YAMD_CHECK_INT(yamd_path_resolve_full_utf8(NULL, "/../../a/./b/../c.md", &p), 1);
    YAMD_CHECK_STR(p, "/a/c.md");
    free(p); p = NULL;
    dir = yamd_path_dirname_utf8("/a/b/c.md");
    YAMD_CHECK_STR(dir, "/a/b");
    free(dir); dir = NULL;
    dir = yamd_path_dirname_utf8("c.md");
    YAMD_CHECK_STR(dir, ".");
    free(dir); dir = NULL;
#endif
    /* Separator / dot-dot handling works on both platforms via mixed path. */
    YAMD_CHECK(yamd_md_percent_decode("%E4%B8%AD%20a%2", strlen("%E4%B8%AD%20a%2"), &p) == 1);
    if (p) {
        YAMD_CHECK(strstr(p, "中 a%2") != NULL);
    }
    free(p); p = NULL;
    YAMD_CHECK(yamd_md_link_is_external("https://example.com"));
    YAMD_CHECK(yamd_md_link_is_external("mailto:a@b.c"));
    YAMD_CHECK(yamd_md_link_is_external("tel:+123"));
    YAMD_CHECK(!yamd_md_link_is_external("C:/a/b.md"));
    YAMD_CHECK(!yamd_md_link_is_external("C:\\a.md"));
    YAMD_CHECK(!yamd_md_link_is_external("rel/a.md"));
    YAMD_CHECK(!yamd_md_link_is_external("#anchor"));
}

/* FR-MD-026: link label/destination serialization round-trips through the
 * Markdown parser. */
static void case_dl_link_roundtrip(void) {
    const char *raw = "../sub dir/笔记 %#().md";
    char *enc = yamd_md_link_encode_dest_path(raw);
    char *anchor_enc = yamd_md_link_encode_dest_path("安装-1");
    char *link = NULL, *same = NULL, *dec = NULL, *hash, *pathdec;
    yamd_md_options opt;
    yamd_md_document *md;
    const yamd_md_node *node;
    YAMD_CHECK(enc != NULL);
    YAMD_CHECK(anchor_enc != NULL);
    if (!enc || !anchor_enc) { free(enc); free(anchor_enc); return; }
    YAMD_CHECK(strstr(enc, "%20") != NULL);
    YAMD_CHECK(strstr(enc, "%23") != NULL);
    YAMD_CHECK(strstr(enc, "%25") != NULL);
    YAMD_CHECK(strstr(enc, "%28") != NULL);
    YAMD_CHECK(strstr(enc, "中") != NULL || strstr(enc, "笔") != NULL);

    link = yamd_md_link_format("标[题]\\注", enc, "安装-1");
    YAMD_CHECK(link != NULL);
    if (link) {
        char expected[2048];
        snprintf(expected, sizeof expected, "[标\\[题\\]\\\\注](%s#%s)", enc, anchor_enc);
        YAMD_CHECK_STR(link, expected);
    }
    free(link); link = NULL;

    /* Parse without wrapper: url contains dest#anchor, split and decode. */
    {
        char *docsrc = (char *)malloc(strlen(enc) + strlen(anchor_enc) + 64);
        char *expected_url = (char *)malloc(strlen(enc) + strlen(anchor_enc) + 8);
        YAMD_CHECK(docsrc && expected_url);
        if (docsrc && expected_url) {
            sprintf(expected_url, "%s#%s", enc, anchor_enc);
            sprintf(docsrc, "[label](%s)\n", expected_url);
            yamd_md_options_typora(&opt);
            opt.defer_inlines = 0;
            md = yamd_md_parse(docsrc, strlen(docsrc), &opt);
            YAMD_CHECK(md != NULL);
            if (md) {
                node = dl_first_link(yamd_md_root(md));
                YAMD_CHECK(node != NULL);
                if (node) {
                    YAMD_CHECK_STR(node->url, expected_url);
                    hash = strchr(node->url, '#');
                    YAMD_CHECK(hash != NULL);
                    if (hash) {
                        YAMD_CHECK(yamd_md_percent_decode(node->url, (size_t)(hash - node->url), &pathdec));
                        if (pathdec) {
                            YAMD_CHECK(yamd_path_same_file_utf8(pathdec, raw));
                            free(pathdec);
                        }
                        free(dec);
                        dec = NULL;
                        YAMD_CHECK(yamd_md_percent_decode(hash + 1, strlen(hash + 1), &dec));
                        if (dec) YAMD_CHECK_STR(dec, "安装-1");
                    }
                }
                yamd_md_free(md);
            }
        }
        free(docsrc);
        free(expected_url);
    }
    free(dec); dec = NULL;

    same = yamd_md_link_format("小节", "", "安装-1");
    YAMD_CHECK(same != NULL);
    if (same) {
        YAMD_CHECK_STR(same, "[小节](#安装-1)");
        yamd_md_options_typora(&opt);
        opt.defer_inlines = 0;
        md = yamd_md_parse(same, strlen(same), &opt);
        YAMD_CHECK(md != NULL);
        if (md) {
            node = dl_first_link(yamd_md_root(md));
            YAMD_CHECK(node != NULL);
            if (node) YAMD_CHECK(strstr(node->url, "#") != NULL);
            yamd_md_free(md);
        }
    }
    free(same);
    free(enc);
    free(anchor_enc);
}

/* FR-MD-026: link extraction distinguishes inline/reference/outer-image links
 * from images, code and external URLs. */
static void case_dl_extract(void) {
    const char *src =
        "Start [one](rel/a.md) and [ref][r] and [![img](i.png)](b.md).\n"
        "Code `[fake](c.md)` and block:\n\n"
        "```\n[fake2](d.md)\n```\n\n"
        "![image](img.png) [dup](rel/a.md) [dup2](rel/a.md) [ext](https://example.com)\n"
        "plain [not a link]\n\n"
        "[r]: rel/ref.md\n";
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_link_ref_list list;
    const char *p1 = strstr(src, "[one]");
    const char *p2 = strstr(src, "[ref][r]");
    const char *p3 = strstr(src, "[![img]");
    const char *p4 = strstr(src, "[dup]");
    const char *p5 = strstr(src, "[dup2]");
    const char *p6 = strstr(src, "[ext]");
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    md = yamd_md_parse(src, strlen(src), &opt);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    memset(&list, 0, sizeof list);
    YAMD_CHECK_INT(yamd_md_link_refs_extract(md, src, strlen(src), 0, &list), 1);
    YAMD_CHECK_INT(list.count, 6);
    if (list.count == 6) {
        YAMD_CHECK_STR(list.items[0].url, "rel/a.md");
        YAMD_CHECK_STR(list.items[0].text, "one");
        YAMD_CHECK_INT((int)list.items[0].start, (int)(p1 - src));
        YAMD_CHECK_STR(list.items[1].url, "rel/ref.md");
        YAMD_CHECK_STR(list.items[1].text, "ref");
        YAMD_CHECK_INT((int)list.items[1].start, (int)(p2 - src));
        YAMD_CHECK_STR(list.items[2].url, "b.md");
        YAMD_CHECK_STR(list.items[2].text, "");
        YAMD_CHECK_INT((int)list.items[2].start, (int)(p3 - src));
        YAMD_CHECK_STR(list.items[3].url, "rel/a.md");
        YAMD_CHECK_INT((int)list.items[3].start, (int)(p4 - src));
        YAMD_CHECK_STR(list.items[4].url, "rel/a.md");
        YAMD_CHECK_INT((int)list.items[4].start, (int)(p5 - src));
        YAMD_CHECK_STR(list.items[5].url, "https://example.com");
        YAMD_CHECK_STR(list.items[5].text, "ext");
        YAMD_CHECK_INT((int)list.items[5].start, (int)(p6 - src));
    }
    yamd_md_link_ref_list_free(&list);
    YAMD_CHECK_INT(yamd_md_link_refs_extract(md, src, strlen(src), 1, &list), 1);
    YAMD_CHECK_INT(list.count, 5);
    yamd_md_link_ref_list_free(&list);
    yamd_md_free(md);
}

/* FR-MD-026: link click heading resolution uses shared anchors: duplicate -N,
 * Chinese/percent-encoded fragments, nested container headings and long titles
 * beyond the old 512-byte buffer. */
static void case_dl_heading_jump(void) {
    char dir[1024], cfg[1200], main_md[1200], main_text[4096];
    char long_title[700];
    yamd_app app;
    yamd_ui *ui;
    int i;
    static const char *frags[] = { "#同名-1", "#%E5%AE%89%E8%A3%85-%E6%8C%87%E5%8D%97",
                                   "#引用里的标题", "#列表里的标题", "#a-b" };
    static const char *needles[] = { "## 同名\n\n正文二", "## 安装 指南", "> ## 引用里的标题",
                                     "- ## 列表里的标题", "## A  --  B" };

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(main_md, sizeof main_md, "%s/main.md", dir);
    long_title[0] = '\0';
    for (i = 0; i < 200; i++) strcat(long_title, "长");
    snprintf(main_text, sizeof main_text,
             "# 主标题\n\n## 同名\n\n正文一\n\n## 同名\n\n正文二\n\n## 安装 指南\n\n"
             "> ## 引用里的标题\n\n- ## 列表里的标题\n\n## A  --  B\n\n## %s\n\nend\n",
             long_title);
    dl_write(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    dl_write(main_md, main_text);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, main_md), 1);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) { yamd_app_free(&app); yamd_test_temp_cleanup(dir); return; }
    dl_frame(&app, ui);
    dl_frame(&app, ui);
    for (i = 0; i < 5; i++) {
        const char *want = strstr(main_text, needles[i]);
        app.shell.link_click_pending = 1;
        snprintf(app.shell.link_click_target, sizeof app.shell.link_click_target, "%s", frags[i]);
        dl_frame(&app, ui);
        YAMD_CHECK(want != NULL);
        if (want) YAMD_CHECK_INT((int)app.doc.caret, (int)(want - main_text));
    }
    /* Long heading: percent-encoded + raw Chinese fragment both resolve. */
    {
        const char *want = strstr(main_text, "## ");
        char *frag = (char *)malloc(strlen(long_title) + 4);
        char *pct = (char *)malloc(strlen(long_title) * 3 + 4);
        YAMD_CHECK(frag && pct);
        if (frag && pct) {
            snprintf(frag, strlen(long_title) + 4, "#%s", long_title);
            /* locate the long heading line (after "## 同名第二次") */
            const char *long_at = strstr(main_text, "## 长");
            app.shell.link_click_pending = 1;
            snprintf(app.shell.link_click_target, sizeof app.shell.link_click_target, "%s", frag);
            dl_frame(&app, ui);
            YAMD_CHECK(long_at != NULL);
            if (long_at) YAMD_CHECK_INT((int)app.doc.caret, (int)(long_at - main_text));
            /* Percent-encode every Chinese byte of the fragment. */
            {
                const unsigned char *s = (const unsigned char *)long_title;
                char *o = pct;
                *o++ = '#';
                while (*s) {
                    o += sprintf(o, "%%%02X", *s++);
                }
                *o = '\0';
            }
            app.shell.link_click_pending = 1;
            snprintf(app.shell.link_click_target, sizeof app.shell.link_click_target, "%s", pct);
            dl_frame(&app, ui);
            if (long_at) YAMD_CHECK_INT((int)app.doc.caret, (int)(long_at - main_text));
        }
        free(frag);
        free(pct);
        (void)want;
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* FR-MD-026: cross-file Ctrl+Click opens the other tab and jumps to the
 * duplicate headed section selected by its -N anchor. */
static void case_dl_cross_file_jump(void) {
    char dir[1024], cfg[1200], main_md[1200], other_md[1200];
    static const char *main_text = "# Main\n\n[go](other.md#%E5%90%8C%E5%90%8D-1)\n";
    static const char *other_text = "# Other\n\n## 同名\n\n甲\n\n## 同名\n\n乙\n\n## 同名\n\n丙\n";
    const char *want = strstr(other_text, "## 同名\n\n乙");
    yamd_app app;
    yamd_ui *ui;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(main_md, sizeof main_md, "%s/main.md", dir);
    snprintf(other_md, sizeof other_md, "%s/other.md", dir);
    dl_write(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    dl_write(main_md, main_text);
    dl_write(other_md, other_text);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, main_md), 1);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) { yamd_app_free(&app); yamd_test_temp_cleanup(dir); return; }
    dl_frame(&app, ui);
    dl_frame(&app, ui);
    app.shell.link_click_pending = 1;
    snprintf(app.shell.link_click_target, sizeof app.shell.link_click_target,
             "other.md#%%E5%%90%%8C%%E5%%90%%8D-1");
    dl_frame(&app, ui);
    dl_frame(&app, ui);
    YAMD_CHECK(app.tab_count >= 2);
    YAMD_CHECK_STR(app.doc.path, other_md);
    YAMD_CHECK(want != NULL);
    if (want) YAMD_CHECK_INT((int)app.doc.caret, (int)(want - other_text));
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* FR-MD-026: HTML export with outline also uses the shared anchors. */
static void case_dl_outline_export(void) {
    static const char *src = "# 一\n\n## 重复\n\n## 重复\n\n文本\n";
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_buf html;
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    opt.toc = 1;
    md = yamd_md_parse(src, strlen(src), &opt);
    YAMD_CHECK(md != NULL);
    if (!md) return;
    yamd_md_buf_init(&html);
    yamd_md_render_html(md, &html);
    YAMD_CHECK(strstr(html.data, "<h2 id=\"重复\">") != NULL);
    YAMD_CHECK(strstr(html.data, "<h2 id=\"重复-1\">") != NULL);
    yamd_md_buf_free(&html);
    yamd_md_free(md);
}


/* FR-MD-026 Step 04: pure ranking rules. */
static void case_dl_wiki_score(void) {
    YAMD_CHECK_INT(yamd_wiki_score("", "anything", "x"), 0);
    YAMD_CHECK_INT(yamd_wiki_score("安装", "安装指南", NULL), 800);
    YAMD_CHECK_INT(yamd_wiki_score("安装", "完整安装指南", NULL), 694);
    YAMD_CHECK_INT(yamd_wiki_score("guide", "Guide", NULL), 1000);
    YAMD_CHECK_INT(yamd_wiki_score("guide", "用户 Guide", "x"), 693);
    YAMD_CHECK_INT(yamd_wiki_score("ZZZ", "abc", "def"), -1);
    YAMD_CHECK(yamd_wiki_score("abc", "a_b_c", NULL) >= 0);
    YAMD_CHECK(yamd_wiki_find_ci("ABC", "xxabcxx") == 2);
    YAMD_CHECK(yamd_wiki_find_ci("安装", "中文安装指南") == 6);
}

/* FR-MD-026 Step 04: wiki snapshot worker + synchronous flush + no files. */
static void case_dl_wiki_index(void) {
    char dir[1024], p1[1200], p2[1200], p3[1200];
    yamd_wiki_index idx;
    yamd_wiki_snapshot *snap;
    size_t i, docs = 0, heads = 0;
    int saw_second = 0;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(p1, sizeof p1, "%s/目标 笔记.md", dir);
    snprintf(p2, sizeof p2, "%s/Other.md", dir);
    snprintf(p3, sizeof p3, "%s/plain.txt", dir);
    dl_write(p1, "# 目标\n\n## 安装 指南\n\n## 重复\n\n## 重复\n");
    dl_write(p2, "# Other\n\n## Section A\n");
    dl_write(p3, "# not markdown\n");
    yamd_wiki_index_init(&idx);
    yamd_wiki_index_request(&idx, dir);
    yamd_wiki_index_flush(&idx);
    snap = idx.cur;
    YAMD_CHECK(snap != NULL);
    if (snap) {
        docs = snap->doc_count;
        for (i = 0; i < snap->doc_count; i++) {
            heads += snap->docs[i].head_count;
            if (strstr(snap->docs[i].abs_path, "Other.md") != NULL) saw_second = 1;
            YAMD_CHECK(strstr(snap->docs[i].abs_path, "plain.txt") == NULL);
        }
        YAMD_CHECK_INT(docs, 2);
        YAMD_CHECK_INT(heads, 6);
        YAMD_CHECK(saw_second);
    }
    yamd_wiki_index_free(&idx);
    yamd_test_temp_cleanup(dir);
}

static void case_dl_wiki_flow(void) {
    /* FR-MD-026: real shell/route_input `[[` flow, auto-pair cleanup and undo. */
    char dir[1024], main_md[1200], target_md[1200];
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    int i;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(main_md, sizeof main_md, "%s/main.md", dir);
    snprintf(target_md, sizeof target_md, "%s/目标 笔记.md", dir);
    dl_write(main_md, "# Main\n\n");
    dl_write(target_md, "# Target\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, main_md), 1);
    dl_frame(&app, ui);
    dl_frame(&app, ui);
    if (app.wiki_index) yamd_wiki_index_flush(app.wiki_index);
    /* Prepare an empty document in the saved file. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    dl_frame(&app, ui);
    yamd_ui_push_text(ui, "[");
    dl_frame(&app, ui);
    yamd_ui_push_text(ui, "[");
    dl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "[[]]");
    yamd_ui_push_text(ui, "目标");
    dl_frame(&app, ui);
    YAMD_CHECK_STR(app.shell.wiki_query, "目标");
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    dl_frame(&app, ui);
    dl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 0);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "[目标 笔记](目标%20笔记.md)") != NULL);
    YAMD_CHECK(strchr(yamd_doc_text(&app.doc), '[') != NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "[[") == NULL);
    YAMD_CHECK_INT(app.doc.caret, (int)strlen(yamd_doc_text(&app.doc)));
    /* Esc keeps text and suppresses reopening until the trigger is broken. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    app.shell.wiki_open = 0;
    app.shell.wiki_chosen = -1;
    app.wiki_dismissed = 0;
    dl_frame(&app, ui);
    yamd_ui_push_text(ui, "[[");
    dl_frame(&app, ui);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ESCAPE, 0, 0, 0);
    dl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 0);
    for (i = 0; i < 4; i++) dl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 0);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_dl_wiki_contexts(void) {
    /* FR-MD-026: non-trigger contexts and `#` section filter + anchor link. */
    char dir[1024], main_md[1200];
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    static const char *const blocked[] = {
        "```\n",
        "`",
        "\\",
        "| a |",
        "---\ntitle: x\n",
        "$",
    };
    size_t k;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(main_md, sizeof main_md, "%s/main.md", dir);
    dl_write(main_md, "# Main\n\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_app_start(&app, main_md), 1);
    dl_frame(&app, ui);
    for (k = 0; k < sizeof blocked / sizeof blocked[0]; k++) {
        size_t n = strlen(blocked[k]);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, blocked[k], n), 1);
        app.doc.caret = app.doc.anchor = n;
        app.shell.wiki_open = 0;
        app.shell.wiki_chosen = -1;
        app.wiki_dismissed = 0;
        dl_frame(&app, ui);
        yamd_ui_push_text(ui, "[[");
        dl_frame(&app, ui);
        YAMD_CHECK_INT(app.shell.wiki_open, 0);
        YAMD_CHECK_INT(strstr(yamd_doc_text(&app.doc), "[[") != NULL, 1);
    }
    /* `#` prefix lists only current-document headings (including unsaved). */
    {
        const char *src = "# 标题\n\n## 安装\n\n## 其他\n\n";
        size_t n = strlen(src);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, n), 1);
        app.doc.caret = app.doc.anchor = n;
        app.shell.wiki_open = 0;
        app.shell.wiki_chosen = -1;
        app.wiki_dismissed = 0;
        dl_frame(&app, ui);
        yamd_ui_push_text(ui, "[[");
        dl_frame(&app, ui);
        YAMD_CHECK_INT(app.shell.wiki_open, 1);
        YAMD_CHECK_INT(app.shell.wiki_match_count > 0, 1);
        yamd_ui_push_text(ui, "#安装");
        dl_frame(&app, ui);
        YAMD_CHECK_STR(app.shell.wiki_query, "#安装");
        YAMD_CHECK_INT(app.shell.wiki_match_count, 1);
        yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
        dl_frame(&app, ui);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "[安装](#安装)") != NULL);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "[[") == NULL);
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_dl_wiki_unsaved(void) {
    /* FR-MD-026: unsaved source document never inserts a link; save guard. */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *src = "# 目标\n\n";
    const char *txt;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.shell.render = 1;
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = strlen(src);
    dl_frame(&app, ui);
    yamd_ui_push_text(ui, "[[");
    dl_frame(&app, ui);
    YAMD_CHECK_INT(app.shell.wiki_open, 1);
    YAMD_CHECK_INT(app.shell.wiki_match_count > 0, 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_ENTER, 0, 0, 0);
    dl_frame(&app, ui);
    txt = yamd_doc_text(&app.doc);
    YAMD_CHECK_INT(app.shell.wiki_open, 0);
    YAMD_CHECK(strstr(txt, "](") == NULL);
    YAMD_CHECK(strstr(txt, "[[") != NULL); /* attempted text untouched */
    YAMD_CHECK(app.message[0] != '\0');
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static const yamd_test_case k_cases[] = {
    { "TC-DL-001", "共享标题锚点（FR-MD-026）：中文/连字符/纯标点/section、重名 -1/-2 与 foo-1 冲突、嵌套引用列表标题、行内混排、超长 700 字中文（2100 字节超 2KB）、与 HTML id/TOC 逐项一致、交替构建无状态泄漏", 1,
      case_dl_anchors },
    { "TC-DL-002", "UTF-8 路径规范化（FR-MD-026）：中文空格目录、混用分隔符、./.. 消解、同文件判定、相对路径与跨盘符回退、dirname 根保留、百分号解码与外部链接判定", 1,
      case_dl_paths },
    { "TC-DL-003", "链接序列化往返（FR-MD-026）：label 转义 []\\\\ 换行、目标空格/%/#/括号/中文编码，经 yamd_md_parse 还原路径与 #anchor；同文档 #anchor 形式", 1,
      case_dl_link_roundtrip },
    { "TC-DL-004", "链接提取（FR-MD-026）：行内/引用式/包图片的外层链接、图片/代码块/行内代码排除、重复保留、精确 start 偏移、skip_external 过滤外部链接", 1,
      case_dl_extract },
    { "TC-DL-005", "标题锚点跳转（FR-MD-026）：重名 -1 后缀、中文 slug 与百分号 fragment、嵌套引用/列表标题、连续连字符标题、超长标题不截断", 2,
      case_dl_heading_jump },
    { "TC-DL-006", "跨文件锚点点击（FR-MD-026）：other.md#中文-1 打开目标 tab 并跳到第二个同名标题", 2,
      case_dl_cross_file_jump },
    { "TC-DL-007", "HTML 目录选项锚点一致（FR-MD-026）：toc=1 时重名标题 id 为 重复/重复-1", 1,
      case_dl_outline_export },
    { "TC-DL-101", "wiki 打分（FR-MD-026）：空查询基准、中文子串/前缀、英文大小写、模糊匹配与不匹配负值", 1,
      case_dl_wiki_score },
    { "TC-DL-102", "wiki 索引（FR-MD-026）：后台快照扫描 2 篇 Markdown、6 个标题、排除 txt、同步 flush 与释放", 1,
      case_dl_wiki_index },
    { "TC-DL-103", "wiki 交互（FR-MD-026）：无头输入 [[ 自动配对、中文过滤、Enter 落盘标准链接、Esc 保留原文且不重开", 2,
      case_dl_wiki_flow },
    { "TC-DL-104", "wiki 上下文（FR-MD-026）：围栏/行内代码、反斜杠转义、表格、Front Matter、公式不触发；# 前缀只查本文小节并插入 #anchor", 2,
      case_dl_wiki_contexts },
    { "TC-DL-105", "wiki 未保存守卫（FR-MD-026）：无路径文档提交不写链接、关闭浮层并给出先保存提示", 2,
      case_dl_wiki_unsaved }
};

const yamd_test_suite yamd_suite_links = { "links", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
