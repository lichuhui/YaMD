/* M2 cases: the CommonMark spec suite (docs/06 §6.5.3, TC-MD-001/002/010) and
 * a few tree-shape checks the spec HTML cannot show.
 *
 * The spec JSON is read at run time. The reader below knows the exact shape of
 * spec.commonmark.org's spec.json: one object per example with markdown, html,
 * example and section keys, in that order.
 */
#include "test.h"

#include "core/md.h"
#include "core/md_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct md_example {
    char *markdown;
    char *html;
    int number;
    char *section;
} md_example;

typedef struct md_spec {
    md_example *items;
    int count;
} md_spec;

static char *md_read_file(const char *path, size_t *out_len) {
    FILE *file = fopen(path, "rb");
    long size;
    char *data;
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    size = ftell(file);
    if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = (char *)malloc((size_t)size + 1);
    if (!data) {
        fclose(file);
        return NULL;
    }
    if (fread(data, 1, (size_t)size, file) != (size_t)size) {
        free(data);
        fclose(file);
        return NULL;
    }
    data[size] = '\0';
    fclose(file);
    *out_len = (size_t)size;
    return data;
}

static size_t md_put_utf8(unsigned int cp, char *out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Decodes the JSON string that starts at the opening quote. Returns the first
 * byte after the closing quote, or NULL. */
static const char *md_json_string(const char *at, char **out) {
    const char *p = at;
    char *buffer;
    size_t used = 0;
    if (*p != '"') return NULL;
    buffer = (char *)malloc(strlen(p) + 1);
    if (!buffer) return NULL;
    p++;
    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        if (c != '\\') {
            buffer[used++] = (char)c;
            continue;
        }
        c = (unsigned char)*p++;
        switch (c) {
        case '"': buffer[used++] = '"'; break;
        case '\\': buffer[used++] = '\\'; break;
        case '/': buffer[used++] = '/'; break;
        case 'b': buffer[used++] = '\b'; break;
        case 'f': buffer[used++] = '\f'; break;
        case 'n': buffer[used++] = '\n'; break;
        case 'r': buffer[used++] = '\r'; break;
        case 't': buffer[used++] = '\t'; break;
        case 'u': {
            unsigned int cp = 0;
            int i;
            for (i = 0; i < 4; i++) {
                int digit;
                char h = *p++;
                if (h >= '0' && h <= '9') digit = h - '0';
                else if (h >= 'a' && h <= 'f') digit = h - 'a' + 10;
                else if (h >= 'A' && h <= 'F') digit = h - 'A' + 10;
                else {
                    free(buffer);
                    return NULL;
                }
                cp = (cp << 4) | (unsigned int)digit;
            }
            if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                unsigned int low = 0;
                p += 2;
                for (i = 0; i < 4; i++) {
                    int digit;
                    char h = *p++;
                    if (h >= '0' && h <= '9') digit = h - '0';
                    else if (h >= 'a' && h <= 'f') digit = h - 'a' + 10;
                    else if (h >= 'A' && h <= 'F') digit = h - 'A' + 10;
                    else {
                        free(buffer);
                        return NULL;
                    }
                    low = (low << 4) | (unsigned int)digit;
                }
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            }
            used += md_put_utf8(cp, buffer + used);
            break;
        }
        default:
            free(buffer);
            return NULL;
        }
    }
    if (*p != '"') {
        free(buffer);
        return NULL;
    }
    buffer[used] = '\0';
    *out = buffer;
    return p + 1;
}

static const char *md_find_key(const char *from, const char *key) {
    char pattern[64];
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    return strstr(from, pattern);
}

static int md_load_spec(const char *path, md_spec *spec) {
    size_t len = 0;
    char *data = md_read_file(path, &len);
    const char *p;
    int cap = 0;
    (void)len;
    memset(spec, 0, sizeof *spec);
    if (!data) return 0;
    p = data;
    for (;;) {
        const char *key = md_find_key(p, "markdown");
        const char *q;
        md_example item;
        char *markdown = NULL;
        char *html = NULL;
        char *section = NULL;
        if (!key) break;
        q = strchr(key, ':');
        if (!q) break;
        q++;
        while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
        q = md_json_string(q, &markdown);
        if (!q) break;
        key = md_find_key(q, "html");
        if (!key) {
            free(markdown);
            break;
        }
        q = strchr(key, ':');
        if (!q) {
            free(markdown);
            break;
        }
        q++;
        while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
        q = md_json_string(q, &html);
        if (!q) {
            free(markdown);
            break;
        }
        key = md_find_key(q, "example");
        if (!key) {
            free(markdown);
            free(html);
            break;
        }
        q = strchr(key, ':');
        if (!q) {
            free(markdown);
            free(html);
            break;
        }
        item.number = atoi(q + 1);
        key = md_find_key(q, "section");
        if (key) {
            q = strchr(key, ':');
            if (q) {
                q++;
                while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
                q = md_json_string(q, &section);
            }
        }
        item.markdown = markdown;
        item.html = html;
        item.section = section;
        if (spec->count == cap) {
            int next = cap ? cap * 2 : 64;
            md_example *grown = (md_example *)realloc(spec->items, (size_t)next * sizeof *grown);
            if (!grown) {
                free(markdown);
                free(html);
                free(section);
                break;
            }
            spec->items = grown;
            cap = next;
        }
        spec->items[spec->count++] = item;
        p = q ? q : q;
        if (!q) break;
    }
    free(data);
    return spec->count > 0;
}


static int md_render_example(const md_example *item, const yamd_md_options *options,
                             yamd_md_buf *out, yamd_md_document **doc_out) {
    yamd_md_document *doc;
    doc = yamd_md_parse(item->markdown, strlen(item->markdown), options);
    if (!doc) return 0;
    yamd_md_buf_init(out);
    yamd_md_render_html(doc, out);
    *doc_out = doc;
    return 1;
}

static void md_report_mismatch(const md_example *item, const yamd_md_buf *actual,
                               const yamd_md_document *doc) {
    yamd_md_buf dump;
    yamd_md_buf_init(&dump);
    yamd_md_dump(doc, &dump);
    yamd_test_note("example %d (%s)\n--- markdown ---\n%s--- expected ---\n%s--- actual ---\n%s"
                   "--- tree ---\n%s",
                   item->number, item->section ? item->section : "?",
                   item->markdown, item->html, actual->data ? actual->data : "",
                   dump.data ? dump.data : "");
    yamd_md_buf_free(&dump);
}

static int md_check_example(const md_example *item, int report) {
    yamd_md_options options;
    yamd_md_buf actual;
    yamd_md_document *doc = NULL;
    int ok;
    yamd_md_options_init(&options);
    if (!md_render_example(item, &options, &actual, &doc)) return 0;
    ok = strcmp(actual.data ? actual.data : "", item->html) == 0;
    if (!ok && report) md_report_mismatch(item, &actual, doc);
    yamd_md_buf_free(&actual);
    yamd_md_free(doc);
    return ok;
}

static int md_check_ranges(const yamd_md_node *node, size_t file_len, char *why, size_t cap) {
    const yamd_md_node *child;
    size_t previous_end = 0;
    int first = 1;
    if (node->start > node->end || node->end > file_len) {
        snprintf(why, cap, "%s [%llu,%llu) outside the document", yamd_md_type_name(node->type),
                 (unsigned long long)node->start, (unsigned long long)node->end);
        return 0;
    }
    for (child = node->first_child; child; child = child->next) {
        if (child->start < node->start || child->end > node->end) {
            snprintf(why, cap, "%s [%llu,%llu) outside %s [%llu,%llu)",
                     yamd_md_type_name(child->type), (unsigned long long)child->start,
                     (unsigned long long)child->end, yamd_md_type_name(node->type),
                     (unsigned long long)node->start, (unsigned long long)node->end);
            return 0;
        }
        if (!first && child->start < previous_end) {
            snprintf(why, cap, "%s starts at %llu before the previous sibling ends at %llu",
                     yamd_md_type_name(child->type), (unsigned long long)child->start,
                     (unsigned long long)previous_end);
            return 0;
        }
        if (!md_check_ranges(child, file_len, why, cap)) return 0;
        previous_end = child->end;
        first = 0;
    }
    return 1;
}

static const md_spec *md_get_gfm_spec(void) {
    static md_spec spec;
    static int loaded = 0;
    static int ok = 0;
    if (!loaded) {
        loaded = 1;
        ok = md_load_spec(YAMD_TEST_DATA_DIR "/gfm-0.29-extensions.json", &spec);
    }
    return ok ? &spec : NULL;
}

static const md_spec *md_get_typora_spec(void) {
    static md_spec spec;
    static int loaded = 0;
    static int ok = 0;
    if (!loaded) {
        loaded = 1;
        ok = md_load_spec(YAMD_TEST_DATA_DIR "/typora-extensions.json", &spec);
    }
    return ok ? &spec : NULL;
}

static const md_spec *md_get_spec(void) {
    static md_spec spec;
    static int loaded = 0;
    static int ok = 0;
    if (!loaded) {
        loaded = 1;
        ok = md_load_spec(YAMD_TEST_DATA_DIR "/commonmark-0.31.2.json", &spec);
    }
    return ok ? &spec : NULL;
}

static void case_spec_first(void) {
    const md_spec *spec = md_get_spec();
    YAMD_CHECK(spec != NULL);
    if (!spec || spec->count == 0) return;
    YAMD_CHECK_INT(spec->items[0].number, 1);
    YAMD_CHECK(md_check_example(&spec->items[0], 1));
}

static void case_spec_all(void) {
    const md_spec *spec = md_get_spec();
    int passed = 0;
    int i;
    int threshold;
    YAMD_CHECK(spec != NULL);
    if (!spec) return;
    for (i = 0; i < spec->count; i++) {
        if (md_check_example(&spec->items[i], 0)) {
            passed++;
        } else {
            fprintf(stderr, "FAIL %d %s", spec->items[i].number,
                    spec->items[i].section ? spec->items[i].section : "?");
            fputc(10, stderr);
            fflush(stderr);
        }
    }
    printf("CommonMark 0.31.2: %d/%d examples pass\n", passed, spec->count);
    threshold = spec->count;
    if (passed < threshold) {
        for (i = 0; i < spec->count; i++) {
            if (!md_check_example(&spec->items[i], 0)) {
                yamd_test_note("first failure follows");
                (void)md_check_example(&spec->items[i], 1);
                break;
            }
        }
    }
    YAMD_CHECK(passed >= threshold);
}

static void case_emphasis_section(void) {
    const md_spec *spec = md_get_spec();
    int passed = 0;
    int total = 0;
    int i;
    YAMD_CHECK(spec != NULL);
    if (!spec) return;
    for (i = 0; i < spec->count; i++) {
        if (!spec->items[i].section ||
            strcmp(spec->items[i].section, "Emphasis and strong emphasis") != 0) {
            continue;
        }
        total++;
        if (md_check_example(&spec->items[i], 0)) {
            passed++;
        } else {
            YAMD_CHECK(0);
            md_check_example(&spec->items[i], 1);
        }
    }
    printf("Emphasis: %d/%d examples pass\n", passed, total);
    YAMD_CHECK(total > 0 && passed == total);
}

static void case_chinese_emphasis(void) {
    static const struct {
        const char *markdown;
        const char *html;
    } cases[] = {
        { "前面**粗体**后面\n", "<p>前面<strong>粗体</strong>后面</p>\n" },
        { "中文*斜体*，标点\n", "<p>中文<em>斜体</em>，标点</p>\n" },
        { "**中文**与**英文**\n", "<p><strong>中文</strong>与<strong>英文</strong></p>\n" },
        { "中文_下划线_不生效\n", "<p>中文_下划线_不生效</p>\n" },
        { "前面~~删除~~后面\n", "<p>前面~~删除~~后面</p>\n" }
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        md_example item;
        yamd_md_options options;
        yamd_md_buf actual;
        yamd_md_document *doc = NULL;
        item.markdown = (char *)cases[i].markdown;
        item.html = (char *)cases[i].html;
        item.number = (int)i + 1;
        item.section = (char *)"中文相邻的强调";
        yamd_md_options_init(&options);
        YAMD_CHECK(md_render_example(&item, &options, &actual, &doc));
        if (actual.data || cases[i].html[0]) {
            int ok = strcmp(actual.data ? actual.data : "", cases[i].html) == 0;
            if (!ok) {
                YAMD_CHECK(0);
                md_report_mismatch(&item, &actual, doc);
            }
        }
        yamd_md_buf_free(&actual);
        yamd_md_free(doc);
    }
}

static void case_source_ranges(void) {
    const md_spec *spec = md_get_spec();
    int i;
    YAMD_CHECK(spec != NULL);
    if (!spec) return;
    for (i = 0; i < spec->count; i++) {
        yamd_md_options options;
        yamd_md_document *doc;
        yamd_md_options_init(&options);
        doc = yamd_md_parse(spec->items[i].markdown, strlen(spec->items[i].markdown), &options);
        if (!doc) {
            yamd_test_note("example %d did not parse", spec->items[i].number);
            YAMD_CHECK(0);
            continue;
        }
        {
            char why[256];
            if (!md_check_ranges(yamd_md_root_const(doc), strlen(spec->items[i].markdown), why,
                                 sizeof why)) {
                yamd_test_note("example %d (%s): %s", spec->items[i].number,
                               spec->items[i].section ? spec->items[i].section : "?", why);
                yamd_test_note("markdown: %s", spec->items[i].markdown);
                YAMD_CHECK(0);
            }
        }
        yamd_md_free(doc);
    }
}

static int md_gfm_section_wanted(const char *section) {
    if (!section) return 0;
    return strcmp(section, "Tables (extension)") == 0 ||
           strcmp(section, "Task list items (extension)") == 0 ||
           strcmp(section, "Strikethrough (extension)") == 0 ||
           strcmp(section, "Autolinks (extension)") == 0 ||
           strcmp(section, "Disallowed Raw HTML (extension)") == 0;
}

static void case_gfm_extensions(void) {
    const md_spec *spec = md_get_gfm_spec();
    yamd_md_options options;
    int passed = 0;
    int total = 0;
    int i;
    YAMD_CHECK(spec != NULL);
    if (!spec) return;
    yamd_md_options_gfm(&options);
    for (i = 0; i < spec->count; i++) {
        yamd_md_buf actual;
        yamd_md_document *doc = NULL;
        if (!md_gfm_section_wanted(spec->items[i].section)) continue;
        total++;
        if (!md_render_example(&spec->items[i], &options, &actual, &doc)) {
            yamd_test_note("example %d (%s) did not parse", spec->items[i].number,
                           spec->items[i].section);
            continue;
        }
        if (strcmp(actual.data ? actual.data : "", spec->items[i].html) == 0) {
            passed++;
        } else {
            YAMD_CHECK(0);
            yamd_test_note("example %d (%s)", spec->items[i].number, spec->items[i].section);
            md_report_mismatch(&spec->items[i], &actual, doc);
        }
        yamd_md_buf_free(&actual);
        yamd_md_free(doc);
    }
    printf("GFM extensions: %d/%d examples pass\n", passed, total);
    YAMD_CHECK(passed == total);
}

static void case_table_ranges(void) {
    const char *text = "| a | b |\n| --- | --- |\n| c | d |\n| e | f |\n";
    yamd_md_options options;
    yamd_md_document *doc;
    char why[256];
    yamd_md_options_gfm(&options);
    doc = yamd_md_parse(text, strlen(text), &options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    if (!md_check_ranges(yamd_md_root_const(doc), strlen(text), why, sizeof why)) {
        YAMD_CHECK(0);
        yamd_test_note("%s", why);
        {
            yamd_md_buf dump;
            yamd_md_buf_init(&dump);
            yamd_md_dump(doc, &dump);
            yamd_test_note("%s", dump.data ? dump.data : "");
            yamd_md_buf_free(&dump);
        }
    }
    yamd_md_free(doc);
}

static void md_check_with_options(const char *markdown, const yamd_md_options *options,
                                  const char *expected, const char *what) {
    yamd_md_buf actual;
    yamd_md_document *doc = NULL;
    md_example item;
    item.markdown = (char *)markdown;
    item.html = (char *)expected;
    item.number = 0;
    item.section = (char *)what;
    YAMD_CHECK(md_render_example(&item, options, &actual, &doc));
    if (strcmp(actual.data ? actual.data : "", expected) != 0) {
        YAMD_CHECK(0);
        yamd_test_note("%s", what);
        md_report_mismatch(&item, &actual, doc);
    }
    yamd_md_buf_free(&actual);
    yamd_md_free(doc);
}

static void md_check_typora(const char *markdown, const char *expected, const char *what) {
    yamd_md_options options;
    yamd_md_options_typora(&options);
    md_check_with_options(markdown, &options, expected, what);
}



static const yamd_md_node *md_find_type(const yamd_md_node *node, yamd_md_type type) {
    const yamd_md_node *child;
    if (!node) return NULL;
    if (node->type == type) return node;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *found = md_find_type(child, type);
        if (found) return found;
    }
    return NULL;
}


static void case_inline_mutation_guards(void) {
    yamd_md_options options;
    yamd_md_document *doc;
    char *long_label;
    size_t i;

    yamd_md_options_typora(&options);

    doc = yamd_md_parse("$a\nb$\n", 6, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_MATH_INLINE) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("~x~ ~~y~~ a~\n", 14, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_SUB) != NULL);
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_DEL) != NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("~x y\n", 5, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_SUB) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("~~y~~\n", 6, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_SUB) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("&#1114111;\n", 10, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        const yamd_md_node *text = md_find_type(yamd_md_root_const(doc), YAMD_MD_TEXT);
        YAMD_CHECK(text && text->literal_len == 4 &&
                   (unsigned char)text->literal[0] == 0xF4);
        yamd_md_free(doc);
    }

    long_label = (char *)malloc(2200);
    YAMD_CHECK(long_label != NULL);
    if (long_label) {
        size_t n = 0;
        long_label[n++] = '[';
        long_label[n++] = 'x';
        long_label[n++] = ']';
        long_label[n++] = '[';
        for (i = 0; i < 1000; i++) long_label[n++] = 'a';
        long_label[n++] = ']';
        long_label[n++] = '\n';
        long_label[n++] = '\n';
        long_label[n++] = '[';
        for (i = 0; i < 1000; i++) long_label[n++] = 'a';
        long_label[n++] = ']';
        long_label[n++] = ':';
        long_label[n++] = ' ';
        long_label[n++] = '/';
        long_label[n++] = 'u';
        long_label[n++] = '\n';
        doc = yamd_md_parse(long_label, n, &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
            yamd_md_free(doc);
        }
        free(long_label);
    }

    doc = yamd_md_parse("<1http://x>\n<@b.example>\n", 25, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("<\n<a@>\nwww\n", 11, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }

    md_check_typora(":smile:\n", "<p>😄</p>\n", "行首 Emoji 展开");
    md_check_typora("&#128512; &#12851200;\n", "<p>😀 &amp;#12851200;</p>\n",
                    "数字实体只接受合法位数");
    md_check_typora("www.example.com xwww.example.com\n",
                    "<p><a href=\"http://www.example.com\">www.example.com</a> "
                    "xwww.example.com</p>\n", "www 自动链接边界");
    md_check_typora("~x\n", "<p>~x</p>\n", "未闭合下标保持原文");
}


static yamd_md_document *md_parse_ref_label(size_t n, const yamd_md_options *options) {
    char *text = (char *)malloc(n * 2 + 32);
    yamd_md_document *doc;
    size_t p = 0;
    size_t i;
    if (!text) return NULL;
    text[p++] = '[';
    text[p++] = 'x';
    text[p++] = ']';
    text[p++] = '[';
    for (i = 0; i < n; i++) text[p++] = 'a';
    text[p++] = ']';
    text[p++] = '\n';
    text[p++] = '\n';
    text[p++] = '[';
    for (i = 0; i < n; i++) text[p++] = 'a';
    text[p++] = ']';
    text[p++] = ':';
    text[p++] = ' ';
    text[p++] = '/';
    text[p++] = 'u';
    text[p++] = '\n';
    doc = yamd_md_parse(text, p, options);
    free(text);
    return doc;
}

static void case_link_autolink_edges(void) {
    yamd_md_options options;
    yamd_md_document *doc;
    const yamd_md_node *link;

    yamd_md_options_typora(&options);

    doc = yamd_md_parse("<\n<>\n", 5, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("<a@b.example>\n", 14, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        link = md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK);
        YAMD_CHECK(link != NULL);
        if (link) YAMD_CHECK_STR(link->url, "mailto:a@b.example");
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("www.\n", 5, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("www.example.com\n", 16, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        link = md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK);
        YAMD_CHECK(link != NULL);
        if (link) YAMD_CHECK_STR(link->url, "http://www.example.com");
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("http://\n", 7, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }

    doc = yamd_md_parse("http://example.com.\n", 19, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        link = md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK);
        YAMD_CHECK(link != NULL);
        if (link) {
            YAMD_CHECK_STR(link->url, "http://example.com");
            YAMD_CHECK(link->end < 19);
        }
        yamd_md_free(doc);
    }

    doc = md_parse_ref_label(999, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) != NULL);
        yamd_md_free(doc);
    }

    doc = md_parse_ref_label(1000, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
        yamd_md_free(doc);
    }
}


static void case_autolink_entity_edges(void) {
    static const struct {
        const char *markdown;
        const char *needle;
        int present;
    } cases[] = {
        { "http://a.example/?x=&#12851200;\n", "&#12851200;", 0 },
        { "http://a.example/?x=&#128512;\n", "&#128512", 1 },
        { "http://a.example/?x=&#x1234567;\n", "&#x1234567", 0 },
        { "http://a.example/?x=&#x10FFFF;\n", "&#x10FFFF", 1 },
    };
    yamd_md_options options;
    size_t i;

    yamd_md_options_typora(&options);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        yamd_md_document *doc = yamd_md_parse(cases[i].markdown,
                                              strlen(cases[i].markdown), &options);
        const yamd_md_node *link;
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        link = md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK);
        YAMD_CHECK(link != NULL);
        if (link) {
            const char *url = link->url ? link->url : "";
            if (cases[i].present) {
                if (strstr(url, cases[i].needle) == NULL) yamd_test_note("url=%s needle=%s", url, cases[i].needle);
                YAMD_CHECK(strstr(url, cases[i].needle) != NULL);
            } else {
                YAMD_CHECK(strstr(url, cases[i].needle) == NULL);
            }
        }
        yamd_md_free(doc);
    }

    {
        yamd_md_document *doc = yamd_md_parse("<a@b!>\n", 7, &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
            yamd_md_free(doc);
        }
    }

    {
        yamd_md_document *doc = yamd_md_parse("<a@b@c>\n", 8, &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK) == NULL);
            yamd_md_free(doc);
        }
    }
}


static void case_html_inline_edges(void) {
    static const char *const inputs[] = {
        "x <a\n",
        "x <a \n",
        "x <a href=\"\n",
        "x <a href='\n",
        "x <a href=\"x\n",
        "x <a href=\n",
        "x <a !\n",
        "x <a b==\n",
        "x <!DOCTYPE\n",
        "x <!-- unclosed\n",
        "x <?unclosed\n",
        "x <![CDATA[unclosed\n",
    };
    yamd_md_options options;
    size_t i;

    yamd_md_options_typora(&options);
    for (i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
        yamd_md_document *doc = yamd_md_parse(inputs[i], strlen(inputs[i]), &options);
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_HTML_INLINE) == NULL);
        YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_HTML_BLOCK) == NULL);
        yamd_md_free(doc);
    }
}


static void case_buf_empty_append(void) {
    yamd_md_buf buf;
    yamd_md_buf_init(&buf);
    YAMD_CHECK(yamd_md_buf_append(&buf, "", 0) == 1);
    YAMD_CHECK(buf.len == 0);
    YAMD_CHECK(yamd_md_buf_puts(&buf, "x") == 1);
    YAMD_CHECK(buf.len == 1 && buf.data && buf.data[0] == 'x');
    yamd_md_buf_free(&buf);
    YAMD_CHECK(md_test_ctx_append_empty() == 1);
}


static void case_alloc_failure_edges(void) {
    static const char text[] =
        "---\ntitle: fail\n---\n# H\n\n> [!NOTE]\n> alert\n\n- [x] task\n\n"
        "| a | b |\n| --- | --- |\n| 1 | 2 |\n\n"
        "~~del~~ ==hi== H~2~O X^2^ :smile:\n\n[^n]: note\n\nref[^n]\n\n"
        "[TOC]\n\n$x$\n\n$$\ny\n$$\n\n```mermaid\ngraph TD; A-->B;\n```\n\n"
        "www.example.com\n";
    yamd_md_options options;
    long n;
    int saw_failure = 0;

    yamd_md_options_typora(&options);
    for (n = 1; n <= 400; n++) {
        yamd_md_document *doc;
        char why[128];
        md_test_fail_alloc_after(n);
        doc = yamd_md_parse(text, sizeof text - 1, &options);
        md_test_fail_alloc_after(-1);
        if (!doc) {
            saw_failure = 1;
            continue;
        }
        if (!md_check_ranges(yamd_md_root_const(doc), sizeof text - 1, why, sizeof why)) {
            YAMD_CHECK(0);
            yamd_md_free(doc);
            return;
        }
        yamd_md_free(doc);
    }
    YAMD_CHECK(saw_failure);
}

static void case_front_matter(void) {
    const char *text = "---\ntitle: Test\ntags:\n  - a\n---\n# Hello\n";
    yamd_md_options options;
    yamd_md_document *doc;
    const yamd_md_node *node;
    md_check_typora(text, "<h1 id=\"hello\">Hello</h1>\n", "Front Matter 后的正文正常渲染");
    yamd_md_options_typora(&options);
    doc = yamd_md_parse(text, strlen(text), &options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    node = yamd_md_root_const(doc)->first_child;
    YAMD_CHECK(node && node->type == YAMD_MD_FRONT_MATTER);
    if (node) {
        YAMD_CHECK_STR(node->literal, "title: Test\ntags:\n  - a\n");
        YAMD_CHECK(node->next && node->next->type == YAMD_MD_HEADING);
    }
    yamd_md_free(doc);
    md_check_typora("# Hi\n\n---\n", "<h1 id=\"hi\">Hi</h1>\n<hr />\n",
                    "非首行的 --- 仍是分隔线");
}

static void case_admonitions(void) {
    md_check_typora("> [!NOTE]\n> Useful information.\n",
                    "<div class=\"admonition note\">\n"
                    "<p class=\"admonition-title\">Note</p>\n"
                    "<p>Useful information.</p>\n"
                    "</div>\n",
                    "NOTE 提示块");
    md_check_typora("> [!WARNING]\n> Be careful.\n",
                    "<div class=\"admonition warning\">\n"
                    "<p class=\"admonition-title\">Warning</p>\n"
                    "<p>Be careful.</p>\n"
                    "</div>\n",
                    "WARNING 提示块");
    md_check_typora("> [!NOTE] text\n",
                    "<blockquote>\n<p>[!NOTE] text</p>\n</blockquote>\n",
                    "标记后有文字时不当作提示块");
}

static void case_inline_extensions(void) {
    md_check_typora("H~2~O\n", "<p>H<sub>2</sub>O</p>\n", "下标");
    md_check_typora("X^2^\n", "<p>X<sup>2</sup></p>\n", "上标");
    md_check_typora("这是==高亮==文字\n", "<p>这是<mark>高亮</mark>文字</p>\n", "高亮");
    md_check_typora("~~删除~~\n", "<p><del>删除</del></p>\n", "删除线不被下标干扰");
    md_check_typora("==未闭合\n", "<p>==未闭合</p>\n", "未闭合的高亮标记保持原文");
    md_check_typora(":smile: 和 :rocket:\n", "<p>😄 和 🚀</p>\n", "Emoji 名称表");
    md_check_typora(":not-an-emoji:\n", "<p>:not-an-emoji:</p>\n", "未知 Emoji 名称保持原文");
}

static void case_footnotes(void) {
    md_check_typora(
        "正文[^1]与[^note]。\n\n[^1]: 第一条脚注\n[^note]: 第二条脚注\n",
        "<p>正文<sup><a href=\"#fn:1\" id=\"fnref:1\">1</a></sup>与"
        "<sup><a href=\"#fn:note\" id=\"fnref:note\">2</a></sup>。</p>\n"
        "<hr />\n<ol>\n"
        "<li id=\"fn:1\">第一条脚注 <a href=\"#fnref:1\">↩</a></li>\n"
        "<li id=\"fn:note\">第二条脚注 <a href=\"#fnref:note\">↩</a></li>\n"
        "</ol>\n",
        "脚注引用按定义顺序编号");
    md_check_typora(
        "引用[^a]\n\n[^a]: first\n    second\n",
        "<p>引用<sup><a href=\"#fn:a\" id=\"fnref:a\">1</a></sup></p>\n"
        "<hr />\n<ol>\n<li id=\"fn:a\">first\nsecond <a href=\"#fnref:a\">↩</a></li>\n"
        "</ol>\n",
        "脚注定义的续行");
    md_check_typora("正文[^missing]\n", "<p>正文[^missing]</p>\n",
                    "没有定义的脚注引用保持原文");
}

static void case_toc(void) {
    md_check_typora(
        "[TOC]\n\n# 一级标题\n## 二级 A\n### 三级\n## 二级 B\n",
        "<ul>\n"
        "<li><a href=\"#一级标题\">一级标题</a>\n"
        "<ul>\n"
        "<li><a href=\"#二级-a\">二级 A</a>\n"
        "<ul>\n"
        "<li><a href=\"#三级\">三级</a></li>\n"
        "</ul>\n"
        "</li>\n"
        "<li><a href=\"#二级-b\">二级 B</a></li>\n"
        "</ul>\n"
        "</li>\n"
        "</ul>\n"
        "<h1 id=\"一级标题\">一级标题</h1>\n"
        "<h2 id=\"二级-a\">二级 A</h2>\n"
        "<h3 id=\"三级\">三级</h3>\n"
        "<h2 id=\"二级-b\">二级 B</h2>\n",
        "目录的嵌套层级与标题锚点");
    md_check_typora(
        "[toc]\n\n# Hello *World*\n# Hello *World*\n",
        "<ul>\n"
        "<li><a href=\"#hello-world\">Hello World</a></li>\n"
        "<li><a href=\"#hello-world-1\">Hello World</a></li>\n"
        "</ul>\n"
        "<h1 id=\"hello-world\">Hello <em>World</em></h1>\n"
        "<h1 id=\"hello-world-1\">Hello <em>World</em></h1>\n",
        "小写标记、纯文本目录项与重复标题去重");
    md_check_typora("[TOC]\n", "", "没有标题时目录不输出内容");
}

static void case_math(void) {
    md_check_typora("质能方程 $E=mc^2$。\n",
                    "<p>质能方程 <span class=\"math\">E=mc^2</span>。</p>\n",
                    "行内公式");
    md_check_typora("$$\na^2 + b^2 = c^2\n$$\n",
                    "<div class=\"math\">a^2 + b^2 = c^2\n</div>\n", "块级公式");
    md_check_typora("价格 \\$5 与 $x$\n",
                    "<p>价格 $5 与 <span class=\"math\">x</span></p>\n",
                    "转义的美元符号不进入公式");
    md_check_typora("$x\n", "<p>$x</p>\n", "未闭合的行内公式保持原文");
    md_check_typora("$$\n$$\n", "<div class=\"math\"></div>\n", "空公式块");
}

static void case_diagrams(void) {
    md_check_typora("```mermaid\ngraph TD; A-->B;\n```\n",
                    "<div class=\"diagram mermaid\">graph TD; A--&gt;B;\n</div>\n",
                    "mermaid 图表块");
    md_check_typora("```flow\nst=>start: Start\n```\n",
                    "<div class=\"diagram flow\">st=&gt;start: Start\n</div>\n",
                    "flow 图表块");
    md_check_typora("```python\nprint(1)\n```\n",
                    "<pre><code class=\"language-python\">print(1)\n</code></pre>\n",
                    "未知语言仍是普通代码块");
    md_check_typora("```\nplain\n```\n", "<pre><code>plain\n</code></pre>\n",
                    "无信息字符串仍是普通代码块");
}

static void case_strict_mode(void) {
    const char *markdown =
        "---\ntitle: x\n...\n\n# 标题\n\n[TOC]\n\n==高亮== 和 :smile:\n\n"
        "> [!NOTE]\n> 提示\n";
    yamd_md_options normal;
    yamd_md_options strict;
    yamd_md_options_typora(&normal);
    yamd_md_options_typora(&strict);
    strict.strict = 1;
    md_check_with_options(
        markdown, &normal,
        "<h1 id=\"标题\">标题</h1>\n"
        "<ul>\n<li><a href=\"#标题\">标题</a></li>\n</ul>\n"
        "<p><mark>高亮</mark> 和 😄</p>\n"
        "<div class=\"admonition note\">\n"
        "<p class=\"admonition-title\">Note</p>\n"
        "<p>提示</p>\n"
        "</div>\n",
        "Typora 方言下的 Front Matter、目录、高亮、Emoji 与提示块");
    md_check_with_options(
        markdown, &strict,
        "<hr />\n"
        "<p>title: x\n...</p>\n"
        "<h1>标题</h1>\n"
        "<p>[TOC]</p>\n"
        "<p>==高亮== 和 :smile:</p>\n"
        "<blockquote>\n<p>[!NOTE]\n提示</p>\n</blockquote>\n",
        "严格模式关闭 Typora 方言扩展");
    md_check_with_options("~~del~~\n", &strict, "<p><del>del</del></p>\n",
                          "严格模式仍保留 GFM 删除线");
}

static void case_typora_suite(void) {
    const md_spec *spec = md_get_typora_spec();
    yamd_md_options options;
    int passed = 0;
    int reported = 0;
    int i;
    YAMD_CHECK(spec != NULL);
    if (!spec) return;
    yamd_md_options_typora(&options);
    for (i = 0; i < spec->count; i++) {
        yamd_md_buf actual;
        yamd_md_document *doc = NULL;
        if (!md_render_example(&spec->items[i], &options, &actual, &doc)) {
            if (reported++ < 5) {
                yamd_test_note("example %d (%s) did not parse", spec->items[i].number,
                               spec->items[i].section ? spec->items[i].section : "?");
            }
            continue;
        }
        if (strcmp(actual.data ? actual.data : "", spec->items[i].html) == 0) {
            passed++;
        } else {
            fprintf(stderr, "FAIL %d %s", spec->items[i].number,
                    spec->items[i].section ? spec->items[i].section : "?");
            fputc(10, stderr);
            if (reported++ < 5) {
                YAMD_CHECK(0);
                md_report_mismatch(&spec->items[i], &actual, doc);
            }
        }
        yamd_md_buf_free(&actual);
        yamd_md_free(doc);
    }
    printf("Typora extensions: %d/%d examples pass\n", passed, spec->count);
    YAMD_CHECK(passed == spec->count);
}

static void case_tree_shape(void) {
    const char *text = "# 标题\n\n> 引用\n\n- a\n- b\n\n[x](https://example.com \"t\")\n";
    yamd_md_options options;
    yamd_md_document *doc;
    const yamd_md_node *node;
    yamd_md_options_gfm(&options);
    doc = yamd_md_parse(text, strlen(text), &options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    node = yamd_md_root_const(doc)->first_child;
    YAMD_CHECK(node && node->type == YAMD_MD_HEADING);
    if (node) YAMD_CHECK_INT(node->level, 1);
    if (node) node = node->next;
    YAMD_CHECK(node && node->type == YAMD_MD_BLOCK_QUOTE);
    if (node) node = node->next;
    YAMD_CHECK(node && node->type == YAMD_MD_LIST);
    if (node) {
        YAMD_CHECK_INT(node->tight, 1);
        YAMD_CHECK(node->first_child && node->first_child->next);
    }
    if (node) node = node->next;
    YAMD_CHECK(node && node->type == YAMD_MD_PARAGRAPH);
    if (node) {
        const yamd_md_node *link = node->first_child;
        YAMD_CHECK(link && link->type == YAMD_MD_LINK);
        if (link) {
            YAMD_CHECK_STR(link->url, "https://example.com");
            YAMD_CHECK_STR(link->title, "t");
        }
    }
    yamd_md_free(doc);
}

static void case_complexity_limit(void) {
    yamd_md_options options;
    yamd_md_document *doc;
    char *text;
    size_t len = 0;
    size_t i, d;
    char why[128];

    yamd_md_options_gfm(&options);
    text = (char *)malloc(200u * 420u);
    YAMD_CHECK(text != NULL);
    if (!text) return;
    for (i = 0; i < 200; i++) {
        for (d = 0; d < i; d++) {
            text[len++] = ' ';
            text[len++] = ' ';
        }
        text[len++] = '-';
        text[len++] = ' ';
        text[len++] = 'x';
        text[len++] = '\n';
    }
    doc = yamd_md_parse(text, len, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(yamd_md_truncated(doc) != 0);
        YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), len, why, sizeof why));
        yamd_md_free(doc);
    }
    free(text);

    len = (1u << 20) + 16u;
    text = (char *)malloc(len);
    YAMD_CHECK(text != NULL);
    if (!text) return;
    memset(text, 'a', len);
    doc = yamd_md_parse(text, len, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(yamd_md_truncated(doc) != 0);
        YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), len, why, sizeof why));
        yamd_md_free(doc);
    }
    free(text);

    doc = yamd_md_parse("# ok\n", 5, &options);
    YAMD_CHECK(doc != NULL);
    if (doc) {
        YAMD_CHECK(yamd_md_truncated(doc) == 0);
        yamd_md_free(doc);
    }
}


static void case_option_matrix(void) {
    static const char text[] =
        "---\ntitle: matrix\n---\n\n# H\n\n> [!NOTE]\n> note\n\n"
        "- [x] task\n- a\n\n| a | b |\n| --- | --- |\n| 1 | 2 |\n\n"
        "~~del~~ ==hi== H~2~O X^2^ :smile:\n\n[^n]: note\n\nref[^n]\n\n"
        "[TOC]\n\n$x$\n\n$$\ny\n$$\n\n```mermaid\ngraph TD; A-->B;\n```\n\n"
        "www.example.com\n";
    yamd_md_options options;
    unsigned mask;
    char why[128];

    for (mask = 0; mask < 4096u; mask++) {
        yamd_md_document *doc;
        yamd_md_options_typora(&options);
        options.strict = (mask & 1u) != 0;
        options.front_matter = (mask & 2u) != 0;
        options.admonitions = (mask & 4u) != 0;
        options.highlight = (mask & 8u) != 0;
        options.subscript = (mask & 16u) != 0;
        options.superscript = (mask & 32u) != 0;
        options.emoji = (mask & 64u) != 0;
        options.footnotes = (mask & 128u) != 0;
        options.toc = (mask & 256u) != 0;
        options.math = (mask & 512u) != 0;
        options.diagrams = (mask & 1024u) != 0;
        options.tables = (mask & 2048u) != 0;
        doc = yamd_md_parse(text, sizeof text - 1, &options);
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        if (!md_check_ranges(yamd_md_root_const(doc), sizeof text - 1, why, sizeof why)) {
            YAMD_CHECK(0);
            yamd_md_free(doc);
            return;
        }
        yamd_md_free(doc);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-MD-001", "规范首例：CommonMark 第 1 个示例的 HTML 与规范一致", 2, case_spec_first },
    { "TC-MD-002", "规范全集：CommonMark 0.31.2 的 652 个示例全部通过", 2, case_spec_all },
    { "TC-MD-010", "源码范围：全部示例满足不变量 I2（包含且不重叠）", 2, case_source_ranges },
    { "TC-MD-003", "行内强调：规范中强调相关的 132 个示例全部通过", 2, case_emphasis_section },
    { "TC-MD-004", "GFM 扩展：表格、任务列表、删除线、裸链接与 tagfilter 的 24 个示例全部通过", 2, case_gfm_extensions },
    { "TC-MD-014", "Front Matter：文档开头的元数据区与正文分离", 1, case_front_matter },
    { "TC-MD-017", "提示块：NOTE、WARNING 与标记后文字的边界", 1, case_admonitions },
    { "TC-MD-018", "可选行内扩展：下标、上标与高亮，且不破坏删除线", 1, case_inline_extensions },
    { "TC-MD-016", "目录：嵌套层级、标题锚点、重复标题去重与空目录", 1, case_toc },
    { "TC-MD-007", "严格模式：同一输入在 Typora 与严格模式下结果不同", 1, case_strict_mode },
    { "TC-MD-005", "Typora 扩展测试集：300 个方言示例全部通过", 2, case_typora_suite },
    { "TC-MD-022", "公式：行内公式、块级公式、转义与未闭合边界", 1, case_math },
    { "TC-MD-023", "图表：mermaid、flow 与普通代码块的回退", 1, case_diagrams },
    { "TC-MD-015", "脚注：定义、引用编号、续行与未定义引用", 1, case_footnotes },
    { "TC-MD-006", "中文相邻强调：前后不留空格的中文内容范围正确", 2, case_chinese_emphasis },
    { "TC-MD-INLINE-MUT", "行内变异守卫：公式换行、下标边界、长标签、autolink 与实体", 1, case_inline_mutation_guards },
    { "TC-MD-LINK-EDGE", "链接边界：空尖括号、email/www autolink、末尾标点与 999/1000 字符 label", 1, case_link_autolink_edges },
    { "TC-MD-AUTOLINK-ENTITY", "autolink 实体边界：十进制/十六进制位数与重复 @ 的 email", 1, case_autolink_entity_edges },
    { "TC-MD-HTML-EDGE", "HTML 行内边界：截断标签、属性、注释、PI 与 CDATA", 1, case_html_inline_edges },
    { "TC-MD-BUF-EMPTY", "缓冲区边界：空 append 返回成功且不改变长度", 1, case_buf_empty_append },
    { "TC-MD-ALLOC-FAIL", "分配失败注入：第 N 次分配失败时安全返回或保持 I2", 1, case_alloc_failure_edges },
    { "TC-MD-LIMIT", "复杂度上限：深层嵌套与超长单行安全截断，普通输入不受影响", 1, case_complexity_limit },
    { "TC-MD-OPTIONS", "选项矩阵：Typora/GFM 选项的 4096 种组合均可解析且满足 I2", 1, case_option_matrix },
    { "TC-MD-M2-TREE", "语法树：标题、引用、列表与链接的节点类型和属性", 1, case_tree_shape },
    { "TC-MD-TABLE-RANGE", "表格源码范围：表头与数据行满足不变量 I2", 1, case_table_ranges },
};

const yamd_test_suite yamd_suite_md = { "md", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
