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
    /* FR-MD-001, FR-MD-002, FR-MD-003, FR-MD-005, FR-MD-006, FR-MD-008, FR-MD-009, FR-MD-010, FR-MD-011, FR-MD-012, FR-MD-025 */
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
    /* FR-MD-005 */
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
    /* FR-MD-024 */
    static const struct {
        const char *markdown;
        const char *html;
    } cases[] = {
        { "前面**粗体**后面\n", "<p>前面<strong>粗体</strong>后面</p>\n" },
        { "中文*斜体*，标点\n", "<p>中文<em>斜体</em>，标点</p>\n" },
        { "**中文**与**英文**\n", "<p><strong>中文</strong>与<strong>英文</strong></p>\n" },
        { "中文_下划线_不生效\n", "<p>中文_下划线_不生效</p>\n" },
        { "中文_斜体_。\n", "<p>中文_斜体_。</p>\n" },
        { "前面~~删除~~后面\n", "<p>前面~~删除~~后面</p>\n" },
        /* CJK-friendly emphasis (CommonMark issue 650): punctuation inside a
         * strong span no longer blocks the closing delimiter when the text
         * around it is CJK, and CJK neighbours relax flanking next to
         * non-CJK punctuation too. ASCII/Latin behaviour stays CommonMark. */
        { "**产品结论：**后续\n", "<p><strong>产品结论：</strong>后续</p>\n" },
        { "**产品结论：**\n", "<p><strong>产品结论：</strong></p>\n" },
        { "**abc：**def\n", "<p><strong>abc：</strong>def</p>\n" },
        { "**结论。**后文\n", "<p><strong>结论。</strong>后文</p>\n" },
        { "**注意！**请勿关闭\n", "<p><strong>注意！</strong>请勿关闭</p>\n" },
        { "这是**（重点）**内容\n", "<p>这是<strong>（重点）</strong>内容</p>\n" },
        { "a**（重点）**后续\n", "<p>a<strong>（重点）</strong>后续</p>\n" },
        { "**（重点）**a\n", "<p><strong>（重点）</strong>a</p>\n" },
        { "中文**\"quoted\"**后续\n", "<p>中文<strong>&quot;quoted&quot;</strong>后续</p>\n" },
        { "中文**“引用”**后文\n", "<p>中文<strong>“引用”</strong>后文</p>\n" },
        { "中文**“引用”**English\n", "<p>中文**“引用”**English</p>\n" },
        { "**注意:**文字\n", "<p><strong>注意:</strong>文字</p>\n" },
        { "**注意:**word\n", "<p>**注意:**word</p>\n" },
        { "日本語**注意：**後続\n", "<p>日本語<strong>注意：</strong>後続</p>\n" },
        { "__产品结论：__\n", "<p><strong>产品结论：</strong></p>\n" },
        { "__产品结论：__后续\n", "<p>__产品结论：__后续</p>\n" },
        { "中文__产品结论：__后续\n", "<p>中文__产品结论：__后续</p>\n" }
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
    /* FR-MD-001, FR-MD-005, FR-MD-006, FR-MD-009, FR-MD-013, FR-MD-021 */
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
    /* FR-MD-018, FR-MD-025 */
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

    doc = yamd_md_parse("~x~ ~~y~~ a~\n", 13, &options);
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
    /* FR-MD-006 */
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

static void case_alloc_return_edges(void) {
    /* Every inline allocation-failure check must answer "not handled" (0) when
     * its allocation fails; the failure is then reported once at document
     * level. The control run reaches the same allocation without injection and
     * returns 1, so a flipped 0/1 cannot hide behind the document result.
     * fail_after is how many allocations must succeed before the failing one. */
    static const struct {
        int site;
        long fail_after;
    } sites[] = {
        { 1, 0 },  { 2, 0 },  { 3, 0 },  { 4, 1 },  { 5, 0 },  { 6, 1 },  { 7, 1 },
        { 8, 0 },  { 9, 0 },  { 10, 1 }, { 11, 0 }, { 12, 0 }, { 13, 1 }, { 14, 0 },
        { 15, 0 }, { 16, 1 }, { 17, 0 }, { 18, 0 }, { 19, 2 }, { 20, 0 }, { 21, 0 },
        { 22, 0 }, { 23, 0 }, { 24, 0 }, { 25, 1 }, { 26, 1 }, { 27, 3 }, { 28, 2 },
        { 29, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        int control = md_test_inline_alloc_site(sites[i].site, -1);
        int failed = md_test_inline_alloc_site(sites[i].site, sites[i].fail_after);
        md_test_fail_alloc_after(-1);
        YAMD_CHECK_INT(control, 1);
        YAMD_CHECK_INT(failed, 0);
        if (control != 1 || failed != 0) {
            yamd_test_note("inline allocation site %d, fail_after %ld: control %d, failed %d",
                           sites[i].site, sites[i].fail_after, control, failed);
        }
    }
}

static void case_block_edges(void) {
    /* FR-MD-011 */
    yamd_md_options options;
    char why[128];
    size_t i;

    yamd_md_options_typora(&options);

    /* A line break is a line break: LF, CRLF and CR documents hold the same
     * text, so their blocks hold the same literals. A line ending left in a
     * literal is a stray character at the end of every line - visible, and
     * invisible to every test that only ever wrote LF (found by the `cr`
     * mutation of the memchr line scan, docs/verification/m3-progress.md). */
    {
        static const char *const endings[] = { "\n", "\r\n", "\r" };
        for (i = 0; i < sizeof endings / sizeof endings[0]; i++) {
            char text[256];
            yamd_md_document *doc;
            const yamd_md_node *block;
            int paragraphs = 0;
            size_t used = 0;
            const char *eol = endings[i];
            size_t eol_len = strlen(eol);
            static const char *const lines[] = { "para *b*", "", "- one", "- two" };
            size_t k;

            for (k = 0; k < sizeof lines / sizeof lines[0]; k++) {
                size_t len = strlen(lines[k]);
                memcpy(text + used, lines[k], len);
                used += len;
                memcpy(text + used, eol, eol_len);
                used += eol_len;
            }
            doc = yamd_md_parse(text, used, &options);
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            for (block = yamd_md_root_const(doc)->first_child; block; block = block->next) {
                if (block->type == YAMD_MD_PARAGRAPH) {
                    paragraphs++;
                    YAMD_CHECK(block->literal != NULL);
                    if (block->literal) {
                        YAMD_CHECK_INT((int)block->literal_len, 9);
                        YAMD_CHECK(memcmp(block->literal, "para *b*\n", 9) == 0);
                    }
                }
            }
            YAMD_CHECK_INT(paragraphs, 1);
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), used, why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* HTML block tag attribute scanning: quoted and unquoted attribute
     * values, and the '<' / '"' / '\'' / '=' rejection inside an unquoted
     * value (md_block.c md_scan_open_tag). */
    {
        static const char *const inputs[] = {
            "<custom a=b>\n",
            "<custom a=<x>\n",
            "<custom a==b>\n",
            "<custom a=\"b\">\n",
            "<custom a='b'>\n",
            "<custom a=\"b>\n",
            "<custom a='b>\n",
            "<custom a=b c>\n",
            "<custom 1=b>\n",
        };
        for (i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
            yamd_md_document *doc =
                yamd_md_parse(inputs[i], strlen(inputs[i]), &options);
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(inputs[i]),
                                       why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* A table is ended by a following line whose marker is not a table row. */
    {
        static const char *const lines[] = {
            "# heading\n",
            "> quote\n",
            "<tag>\n",
            "`code`\n",
            "~~del~~\n",
            "***\n",
            "- item\n",
            "* item\n",
            "_ item\n",
            "1. one\n",
            "1) one\n",
        };
        for (i = 0; i < sizeof lines / sizeof lines[0]; i++) {
            const char *text = "| a | b |\n| - | - |\n| 1 | 2 |\n";
            size_t tlen = strlen(text);
            char *full = (char *)malloc(tlen + strlen(lines[i]) + 1);
            yamd_md_document *doc;
            YAMD_CHECK(full != NULL);
            if (!full) continue;
            memcpy(full, text, tlen);
            memcpy(full + tlen, lines[i], strlen(lines[i]) + 1);
            doc = yamd_md_parse(full, tlen + strlen(lines[i]), &options);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE) != NULL);
                YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc),
                                           tlen + strlen(lines[i]), why, sizeof why));
                yamd_md_free(doc);
            }
            free(full);
        }
    }

    /* A thematic break after a table closes the table at the last row. */
    {
        const char *text = "| a | b |\n| - | - |\n| 1 | 2 |\n***\n";
        size_t tlen = strlen("| a | b |\n| - | - |\n| 1 | 2 |\n");
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            const yamd_md_node *table =
                md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE);
            YAMD_CHECK(table != NULL);
            if (table) {
                YAMD_CHECK_INT((long long)table->end <= (long long)tlen, 1);
                if ((long long)table->end > (long long)tlen) {
                    yamd_test_note("table end %llu past the thematic break at %llu",
                                   (unsigned long long)table->end,
                                   (unsigned long long)tlen);
                }
            }
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_THEMATIC_BREAK) != NULL);
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(text), why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* '***x' is not a thematic break: the marker count reaches 3 but the scan
     * does not reach the line end, so the k >= line_end half of the guard is
     * false and the table keeps the line. Pinning this keeps the && -> ||
     * mutation observable. */
    {
        const char *text = "| a | b |\n| - | - |\n| 1 | 2 |\n***x\n";
        size_t tlen = strlen("| a | b |\n| - | - |\n| 1 | 2 |\n");
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            const yamd_md_node *table =
                md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE);
            YAMD_CHECK(table != NULL);
            if (table) {
                YAMD_CHECK_INT((long long)table->end > (long long)tlen, 1);
                if ((long long)table->end <= (long long)tlen) {
                    yamd_test_note("table end %llu did not absorb '***x' at %llu",
                                   (unsigned long long)table->end,
                                   (unsigned long long)tlen);
                }
            }
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_PARAGRAPH) == NULL);
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(text), why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* Front matter start rejected by a non-blank character after '---'. */
    {
        const char *text = "---x\n# H\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_FRONT_MATTER) == NULL);
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(text), why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* yamd_md_parse / yamd_md_dump null guards. */
    {
        yamd_md_buf buf;
        YAMD_CHECK(yamd_md_parse(NULL, 5, &options) == NULL);
        yamd_md_buf_init(&buf);
        yamd_md_dump(NULL, &buf);
        yamd_md_buf_free(&buf);
    }

    /* A table is ended by a following ordered-list marker (digit + ./)). */
    {
        const char *text = "| a | b |\n| - | - |\n| 1 | 2 |\n1. one\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE) != NULL);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LIST) != NULL);
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(text), why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* Trailing whitespace after a block-start marker. */
    {
        static const char *const inputs[] = {
            "---\ntitle: x\n---   \n# H\n",
            "$$  \na^2\n$$\n",
            "[TOC]  \n",
        };
        for (i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
            yamd_md_document *doc =
                yamd_md_parse(inputs[i], strlen(inputs[i]), &options);
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(inputs[i]),
                                       why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* Code fence info strings: trailing whitespace and unknown words. */
    {
        static const char *const inputs[] = {
            "```mermaid \ngraph TD; A-->B;\n```\n",
            "```flow\tst=>start\n```\n",
            "```python\nprint(1)\n```\n",
            "```unknown\ntext\n```\n",
        };
        for (i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
            yamd_md_document *doc =
                yamd_md_parse(inputs[i], strlen(inputs[i]), &options);
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(doc), strlen(inputs[i]),
                                       why, sizeof why));
            yamd_md_free(doc);
        }
    }

    /* yamd_md_update input guards. */
    {
        yamd_md_document *doc = yamd_md_parse("# a\n", 4, &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK_INT(yamd_md_update(NULL, "x", 1, 0, 0), 0);
            YAMD_CHECK_INT(yamd_md_update(doc, NULL, 1, 0, 0), 0);
            YAMD_CHECK_INT(yamd_md_update(doc, "x", 1, 5, 2), 0);
            YAMD_CHECK_INT(yamd_md_update(doc, "# a\n", 4, 0, 4), 1);
            yamd_md_free(doc);
        }
    }

    /* toc / footnotes force a document-wide full reparse. */
    {
        yamd_md_options gfm;
        yamd_md_options_gfm(&gfm);
        gfm.toc = 1;
        {
            yamd_md_document *doc = yamd_md_parse("# a\n", 4, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK_INT(yamd_md_update(doc, "# a\n", 4, 0, 0), 1);
                yamd_md_free(doc);
            }
        }
        gfm.toc = 0;
        gfm.footnotes = 1;
        {
            yamd_md_document *doc = yamd_md_parse("# a\n", 4, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK_INT(yamd_md_update(doc, "# a\n", 4, 0, 0), 1);
                yamd_md_free(doc);
            }
        }
    }

    /* A long document with no top-level block takes the full-reparse path
     * through the first-child guard; a truncated document does too. */
    {
        yamd_md_options gfm;
        yamd_md_options_gfm(&gfm);
        char *blank = (char *)malloc(1100);
        yamd_md_document *doc;
        YAMD_CHECK(blank != NULL);
        if (blank) {
            memset(blank, ' ', 1100);
            doc = yamd_md_parse(blank, 1100, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK_INT(yamd_md_update(doc, blank, 1100, 0, 0), 1);
                yamd_md_free(doc);
            }
            free(blank);
        }
    }
    {
        yamd_md_options gfm;
        yamd_md_options_gfm(&gfm);
        char *text = (char *)malloc(200u * 420u);
        yamd_md_document *doc;
        size_t len = 0;
        size_t k, d;
        YAMD_CHECK(text != NULL);
        if (text) {
            for (k = 0; k < 200; k++) {
                for (d = 0; d < k; d++) {
                    text[len++] = ' ';
                    text[len++] = ' ';
                }
                text[len++] = '-';
                text[len++] = ' ';
                text[len++] = 'x';
                text[len++] = '\n';
            }
            doc = yamd_md_parse(text, len, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_truncated(doc) != 0);
                YAMD_CHECK_INT(yamd_md_update(doc, text, len, 0, 0), 1);
                yamd_md_free(doc);
            }
            free(text);
        }
    }
}

static void case_inline_guard_edges(void) {
    /* The inline handlers must report "not handled" (0) for these degenerate
     * inputs; the white-box probe returns the handler's own result so a flipped
     * 0/1 cannot hide behind the document-level parse. */
    {
        static const int sites[] = { 1, 2, 3, 4, 5 };
        size_t i;
        for (i = 0; i < sizeof sites / sizeof sites[0]; i++) {
            int rc = md_test_inline_guard_site(sites[i]);
            YAMD_CHECK_INT(rc, 0);
            if (rc != 0) yamd_test_note("inline guard site %d returned %d", sites[i], rc);
        }
    }

    /* An entity with an empty name (&;) ends the extended-autolink scan, so the
     * link keeps only the part before it. */
    {
        const char *text = "http://x&;y\n";
        yamd_md_options options;
        yamd_md_document *doc;
        const yamd_md_node *link;
        yamd_md_options_typora(&options);
        doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            link = md_find_type(yamd_md_root_const(doc), YAMD_MD_LINK);
            YAMD_CHECK(link != NULL);
            if (link) YAMD_CHECK_STR(link->url, "http://x");
            yamd_md_free(doc);
        }
    }
}

static void case_front_matter(void) {
    /* FR-MD-011, FR-MD-014 */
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
    /* An unclosed block is a thematic break, not a block that eats the rest of
     * the document. `---` alone on the first line is a rule in every dialect;
     * treating it as an unterminated Front Matter hid the entire document from
     * the renderer (found by yamd_md_fuzz). */
    md_check_typora("---\ntext\n", "<hr />\n<p>text</p>\n", "未闭合的 --- 是分隔线");
    md_check_typora("---\na\n\nb\n", "<hr />\n<p>a</p>\n<p>b</p>\n",
                    "未闭合的 --- 不应吞掉后面的段落");
    md_check_typora("---\n", "<hr />\n", "只有一行 --- 也是分隔线");
}

static void case_admonitions(void) {
    /* FR-MD-017 */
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
    /* FR-MD-018, FR-MD-020 */
    md_check_typora("H~2~O\n", "<p>H<sub>2</sub>O</p>\n", "下标");
    md_check_typora("X^2^\n", "<p>X<sup>2</sup></p>\n", "上标");
    md_check_typora("这是==高亮==文字\n", "<p>这是<mark>高亮</mark>文字</p>\n", "高亮");
    md_check_typora("~~删除~~\n", "<p><del>删除</del></p>\n", "删除线不被下标干扰");
    md_check_typora("==未闭合\n", "<p>==未闭合</p>\n", "未闭合的高亮标记保持原文");
    md_check_typora(":smile: 和 :rocket:\n", "<p>😄 和 🚀</p>\n", "Emoji 名称表");
    md_check_typora(":not-an-emoji:\n", "<p>:not-an-emoji:</p>\n", "未知 Emoji 名称保持原文");
}

static void case_footnotes(void) {
    /* FR-MD-015 */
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
    /* FR-MD-016 */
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
    /* FR-MD-018, FR-MD-022 */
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
    /* FR-MD-023 */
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
    /* FR-WYS-020 */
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
    /* FR-MD-017, FR-MD-019, FR-MD-020, FR-MD-021 */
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
    /* FR-MD-002 */
    const char *text = "# 标题\n\n> 引用\n\n- a\n- b\n\n[x](https://example.com \"t\")\n";
    yamd_md_options options;
    yamd_md_document *doc;
    const yamd_md_node *node;
    yamd_md_options_gfm(&options);
    doc = yamd_md_parse(text, strlen(text), &options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    /* 可变与只读访问器必须指向同一个根。 */
    YAMD_CHECK(yamd_md_root(doc) == yamd_md_root_const(doc));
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

    /* 截断文档的增量更新：把超长行换成短文本后，尾部必须一起被解析出来，
     * 增量结果要与全量解析逐字节一致（截断状态不能成为跳过全量的理由）。 */
    {
        const char *head = "para\n\n";
        size_t head_len = strlen(head);
        size_t long_len = (1u << 20) + 16u;
        size_t old_len = head_len + long_len + 1u;
        const char *short_text = "pa\n\nshort\n";
        size_t short_len = strlen(short_text);
        char *old_text = (char *)malloc(old_len + 1);
        yamd_md_document *inc = NULL;
        yamd_md_document *full = NULL;
        yamd_md_buf t1, t2;
        YAMD_CHECK(old_text != NULL);
        if (old_text) {
            memcpy(old_text, head, head_len);
            memset(old_text + head_len, 'a', long_len);
            old_text[old_len - 1] = '\n';
            old_text[old_len] = '\0';
            inc = yamd_md_parse(old_text, old_len, &options);
            full = yamd_md_parse(short_text, short_len, &options);
            YAMD_CHECK(inc != NULL && full != NULL);
            YAMD_CHECK(inc && yamd_md_truncated(inc) != 0);
            if (inc && full) {
                int same;
                YAMD_CHECK(yamd_md_update(inc, short_text, short_len, 2, old_len) == 1);
                yamd_md_buf_init(&t1);
                yamd_md_buf_init(&t2);
                yamd_md_dump(inc, &t1);
                yamd_md_dump(full, &t2);
                same = strcmp(t1.data ? t1.data : "", t2.data ? t2.data : "") == 0;
                YAMD_CHECK(same);
                if (!same) {
                    yamd_test_note("截断文档更新后与全量不一致\n"
                                   "--- incremental ---\n%s--- full ---\n%s",
                                   t1.data ? t1.data : "", t2.data ? t2.data : "");
                }
                yamd_md_buf_free(&t1);
                yamd_md_buf_free(&t2);
            }
            yamd_md_free(inc);
            yamd_md_free(full);
            free(old_text);
        }
    }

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

/* ---- 覆盖补强（2026-12-12）：md.c 工具函数、锚点与更新路径 ---- */

static void case_utf8_decode_edges(void) {
    static const struct {
        const char *bytes;
        size_t len;
        size_t want_len;
        unsigned int want_cp;
    } cases[] = {
        { "", 0, 0, 0 },                 /* 空输入 */
        { "A", 1, 1, 'A' },
        { "\xC2\xA2", 2, 2, 0xA2 },      /* 两字节最小值 */
        { "\xC0\x80", 2, 0, 0 },         /* 两字节 overlong */
        { "\xE0\x80\x80", 3, 0, 0 },     /* 三字节 overlong */
        { "\xF0\x80\x80\x80", 4, 0, 0 }, /* 四字节 overlong */
        { "\xE0\xA0\x80", 3, 3, 0x800 },
        { "\xED\xA0\x80", 3, 0, 0 },     /* UTF-16 代理区下界 */
        { "\xED\xBF\xBF", 3, 0, 0 },     /* 代理区上界 0xDFFF */
        { "\xF4\x90\x80\x80", 4, 0, 0 }, /* 超过 U+10FFFF */
        { "\xF4\x8F\xBF\xBF", 4, 4, 0x10FFFF },
        { "\x80", 1, 0, 0 },             /* 孤立续字节 */
        { "\xE0\xA0", 2, 0, 0 },         /* 截断序列 */
        { "\xE0\x20\x80", 3, 0, 0 },     /* 续字节位置错误 */
        { "\xF8\x88\x80\x80", 4, 0, 0 }, /* 非法首字节 */
    };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        unsigned int cp = 0xFFFFFFFFu;
        size_t got = md_utf8_decode(cases[i].bytes, cases[i].len, &cp);
        YAMD_CHECK_INT((long long)got, (long long)cases[i].want_len);
        if (cases[i].want_len != 0) {
            YAMD_CHECK_INT((long long)cp, (long long)cases[i].want_cp);
        }
    }
}

static void case_buf_alloc_edges(void) {
    yamd_md_buf buf;

    md_test_fail_alloc_after(-1);
    md_test_fail_realloc_after(-1);

    /* 注入计数用尽后必须恢复成功：每次 append 都从一个空缓冲区开始，
     * 保证每条语句都要扩容、都会经过注入检查。 */
    yamd_md_buf_init(&buf);
    md_test_fail_alloc_after(1);
    YAMD_CHECK_INT(yamd_md_buf_append(&buf, "abcd", 4), 1);
    yamd_md_buf_free(&buf);
    YAMD_CHECK_INT(yamd_md_buf_append(&buf, "abcd", 4), 0);
    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&buf);

    /* 注入点只在第 N 次分配之后才失败：远大于实际分配次数的 N 必须成功。 */
    {
        yamd_md_options options;
        yamd_md_document *doc;
        md_test_fail_alloc_after(600);
        yamd_md_options_typora(&options);
        doc = yamd_md_parse("# a\n\npara\n", 10, &options);
        YAMD_CHECK(doc != NULL);
        yamd_md_free(doc);
        md_test_fail_alloc_after(-1);
    }

    /* realloc 扩容失败：返回 0 而不是把 NULL 当作新缓冲区继续写。 */
    yamd_md_buf_init(&buf);
    md_test_fail_realloc_after(0);
    YAMD_CHECK_INT(yamd_md_buf_append(&buf, "abcd", 4), 0);
    md_test_fail_realloc_after(-1);
    yamd_md_buf_free(&buf);
    YAMD_CHECK_INT(yamd_md_buf_append(&buf, "abcd", 4), 1);
    yamd_md_buf_free(&buf);

    /* HTML 转义：替换分支与普通分支都把失败传出去，成功路径返回 1。 */
    yamd_md_buf_init(&buf);
    md_test_fail_alloc_after(0);
    YAMD_CHECK_INT(md_buf_put_escaped_html(&buf, "&x", 2), 0);
    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&buf);
    md_test_fail_alloc_after(0);
    YAMD_CHECK_INT(md_buf_put_escaped_html(&buf, "x", 1), 0);
    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&buf);
    YAMD_CHECK_INT(md_buf_put_escaped_html(&buf, "&x", 2), 1);
    yamd_md_buf_free(&buf);

    /* URL 转义：百分号编码分支和普通字符分支的失败都返回 0。 */
    md_test_fail_alloc_after(0);
    YAMD_CHECK_INT(md_buf_put_escaped_url(&buf, " ", 1), 0);
    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&buf);
    md_test_fail_alloc_after(0);
    YAMD_CHECK_INT(md_buf_put_escaped_url(&buf, "a b", 3), 0);
    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&buf);
    YAMD_CHECK_INT(md_buf_put_escaped_url(&buf, "a b", 3), 1);
    yamd_md_buf_free(&buf);
}

static size_t md_count_occurrences(const char *hay, const char *needle) {
    size_t n = 0;
    size_t len = strlen(needle);
    const char *at = hay;
    while (len > 0 && (at = strstr(at, needle)) != NULL) {
        n++;
        at += len;
    }
    return n;
}

/* 锚点标识符不存进语法树：它的值取决于它之前的全部标题（重名要加 -1、-2），
 * 存进节点就等于让树携带文档级状态，任何一次编辑都得整篇重解析。所以这里
 * 校验的是渲染出来的 id 属性。 */
static void md_expect_heading_ids(const char *markdown, const yamd_md_options *options,
                                  const char *const *ids, size_t count) {
    yamd_md_document *doc = yamd_md_parse(markdown, strlen(markdown), options);
    yamd_md_buf html;
    size_t i;
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    yamd_md_buf_init(&html);
    yamd_md_render_html(doc, &html);
    for (i = 0; i < count; i++) {
        char pattern[64];
        snprintf(pattern, sizeof pattern, "id=\"%s\"", ids[i]);
        YAMD_CHECK_INT((long long)md_count_occurrences(html.data ? html.data : "", pattern), 1);
    }
    YAMD_CHECK_INT((long long)md_count_occurrences(html.data ? html.data : "", "id=\""),
                   (long long)count);
    yamd_md_buf_free(&html);
    yamd_md_free(doc);
}

static void case_heading_anchor_edges(void) {
    yamd_md_options typora, gfm;
    static const char *const hello_ids[] = { "hello" };
    static const char *const code_ids[] = { "a-b" };
    static const char *const softbreak_ids[] = { "foo-bar" };
    static const char *const empty_ids[] = { "section" };
    static const char *const duplicate_ids[] = { "a", "a-1" };

    yamd_md_options_typora(&typora);
    yamd_md_options_gfm(&gfm);
    md_expect_heading_ids("# Hello\n", &typora, hello_ids, 1);       /* 基本形式 */
    md_expect_heading_ids("# a `b`\n", &typora, code_ids, 1);        /* 代码段的文本进入锚点 */
    md_expect_heading_ids("foo\nbar\n===\n", &typora, softbreak_ids, 1); /* 软换行折成连字符 */
    md_expect_heading_ids("# --  \n", &typora, empty_ids, 1);        /* 没有可用字符时退回 section */
    md_expect_heading_ids("# A\n# A\n", &typora, duplicate_ids, 2); /* 重名加后缀，按文档顺序 */

    /* toc 关闭时不生成标识符。 */
    {
        yamd_md_document *doc = yamd_md_parse("# Hello\n", 8, &gfm);
        yamd_md_buf html;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            yamd_md_buf_init(&html);
            yamd_md_render_html(doc, &html);
            YAMD_CHECK_INT((long long)md_count_occurrences(html.data ? html.data : "", "id=\""), 0);
            yamd_md_buf_free(&html);
            yamd_md_free(doc);
        }
    }

    /* 同一次解析渲染两次，标识符必须稳定（标识符由树推导，不累积状态）。 */
    {
        yamd_md_document *doc = yamd_md_parse("# A\n# A\n", 8, &typora);
        yamd_md_buf first, second;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            yamd_md_buf_init(&first);
            yamd_md_buf_init(&second);
            yamd_md_render_html(doc, &first);
            yamd_md_render_html(doc, &second);
            YAMD_CHECK(first.len == second.len && first.data && second.data &&
                       memcmp(first.data, second.data, first.len) == 0);
            yamd_md_buf_free(&first);
            yamd_md_buf_free(&second);
            yamd_md_free(doc);
        }
    }
}

static char *md_long_document(size_t *out_len) {
    char *text = (char *)malloc(4096);
    size_t len = 0;
    int i;
    if (!text) return NULL;
    for (i = 0; i < 60; i++) {
        int n = snprintf(text + len, 4096 - len, "paragraph %02d text.\n\n", i);
        if (n <= 0) break;
        len += (size_t)n;
    }
    *out_len = len;
    return text;
}

static void case_update_alloc_edges(void) {
    yamd_md_options gfm;
    char *text;
    size_t len = 0;

    md_test_fail_alloc_after(-1);
    md_test_fail_realloc_after(-1);
    yamd_md_options_gfm(&gfm);

    /* 编辑范围越过旧长度：直接拒绝。 */
    text = md_long_document(&len);
    YAMD_CHECK(text != NULL);
    if (text) {
        yamd_md_document *doc = yamd_md_parse(text, len, &gfm);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK_INT(yamd_md_update(doc, text, len, 0, len + 1), 0);
            yamd_md_free(doc);
        }
    }

    /* 顶层块索引缺失时回退全量解析，而不是解引用空指针。 */
    if (text) {
        yamd_md_document *doc = yamd_md_parse(text, len, &gfm);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            free(doc->top_blocks);
            doc->top_blocks = NULL;
            doc->top_count = 0;
            doc->top_cap = 0;
            YAMD_CHECK_INT(yamd_md_update(doc, text, len, 2, 3), 1);
            YAMD_CHECK(doc->top_count > 0);
            yamd_md_free(doc);
        }
    }

    /* 索引指针为空但计数不为零（内部状态不一致）：同样只能回退全量解析。 */
    if (text) {
        yamd_md_document *doc = yamd_md_parse(text, len, &gfm);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            free(doc->top_blocks);
            doc->top_blocks = NULL;
            doc->top_count = 3;
            doc->top_cap = 3;
            YAMD_CHECK_INT(yamd_md_update(doc, text, len, 2, 3), 1);
            YAMD_CHECK(doc->top_count > 0);
            yamd_md_free(doc);
        }
    }

    /* 源缓冲区需要扩容而 realloc 失败：返回 0。 */
    if (text) {
        char *longer = (char *)malloc(len + 32);
        yamd_md_document *doc;
        YAMD_CHECK(longer != NULL);
        if (longer) {
            memcpy(longer, text, len);
            memset(longer + len, 'x', 16);
            longer[len + 16] = '\n';
            doc = yamd_md_parse(text, len, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                md_test_fail_realloc_after(0);
                YAMD_CHECK_INT(yamd_md_update(doc, longer, len + 17, 2, 3), 0);
                md_test_fail_realloc_after(-1);
                yamd_md_free(doc);
            }
            free(longer);
        }
    }

    /* toc 文档的更新走全量重解析；分配失败时返回 0。 */
    if (text) {
        yamd_md_options toc;
        yamd_md_document *doc;
        yamd_md_options_typora(&toc);
        toc.toc = 1;
        doc = yamd_md_parse(text, len, &toc);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            md_test_fail_alloc_after(0);
            YAMD_CHECK_INT(yamd_md_update(doc, text, len, 2, 3), 0);
            md_test_fail_alloc_after(-1);
            yamd_md_free(doc);
        }
    }
    free(text);
}

static void case_block_guard_sites(void) {
    static const struct {
        int site;
        int want;
    } sites[] = {
        { 1, -1 },  /* md_peek_at 在行尾返回 -1 */
        { 2, 0 },   /* md_info_is：信息串短于关键字 */
        { 3, 0 },   /* md_starts_ci：切片在关键字中途结束 */
        { 4, 1 },
        { 5, 0 },   /* md_contains 空关键字 */
        { 6, 0 },   /* md_contains_ci 空关键字 */
        { 7, 0 },   /* md_tag_name_end：起点在末尾 */
        { 8, 0 },   /* md_tag_name_end：首字符不是字母 */
        { 9, 0 },   /* <1 没有标签名 */
        { 10, 0 },  /* <a␠ 截断 */
        { 11, 0 },  /* <a! 名字后没有空白也没有 > */
        { 12, 0 },  /* <a href= 截断 */
        { 13, 0 },  /* <a href="x 引号未闭合 */
        { 14, 0 },  /* <a href='x 引号未闭合 */
        { 15, 10 }, /* <a href=x> 完整标签 */
        { 16, 0 },  /* </ 截断 */
        { 17, 0 },  /* </a 截断 */
        { 18, 4 },  /* </a> 完整标签 */
        { 19, 20 }, /* 段间空隙：映射到下一段的源起点 */
        { 20, 10 }, /* 段边界处的续段 */
        { 21, 0 },  /* md_add_seg 扩容失败 */
        { 22, 0 },  /* 表格段数组扩容失败 */
        { 23, 18 }, /* 连续段合并：1 段、长度 2 */
        { 24, 36 }, /* 源位置不连续：2 段，第二段源起点 4 */
        { 25, 1 },  /* 代码段里的管道不拆格 */
        { 26, 0 },  /* md_add_line：行字节缓冲区扩容失败 */
        { 27, 0 },  /* md_add_line：行字节段扩容失败 */
        { 28, 0 },  /* md_add_line：部分消费制表符的空格段失败 */
        { 29, 0 },  /* md_add_line：换行符段扩容失败 */
        { 30, 1 },  /* 表格行：16 次注入都必须报告失败 */
        { 31, 0 },  /* <a> 的切片上界停在 '>' 之前 */
        { 32, 0 },  /* md_info_is：info 为 NULL 且长度非 0 */
        { 33, 1 },  /* md_add_seg：长度 0 视为成功 */
        { 34, 0 },  /* md_ends_with_blank_line：空节点 */
        { 35, 0 },  /* type 1 的 12 字节标签名越过缓冲区上界 */
        { 36, 0 },  /* type 1 的 12 字节标签名，正文无闭合标签 */
        { 37, 0 },  /* type 6 的 HTML 块没有闭合标签 */
        { 38, 1 },  /* 未知开放节点类型按可继续处理 */
        { 39, 0 },  /* md_starts_ci：切片上界落在下一个字面量字符上 */
        { 40, 0 },  /* 分隔行没有竖线，不是表格 */
        { 41, 1 },  /* 空白行结束表格 */
    };
    size_t i;

    for (i = 0; i < sizeof sites / sizeof sites[0]; i++) {
        int got = md_test_block_guard_site(sites[i].site);
        YAMD_CHECK_INT(got, sites[i].want);
        if (got != sites[i].want) {
            yamd_test_note("block guard site %d expected %d, got %d", sites[i].site,
                           sites[i].want, got);
        }
    }
    md_test_fail_alloc_after(-1);
    md_test_fail_realloc_after(-1);
}

/* 容器关系是一个类型区间的判定：文档/引用/列表项接受 [BLOCK_QUOTE,
 * TABLE_CELL] 的块级子节点，列表只接受 ITEM，其余容器一律不接受。逐对
 * 覆盖整个枚举，边界两端各差一个值都会被发现。 */
static int md_expected_contain(int parent, int child) {
    switch (parent) {
    case YAMD_MD_DOCUMENT:
    case YAMD_MD_BLOCK_QUOTE:
    case YAMD_MD_ITEM:
        return child >= YAMD_MD_BLOCK_QUOTE && child <= YAMD_MD_TABLE_CELL;
    case YAMD_MD_LIST:
        return child == YAMD_MD_ITEM;
    default:
        return 0;
    }
}

static void case_can_contain_matrix(void) {
    /* FR-MD-010 */
    int parent;
    int child;
    int bad = 0;

    for (parent = YAMD_MD_DOCUMENT; parent <= YAMD_MD_IMAGE; parent++) {
        for (child = YAMD_MD_DOCUMENT; child <= YAMD_MD_IMAGE; child++) {
            int got = md_test_can_contain(parent, child);
            int want = md_expected_contain(parent, child);
            if (got != want) {
                bad++;
                yamd_test_note("can_contain(%d, %d) expected %d, got %d", parent, child, want, got);
            }
        }
    }
    YAMD_CHECK(bad == 0);
}

/* ---- 增量更新必须与全量解析不可区分 ---- */

/* '@' 标记编辑位置：一个标记是插入点，两个标记之间是删除区间。标记本身
 * 不属于文档，构造时剔除。 */
static char *md_marked_document(const char *core, size_t *out_len, size_t *marks, int *mark_count) {
    char *out = (char *)malloc(strlen(core) + 1);
    size_t len = 0;
    int m = 0;
    const char *p;

    if (!out) return NULL;
    for (p = core; *p; p++) {
        if (*p == '@') {
            if (m < 2) marks[m] = len;
            m++;
            continue;
        }
        out[len++] = *p;
    }
    out[len] = '\0';
    *out_len = len;
    *mark_count = m;
    return out;
}

/* 尾部补足普通段落，让文档越过增量路径的 1024 字节门槛。 */
static char *md_padded_document(const char *core, size_t *out_len) {
    size_t core_len = strlen(core);
    size_t cap = core_len + 64u * 48u + 1u;
    char *text = (char *)malloc(cap);
    size_t len = core_len;
    int i;

    if (!text) return NULL;
    memcpy(text, core, core_len);
    for (i = 0; i < 60 && len + 48 < cap; i++) {
        int n = snprintf(text + len, cap - len, "filler paragraph %02d keeps the region long.\n\n", i);
        if (n <= 0) break;
        len += (size_t)n;
    }
    text[len] = '\0';
    *out_len = len;
    return text;
}

static int md_update_matches_full_parse(const char *core, const char *insert, const char *what,
                                        const yamd_md_options *options) {
    size_t core_len = 0, old_len = 0, new_len = 0, ins_len = strlen(insert);
    size_t marks[2] = { 0, 0 };
    int mark_count = 0;
    size_t edit_start, edit_end;
    char *clean = md_marked_document(core, &core_len, marks, &mark_count);
    char *old_text = NULL, *new_text = NULL;
    yamd_md_document *inc = NULL, *full = NULL;
    yamd_md_buf inc_tree, full_tree, inc_html, full_html;
    int ok = 0;

    if (!clean || mark_count < 1 || mark_count > 2) {
        free(clean);
        return 0;
    }
    old_text = md_padded_document(clean, &old_len);
    free(clean);
    if (!old_text) return 0;
    edit_start = marks[0];
    edit_end = mark_count == 2 ? marks[1] : marks[0];
    new_text = (char *)malloc(old_len + ins_len + 1);
    yamd_md_buf_init(&inc_tree);
    yamd_md_buf_init(&full_tree);
    yamd_md_buf_init(&inc_html);
    yamd_md_buf_init(&full_html);
    if (!new_text) {
        free(old_text);
        return 0;
    }
    memcpy(new_text, old_text, edit_start);
    memcpy(new_text + edit_start, insert, ins_len);
    memcpy(new_text + edit_start + ins_len, old_text + edit_end, old_len - edit_end);
    new_len = old_len - (edit_end - edit_start) + ins_len;
    new_text[new_len] = '\0';

    inc = yamd_md_parse(old_text, old_len, options);
    full = yamd_md_parse(new_text, new_len, options);
    if (!inc || !full) goto done;
    if (!yamd_md_update(inc, new_text, new_len, edit_start, edit_end)) {
        YAMD_CHECK(0);
        yamd_test_note("%s：增量更新报告失败", what);
        goto done;
    }
    yamd_md_dump(inc, &inc_tree);
    yamd_md_dump(full, &full_tree);
    yamd_md_render_html(inc, &inc_html);
    yamd_md_render_html(full, &full_html);
    ok = strcmp(inc_tree.data ? inc_tree.data : "", full_tree.data ? full_tree.data : "") == 0 &&
         strcmp(inc_html.data ? inc_html.data : "", full_html.data ? full_html.data : "") == 0;
    YAMD_CHECK(ok);
    if (!ok) {
        yamd_test_note("%s\n--- new text (first 240 bytes) ---\n%.240s\n"
                       "--- incremental tree ---\n%s--- full tree ---\n%s"
                       "--- incremental html ---\n%s--- full html ---\n%s",
                       what, new_text,
                       inc_tree.data ? inc_tree.data : "", full_tree.data ? full_tree.data : "",
                       inc_html.data ? inc_html.data : "", full_html.data ? full_html.data : "");
    }

done:
    yamd_md_buf_free(&inc_tree);
    yamd_md_buf_free(&full_tree);
    yamd_md_buf_free(&inc_html);
    yamd_md_buf_free(&full_html);
    yamd_md_free(inc);
    yamd_md_free(full);
    free(old_text);
    free(new_text);
    return ok;
}

static void case_update_differential(void) {
    static const struct {
        const char *core;
        const char *insert;
        int typora;
        const char *what;
    } cases[] = {
        { "@alpha\n\nbeta\n\ngamma\n\n", "# h\n\n", 0, "文首插入标题" },
        { "@alpha\n\n@beta\n\ngamma\n\n", "", 0, "删除首段" },
        { "alp@ha\n\nbeta\n\n", "XY", 0, "词内插入" },
        { "alpha\n\n@beta\n\n", "inserted\n\n", 0, "块边界插入" },
        { "alpha\n\nbeta\n\n@", "tail\n\n", 0, "文末追加" },
        { "alpha\n\n@# b\n\nbeta\n\n", "", 0, "删除中间标题" },
        { "```\nco@de\n```\n\ntail\n\n", "re\n", 0, "围栏代码内部插入" },
        { "@```\ncode\n```\n\n@tail\n\n", "", 0, "删除整个围栏代码块" },
        { "    co@de\n\ntail\n\n", "xx", 0, "缩进代码内部插入" },
        { "| a | b |\n| - | - |@\n| c | d |\n\ntail\n\n", "\n| e | f |", 0, "表格插入数据行" },
        { "| a | b |\n| - | - |\n| @c@ | d |\n\ntail\n\n", "", 0, "表格单元格删除" },
        { "- a\n- b\n\n@- c\n- d\n\ntail\n\n", "\n\n", 0, "列表项之间的空行" },
        { "> q@\n\ntail\n\n", "uote", 0, "引用行内插入" },
        { "@---\ntitle: t\n---\n\n@p\n\n", "", 1, "删除 front matter" },
        { "$$\nx@\n$$\n\ntail\n\n", "y", 1, "公式块内部插入" },
        { "<div>\nx@\n</div>\n\ntail\n\n", "y", 1, "HTML 块内部插入" },
        { "@# a\n\n@p1\n\n# a\n\np2\n\n", "", 1, "删除首个重复标题后锚点重算" },
        { "@a[^x]\n\n@b[^x]\n\n[^x]: n\n\n", "", 1, "删除首个脚注引用" },
        { "alpha@\n@beta\n\ngamma\n\n", " ", 0, "段落分隔符改成空格：两段并成一段" },
        { "```\ncode\n@```@\n\ntail\n\n", "~~~", 0, "围栏字符改变：代码块吞掉后续段落" },
        { "<!--\nx\n@-->@\n\ntail\n\n", "--!>", 0, "注释终止符改变：HTML 块吞掉后续段落" },
        { "$$\nx\n@$$@\n\ntail\n\n", "!!", 1, "公式终止符改变：公式块吞掉后续段落" },
        { "| a | b |\n| @-@ | - |\n| c | d |\n\ntail\n\n", "x", 0, "分隔行不再是分隔行：表格退回段落" },
        { "``@`\ncode\n```\n\ntail\n\n", "x", 0, "开围栏被打断：段落与后续围栏重新划分" },
        { "```\nco@de\n```\n\ntail\n\n", "\n```\n", 0, "内容里插入闭合围栏：提前闭合后尾部重新开围栏" },
        { "$$\nx@y\n$$\n\ntail\n\n", "\n$$\n", 1, "公式块内容里插入终止行：提前终止" },
        { "```js\ncode\n```@\n\ntail\n\n", "~~~\n", 0, "在闭合围栏后追加新围栏：吞掉后续段落" },
        { "> ```\n> co@de\n> ```\n\ntail\n\n", "xy", 0, "引用里的围栏内部插入：闭合围栏行不在引用范围内" },
        { "| a | [b] |\n| - | - |\n| @1@ | [b] |\n\n[b]: /u\n\ntail\n\n", "", 0, "单元格与后置引用定义" },
        { "seed [b]\n\n@[b]: /u@\n\ntail\n\n", "", 0, "删除整行引用定义" },
        { "seed [b]\n\n@@\n\ntail\n\n", "[b]: /u\n", 0, "插入引用定义行" },
    };
    yamd_md_options gfm, typora;
    size_t i;

    yamd_md_options_gfm(&gfm);
    yamd_md_options_typora(&typora);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        md_update_matches_full_parse(cases[i].core, cases[i].insert,
                                     cases[i].what, cases[i].typora ? &typora : &gfm);
    }
}

static void case_marker_indent_edges(void) {
    /* FR-MD-002 */
    static const struct {
        const char *markdown;
        yamd_md_type absent;
    } indented[] = {
        { "    ---\n    a: 1\n    ---\n", YAMD_MD_FRONT_MATTER },
        { "    $$\n", YAMD_MD_MATH_BLOCK },
        { "    [TOC]\n", YAMD_MD_TOC },
        { "    [^a]: x\n", YAMD_MD_FOOTNOTE_DEF },
        { "    - x\n", YAMD_MD_LIST },
    };
    yamd_md_options options;
    char why[128];
    size_t i;

    yamd_md_options_typora(&options);
    for (i = 0; i < sizeof indented / sizeof indented[0]; i++) {
        size_t len = strlen(indented[i].markdown);
        yamd_md_document *doc = yamd_md_parse(indented[i].markdown, len, &options);
        const yamd_md_node *root;
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        root = yamd_md_root_const(doc);
        YAMD_CHECK(md_find_type(root, indented[i].absent) == NULL);
        /* Typora mode keeps deeply indented lines as visible paragraph text;
         * CommonMark's indented-code reading stays available with the default
         * options (covered by the spec suite). */
        YAMD_CHECK(root && root->first_child &&
                   root->first_child->type == YAMD_MD_PARAGRAPH);
        YAMD_CHECK(md_check_ranges(root, len, why, sizeof why));
        yamd_md_free(doc);
    }

    /* 扩展关闭时，块起始标记不应被识别。 */
    {
        yamd_md_options gfm;
        yamd_md_options_gfm(&gfm);
        {
            yamd_md_document *doc = yamd_md_parse("$$\n", 3, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_MATH_BLOCK) == NULL);
                yamd_md_free(doc);
            }
        }
        {
            yamd_md_document *doc = yamd_md_parse("[^a]: x\n", 8, &gfm);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(md_find_type(yamd_md_root_const(doc),
                                        YAMD_MD_FOOTNOTE_DEF) == NULL);
                yamd_md_free(doc);
            }
        }
    }

    /* 标记后还有内容：不是块起始。 */
    {
        static const char *const inputs[] = { "$$ x\n", "[TOC] x\n", "1234567890. x\n" };
        for (i = 0; i < sizeof inputs / sizeof inputs[0]; i++) {
            yamd_md_document *doc =
                yamd_md_parse(inputs[i], strlen(inputs[i]), &options);
            const yamd_md_node *root;
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            root = yamd_md_root_const(doc);
            YAMD_CHECK(md_find_type(root, YAMD_MD_MATH_BLOCK) == NULL);
            YAMD_CHECK(md_find_type(root, YAMD_MD_TOC) == NULL);
            YAMD_CHECK(md_find_type(root, YAMD_MD_LIST) == NULL);
            YAMD_CHECK(root && root->first_child &&
                       root->first_child->type == YAMD_MD_PARAGRAPH);
            yamd_md_free(doc);
        }
    }

    /* 有序列表不能打断段落；四位缩进的标记在 Typora 模式是普通段落。 */
    {
        yamd_md_document *doc = yamd_md_parse("x\n3. y\n", 7, &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LIST) == NULL);
            yamd_md_free(doc);
        }
    }

    /* 空行不会在列表里造出空段落。 */
    {
        const char *text = "- a\n\n- b\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        const yamd_md_node *list;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            const yamd_md_node *child;
            int items = 0, others = 0;
            list = md_find_type(yamd_md_root_const(doc), YAMD_MD_LIST);
            YAMD_CHECK(list != NULL);
            for (child = list ? list->first_child : NULL; child; child = child->next) {
                if (child->type == YAMD_MD_ITEM) items++;
                else others++;
            }
            YAMD_CHECK_INT(items, 2);
            YAMD_CHECK_INT(others, 0);
            yamd_md_free(doc);
        }
    }

    /* 空行结束脚注定义，不会把后面的段落吞进去。 */
    {
        const char *text = "[^a]: x\n\ny\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        const yamd_md_node *def;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            def = md_find_type(yamd_md_root_const(doc), YAMD_MD_FOOTNOTE_DEF);
            YAMD_CHECK(def != NULL);
            if (def) YAMD_CHECK_INT((long long)def->end, 9);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_PARAGRAPH) != NULL);
            yamd_md_free(doc);
        }
    }

    /* Front matter 只能在第一行开始：前面有一个空行，`---` 就不再是元数据的
     * 开始。 */
    {
        const char *text = "\n---\na: 1\n---\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_FRONT_MATTER) == NULL);
            yamd_md_free(doc);
        }
    }
    /* Front matter 只能在第一行开始；短横线行 '--' 不是结束标记。闭合行不存在
     * 时首行 `---` 退回分隔线，而 `--` 落到 setext 的规则上，把上一行变成二级
     * 标题。三条断言一起把这条链钉住：没有 front_matter、首块是分隔线、`--`
     * 被当成 setext 下划线。 */
    {
        const char *text = "---\ntitle: x\n--\nbody\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        const yamd_md_node *node;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_FRONT_MATTER) == NULL);
            node = yamd_md_root_const(doc)->first_child;
            YAMD_CHECK(node != NULL && node->type == YAMD_MD_THEMATIC_BREAK);
            node = md_find_type(yamd_md_root_const(doc), YAMD_MD_HEADING);
            YAMD_CHECK(node != NULL);
            if (node) YAMD_CHECK_INT(node->level, 2);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_PARAGRAPH) != NULL);
            yamd_md_free(doc);
        }
    }
}

static void case_table_syntax_edges(void) {
    /* FR-MD-013 */
    yamd_md_options options;
    static const struct {
        const char *markdown;
        int want_table;
        const char *what;
    } cases[] = {
        { "`a|b`\n| - |\n", 1, "代码段里的管道不拆格" },
        { "| a |\n| -x |\n", 0, "分隔行里有非短横线字符" },
        { "| a |\n| - |\n- x\n", 1, "无序列表行结束表格（表格保留）" },
        { "| a |\n| - |\n    - x\n", 1, "四位缩进的行被表格吸收" },
        { "a | b\n    - | -\n", 0, "四位缩进的分隔行不构成表格" },
        { "a\nb\n| - |\n", 0, "表头不能跨行" },
        { "a\n|-|-|\n", 0, "表头与分隔行列数不一致" },
    };
    size_t i;

    yamd_md_options_typora(&options);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        size_t len = strlen(cases[i].markdown);
        yamd_md_document *doc = yamd_md_parse(cases[i].markdown, len, &options);
        const yamd_md_node *table;
        YAMD_CHECK(doc != NULL);
        if (!doc) continue;
        table = md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE);
        YAMD_CHECK_INT(table != NULL, cases[i].want_table);
        if (i == 2) {
            /* 列表行被识别为新块：表格在下一条列表行之前结束。 */
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_LIST) != NULL);
            if (table) YAMD_CHECK_INT((long long)table->end, 12);
        }
        if (i == 3 && table) {
            /* '    - x' 不是表格行的终止条件：整份文档属于表格。 */
            YAMD_CHECK_INT((long long)table->end, (long long)len);
        }
        yamd_md_free(doc);
    }

    /* 表头与分隔行列数不一致：分隔行必须继续交给后续块判定。这里它是一行
     * 无序列表，所以结果是一个段落加一个列表，而不是被表格尝试吞掉。 */
    {
        const char *text = "a\n- | -\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            const yamd_md_node *first = yamd_md_root_const(doc)->first_child;
            YAMD_CHECK(first != NULL);
            YAMD_CHECK(first && first->type == YAMD_MD_PARAGRAPH);
            YAMD_CHECK(first && first->next && first->next->type == YAMD_MD_LIST);
            YAMD_CHECK(first && first->next && first->next->next == NULL);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_TABLE) == NULL);
            yamd_md_free(doc);
        }
    }

    /* 表头与分隔行列数不一致且没有别的块匹配：整段退化成普通段落，只有一行
     * 顶层节点，并且必须渲染出内容（不能悄悄产出空 HTML）。 */
    {
        static const char *const texts[] = { "| a | b |\n| - |\n", "| a |\n| - | - |\n" };
        size_t k;
        for (k = 0; k < sizeof texts / sizeof texts[0]; k++) {
            yamd_md_document *doc = yamd_md_parse(texts[k], strlen(texts[k]), &options);
            const yamd_md_node *first;
            yamd_md_buf html;
            YAMD_CHECK(doc != NULL);
            if (!doc) continue;
            first = yamd_md_root_const(doc)->first_child;
            YAMD_CHECK(first != NULL);
            YAMD_CHECK(first && first->next == NULL);
            YAMD_CHECK(first && first->type == YAMD_MD_PARAGRAPH);
            yamd_md_buf_init(&html);
            yamd_md_render_html(doc, &html);
            YAMD_CHECK(html.len > 0);
            YAMD_CHECK(html.data && strstr(html.data, "<p>") != NULL);
            yamd_md_buf_free(&html);
            yamd_md_free(doc);
        }
    }

    /* CDATA 块的结束标记也会结束 HTML 块。 */
    {
        const char *text = "<![CDATA[a]]>\nb\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        const yamd_md_node *html;
        YAMD_CHECK(doc != NULL);
        if (doc) {
            html = md_find_type(yamd_md_root_const(doc), YAMD_MD_HTML_BLOCK);
            YAMD_CHECK(html != NULL);
            if (html) YAMD_CHECK_INT((long long)html->end, 14);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_PARAGRAPH) != NULL);
            yamd_md_free(doc);
        }
    }

    /* 引用定义被吃空后，下划线行是分隔线而不是 Setext 标题。 */
    {
        const char *text = "[ref]: /url\n---\n";
        yamd_md_document *doc = yamd_md_parse(text, strlen(text), &options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_HEADING) == NULL);
            YAMD_CHECK(md_find_type(yamd_md_root_const(doc), YAMD_MD_THEMATIC_BREAK) != NULL);
            yamd_md_free(doc);
        }
    }
}

/* 打开 toc 后锚点编号是文档级状态：任何一次编辑都必须走全量重解析，
 * 否则重复标题的后缀会停留在旧编号上。这里直接比对增量与全量解析的树和
 * HTML（HTML 里带 id，能看见锚点。）。 */
static void case_update_global_features(void) {
    /* FR-MD-016 */
    yamd_md_options toc_only;
    const char *unit = "## dup\n\nbody text here\n\n";
    size_t unit_len = strlen(unit);
    size_t old_len = unit_len * 60;
    char *old_text = (char *)malloc(old_len + 1);
    char *new_text = (char *)malloc(old_len + 1);
    yamd_md_document *inc = NULL;
    yamd_md_document *full = NULL;
    yamd_md_buf inc_tree, full_tree, inc_html, full_html;
    size_t i;
    int ok = 0;

    YAMD_CHECK(old_text != NULL && new_text != NULL);
    if (!old_text || !new_text) {
        free(old_text);
        free(new_text);
        return;
    }
    for (i = 0; i < 60; i++) memcpy(old_text + i * unit_len, unit, unit_len);
    old_text[old_len] = '\0';
    memcpy(new_text, old_text + 8, old_len - 8);
    new_text[old_len - 8] = '\0';

    yamd_md_options_gfm(&toc_only);
    toc_only.toc = 1;
    yamd_md_buf_init(&inc_tree);
    yamd_md_buf_init(&full_tree);
    yamd_md_buf_init(&inc_html);
    yamd_md_buf_init(&full_html);
    inc = yamd_md_parse(old_text, old_len, &toc_only);
    full = yamd_md_parse(new_text, old_len - 8, &toc_only);
    if (!inc || !full) goto done;
    YAMD_CHECK(yamd_md_update(inc, new_text, old_len - 8, 0, 8) == 1);
    yamd_md_dump(inc, &inc_tree);
    yamd_md_dump(full, &full_tree);
    yamd_md_render_html(inc, &inc_html);
    yamd_md_render_html(full, &full_html);
    ok = strcmp(inc_tree.data ? inc_tree.data : "", full_tree.data ? full_tree.data : "") == 0 &&
         strcmp(inc_html.data ? inc_html.data : "", full_html.data ? full_html.data : "") == 0;
    YAMD_CHECK(ok);
    if (!ok) {
        yamd_test_note("删除首个重复标题后，增量结果必须与全量解析一致\n"
                       "--- incremental tree ---\n%s--- full tree ---\n%s",
                       inc_tree.data ? inc_tree.data : "",
                       full_tree.data ? full_tree.data : "");
    }

done:
    yamd_md_buf_free(&inc_tree);
    yamd_md_buf_free(&full_tree);
    yamd_md_buf_free(&inc_html);
    yamd_md_buf_free(&full_html);
    yamd_md_free(inc);
    yamd_md_free(full);
    free(old_text);
    free(new_text);
}

/* 增量更新的两条回退路由：它们绕过后不改变产出的树，只看结果永远杀不掉，
 * 所以断言必须落在观测量上（截断标记是否清除、更新是否真的走了全量重解析）。 */
static void case_update_route_guards(void) {
    yamd_md_options options;
    const char *head = "para\n\n";
    size_t head_len = strlen(head);
    size_t long_len = (1u << 20) + 16u;
    size_t old_len = head_len + long_len + 1u;
    const char *short_text = "pa\n\nshort\n";
    size_t short_len = strlen(short_text);
    char *old_text = (char *)malloc(old_len + 1);

    /* 用默认选项：toc/脚注/front matter 会先把更新挡到全量路径上，
     * 这里要的是“只由截断守卫决定走不走全量”的输入。 */
    yamd_md_options_init(&options);

    YAMD_CHECK(old_text != NULL);
    if (old_text) {
        yamd_md_document *inc = NULL;
        yamd_md_document *full = NULL;
        yamd_md_buf t1, t2;
        memcpy(old_text, head, head_len);
        memset(old_text + head_len, 'a', long_len);
        old_text[old_len - 1] = '\n';
        old_text[old_len] = '\0';
        inc = yamd_md_parse(old_text, old_len, &options);
        full = yamd_md_parse(short_text, short_len, &options);
        YAMD_CHECK(inc != NULL && full != NULL);
        if (inc && full) {
            int same;
            YAMD_CHECK(yamd_md_truncated(inc) != 0);
            YAMD_CHECK(yamd_md_update(inc, short_text, short_len, 2, old_len) == 1);
            YAMD_CHECK(md_test_update_route() == MD_ROUTE_TRUNCATED);
            /* 超长行被换成短文本后文档不再截断：增量路径会留下旧标记，
             * 只有真正全量重解析才能把标记清掉。 */
            YAMD_CHECK(yamd_md_truncated(inc) == 0);
            yamd_md_buf_init(&t1);
            yamd_md_buf_init(&t2);
            yamd_md_dump(inc, &t1);
            yamd_md_dump(full, &t2);
            same = strcmp(t1.data ? t1.data : "", t2.data ? t2.data : "") == 0;
            YAMD_CHECK(same);
            if (!same) {
                yamd_test_note("截断文档更新后与全量不一致\n"
                               "--- incremental ---\n%s--- full ---\n%s",
                               t1.data ? t1.data : "", t2.data ? t2.data : "");
            }
            yamd_md_buf_free(&t1);
            yamd_md_buf_free(&t2);
        }
        yamd_md_free(inc);
        yamd_md_free(full);
        free(old_text);
    }

    /* 编辑起点落在最后一个顶层块之后（文档尾部的空白）：二分查不到块，
     * first_idx == top_count，必须整体回退全量，不能拿越界指针当块用。 */
    {
        const char *unit = "para\n\n";
        size_t unit_len = strlen(unit);
        size_t units = 200;
        size_t body = units * unit_len;
        size_t tail = 3;
        size_t len = body + tail;
        char *text = (char *)malloc(len + 2);
        char *next;
        char why[128];
        yamd_md_document *inc;
        yamd_md_document *full;
        yamd_md_buf t1, t2;
        size_t i;
        int same;

        YAMD_CHECK(text != NULL);
        if (!text) return;
        for (i = 0; i < units; i++) memcpy(text + i * unit_len, unit, unit_len);
        memset(text + body, ' ', tail);
        text[len] = '\0';
        next = (char *)malloc(len + 2);
        YAMD_CHECK(next != NULL);
        if (!next) {
            free(text);
            return;
        }
        memcpy(next, text, body);
        memcpy(next + body, "b\n", 2);
        next[body + 2] = '\0';
        inc = yamd_md_parse(text, len, &options);
        full = yamd_md_parse(next, body + 2, &options);
        YAMD_CHECK(inc != NULL && full != NULL);
        if (inc && full) {
            YAMD_CHECK(yamd_md_update(inc, next, body + 2, body, len) == 1);
            YAMD_CHECK(md_test_update_route() == MD_ROUTE_PAST_END);
            yamd_md_buf_init(&t1);
            yamd_md_buf_init(&t2);
            yamd_md_dump(inc, &t1);
            yamd_md_dump(full, &t2);
            same = strcmp(t1.data ? t1.data : "", t2.data ? t2.data : "") == 0;
            YAMD_CHECK(same);
            if (!same) {
                yamd_test_note("尾部空白后的编辑与全量不一致\n"
                               "--- incremental ---\n%s--- full ---\n%s",
                               t1.data ? t1.data : "", t2.data ? t2.data : "");
            }
            YAMD_CHECK(md_check_ranges(yamd_md_root_const(inc), body + 2, why, sizeof why));
            yamd_md_buf_free(&t1);
            yamd_md_buf_free(&t2);
        }
        yamd_md_free(inc);
        yamd_md_free(full);
        free(next);
        free(text);
    }
}

/* 拼一份“head 前缀 + units 段填充段落”的文档，供路由用例复用。 */
static char *md_pad_text(const char *head, size_t units, size_t *out_len) {
    const char *unit = "para text\n\n";
    size_t unit_len = strlen(unit);
    size_t head_len = strlen(head);
    size_t len = head_len + units * unit_len;
    char *text = (char *)malloc(len + 1);
    size_t i;
    if (!text) return NULL;
    memcpy(text, head, head_len);
    for (i = 0; i < units; i++) memcpy(text + head_len + i * unit_len, unit, unit_len);
    text[len] = '\0';
    *out_len = len;
    return text;
}

/* 把 at 处的字节换成 ch（长度不变），返回路由码与区域字节数。 */
static void md_run_update(const char *head, size_t units, const yamd_md_options *options,
                          size_t at, char ch, int *route, size_t *span) {
    size_t len = 0;
    char *old_text = md_pad_text(head, units, &len);
    char *new_text;
    yamd_md_document *doc;

    *route = -1;
    *span = 0;
    YAMD_CHECK(old_text != NULL);
    if (!old_text) return;
    new_text = (char *)malloc(len + 1);
    YAMD_CHECK(new_text != NULL);
    if (new_text) {
        memcpy(new_text, old_text, len + 1);
        new_text[at] = ch;
        doc = yamd_md_parse(old_text, len, options);
        YAMD_CHECK(doc != NULL);
        if (doc) {
            YAMD_CHECK(yamd_md_update(doc, new_text, len, at, at + 1) == 1);
            *route = md_test_update_route();
            *span = md_test_region();
            yamd_md_free(doc);
        }
        free(new_text);
    }
    free(old_text);
}

/* 把 at 处的字节换成 ch（长度不变），断言更新走的是 expected 路由。 */
static void md_expect_route(const char *head, size_t units, const yamd_md_options *options,
                            size_t at, char ch, int expected, const char *what) {
    int route;
    size_t span;

    md_run_update(head, units, options, at, ch, &route, &span);
    if (route != expected) {
        yamd_test_note("%s：路由 %d，期望 %d", what, route, expected);
    }
    YAMD_CHECK(route == expected);
}

/* 区域选择不可见地影响结果，只能看它覆盖了多少字节：区域内联块必须把左右
 * 邻居拉进来，普通段落就地编辑则只能覆盖自己。 */
static void md_expect_region(const char *head, size_t units, const yamd_md_options *options,
                             size_t at, char ch, size_t min_span, size_t max_span,
                             const char *what) {
    int route;
    size_t span;

    md_run_update(head, units, options, at, ch, &route, &span);
    if (span < min_span || span > max_span) {
        yamd_test_note("%s：区域 %u 字节，期望 [%u, %u]", what, (unsigned)span,
                       (unsigned)min_span, (unsigned)max_span);
    }
    YAMD_CHECK(span >= min_span && span <= max_span);
}

/* 同一次单字节替换，断言增量树与全量树完全相同。路由只是“为什么会这样”，
 * 被测性质是结果：守卫漏掉时区域重解析给出的树是错的，这条断言会直接红。 */
static void md_expect_equiv(const char *head, size_t units, const yamd_md_options *options,
                            size_t at, char ch, const char *what) {
    size_t len = 0;
    char *old_text = md_pad_text(head, units, &len);
    char *new_text = NULL;
    yamd_md_document *inc = NULL, *full = NULL;
    yamd_md_buf inc_tree, full_tree;
    int same;

    yamd_md_buf_init(&inc_tree);
    yamd_md_buf_init(&full_tree);
    YAMD_CHECK(old_text != NULL);
    if (old_text) {
        new_text = (char *)malloc(len + 1);
        YAMD_CHECK(new_text != NULL);
    }
    if (new_text) {
        memcpy(new_text, old_text, len + 1);
        new_text[at] = ch;
        inc = yamd_md_parse(old_text, len, options);
        full = yamd_md_parse(new_text, len, options);
        YAMD_CHECK(inc != NULL && full != NULL);
        if (inc && full) {
            YAMD_CHECK(yamd_md_update(inc, new_text, len, at, at + 1) == 1);
            yamd_md_dump(inc, &inc_tree);
            yamd_md_dump(full, &full_tree);
            same = strcmp(inc_tree.data ? inc_tree.data : "",
                          full_tree.data ? full_tree.data : "") == 0;
            YAMD_CHECK(same);
            if (!same) {
                yamd_test_note("%s：增量树与全量树不同\n--- incremental ---\n%s--- full ---\n%s",
                               what, inc_tree.data ? inc_tree.data : "",
                               full_tree.data ? full_tree.data : "");
            }
        }
    }
    yamd_md_buf_free(&inc_tree);
    yamd_md_buf_free(&full_tree);
    yamd_md_free(inc);
    yamd_md_free(full);
    free(new_text);
    free(old_text);
}

/* 增量更新“该不该走全量”的各条守卫：绕过后树都还是对的，只有路由不同，
 * 所以逐条断言路由码。小文档、front matter 等全局特性、区域里有表格块、
 * 在文档末尾插入，各自有明确的路由；代码/HTML/公式/图表块没有行内内容，
 * 走区域重解析。 */
static void case_update_bypass_guards(void) {
    yamd_md_options plain, global_only, tables, math, diagrams;
    const char *front_head = "---\ntitle: x\n---\n";
    const char *unclosed_head = "---\nalpha\n\n--x\n\n";
    const char *code_head = "```\ncode line\n```\n";
    const char *table_head = "| a | b |\n| - | - |\n| 1 | 2 |\n";
    const char *math_head = "$$\nx = 1\n$$\n";
    const char *diagram_head = "```mermaid\ngraph TD;\n```\n";
    const char *html_head = "<div>\nraw\n</div>\n";
    const char *comment_head = "<!--\nx\n-->\n";
    const char *pre_head = "<pre>\nraw\n</pre>\n";
    const char *cdata_head = "<![CDATA[\nx\n]]>\n";
    const char *quoted_code_head = "> ```\n> code\n> ```\n";
    size_t unit_len = strlen("para text\n\n");

    yamd_md_options_init(&plain);
    yamd_md_options_init(&global_only);
    global_only.front_matter = 1;
    yamd_md_options_init(&tables);
    tables.tables = 1;
    yamd_md_options_init(&math);
    math.math = 1;
    yamd_md_options_init(&diagrams);
    diagrams.diagrams = 1;

    /* 文档短于 1 KiB：必须整体重解析（区域路径只对长文档有意义）。 */
    md_expect_route("para one\n\npara two\n\n", 0, &plain, 6, 'O',
                    MD_ROUTE_TRUNCATED, "小文档");

    /* 1.2 KiB 的纯空白文档：一个块都没有，同样必须整体重解析。 */
    {
        char *old_text = (char *)malloc(1201);
        char *new_text = (char *)malloc(1201);
        yamd_md_document *doc;
        YAMD_CHECK(old_text != NULL && new_text != NULL);
        if (old_text && new_text) {
            memset(old_text, ' ', 1200);
            old_text[1200] = '\0';
            memcpy(new_text, old_text, 1201);
            new_text[600] = 'x';
            doc = yamd_md_parse(old_text, 1200, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, new_text, 1200, 600, 601) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_TRUNCATED);
                yamd_md_free(doc);
            }
        }
        free(old_text);
        free(new_text);
    }

    /* front matter 只可能在文档第一行：碰到前三字节的编辑可能造出或毁掉它，
     * 区域重解析看不到“从文件开头看”的样子，必须整体重解析。 */
    md_expect_route(front_head, 120, &global_only, 1, 'A', MD_ROUTE_GLOBAL,
                    "触及文首的编辑");
    /* 只改 front matter 的内容：它就在文首，区域覆盖它本身即可，走区域重解析。 */
    md_expect_route(front_head, 120, &global_only, strlen(front_head) + 1, 'A',
                    MD_ROUTE_NONE, "front matter 内容");
    /* front matter 的闭合行被打断：闭合行一旦不成立，块就不存在了，首行退回
     * 分隔线。改动落在块自己身上，区域从文首开始，重解析看得到整段，所以走
     * 区域重解析而不是整体重解析。（修掉“未闭合吞到末尾”之前，这条期望是
     * MD_ROUTE_TAIL：那时闭合行被打断意味着块一路吞到文档末尾。） */
    md_expect_route(front_head, 120, &global_only, 14, 'x', MD_ROUTE_NONE,
                    "front matter 闭合行被打断");
    /* 闭合的 front matter 之外远处的编辑动不了文首，仍然就地重解析：守卫只看
     * “文首是不是围栏、有没有元数据块”，不能把这种情况也拖成整体重解析。 */
    md_expect_route(front_head, 120, &global_only, 30, 'X', MD_ROUTE_NONE,
                    "闭合的 front matter 之外的远处编辑");

    /* 首行 `---` 只有在后面存在闭合行时才是元数据，所以字节 0 的含义依赖一行
     * 可能很远的文本：把 `--x` 的末位改成 `-` 就凭空造出闭合行，全量解析会把
     * 首行读成吞掉前文的元数据块。区域从第 4 字节开始、看不到文首，只有整体
     * 重解析知道那段文本现在归谁。这里既钉机制（路由）也钉结果（树必须与全量
     * 解析逐字节相同）——后者才是被测性质，守卫漏掉时它会直接红。 */
    md_expect_route(unclosed_head, 120, &global_only, 13, '-', MD_ROUTE_GLOBAL,
                    "远处造出闭合行");
    md_expect_equiv(unclosed_head, 120, &global_only, 13, '-', "远处造出闭合行");

    /* 区域里有围栏代码块：无行内内容，走区域重解析。 */
    md_expect_route(code_head, 100, &plain, 7, 'C', MD_ROUTE_NONE, "围栏代码块");

    /* 区域里有表格块（第 3 行第一格）：单元格的行内解析延后到块阶段结束之后，
     * 与段落同构，所以区域重解析看到的引用定义集合与原解析相同。 */
    md_expect_route(table_head, 120, &tables, 22, '9', MD_ROUTE_NONE, "表格");
    md_expect_region(table_head, 120, &tables, 22, '9', 1, 3600, "表格就地编辑");

    /* 区域里有块级公式：同样无行内内容，区域重解析。 */
    md_expect_route(math_head, 120, &math, 3, 'y', MD_ROUTE_NONE, "公式块");

    /* 区域里有图表块（mermaid 围栏内的首字母）：同上。 */
    md_expect_route(diagram_head, 120, &diagrams, 11, 'G', MD_ROUTE_NONE, "图表块");

    /* 区域里有 HTML 块（类型 6，靠空行结束）：终点字节与空行无关，就地重解析。 */
    md_expect_route(html_head, 120, &plain, 6, 'V', MD_ROUTE_NONE, "HTML 块");

    /* 注释块的终止符被打断：类型 1-5 的块会一路吞到文档末尾，区域的终点包不住
     * 它的真实终点，只有全量解析知道它吞到哪。 */
    md_expect_route(comment_head, 120, &plain, 8, 'x', MD_ROUTE_TAIL,
                    "注释终止符被打断");

    /* 类型 1（<pre>）与类型 5（<![CDATA[）的终止符被打断：两者与类型 2 一样会
     * 一路吞到文档末尾，尾部判定必须按 html_type 的上下界都覆盖到——漏掉 1 或 5
     * 的任何一个，区域重解析就会以为终点还留在区域里。 */
    md_expect_route(pre_head, 120, &plain, 12, 'x', MD_ROUTE_TAIL,
                    "pre 终止符被打断");
    md_expect_route(cdata_head, 120, &plain, 13, 'x', MD_ROUTE_TAIL,
                    "CDATA 终止符被打断");

    /* 引用里的围栏代码块，闭合围栏完好：区域把邻居拉进来后围栏在里面闭合，
     * 就地重解析即可。 */
    md_expect_route(quoted_code_head, 120, &plain, 11, 'X', MD_ROUTE_NONE,
                    "引用里的围栏");
    /* 闭合围栏被打断：围栏会一路吞到引用结束，但引用本身由 `>` 标记结束，
     * 不会跑出区域，所以仍然就地重解析。 */
    md_expect_route(quoted_code_head, 120, &plain, 15, 'x', MD_ROUTE_NONE,
                    "引用里的围栏闭合被打断");

    /* 闭合围栏被打断：块的真实终点跑到区域之外，只有全量解析知道它吞到哪。 */
    md_expect_route(code_head, 100, &plain, 14, 'x', MD_ROUTE_TAIL, "闭合围栏被打断");

    /* 公式终止行被打断：同理。 */
    md_expect_route(math_head, 120, &math, 9, '!', MD_ROUTE_TAIL, "公式终止行被打断");

    /* 图表块的闭合围栏被打断：同样交给全量解析。 */
    md_expect_route(diagram_head, 120, &diagrams, 21, 'x', MD_ROUTE_TAIL, "图表闭合围栏被打断");

    /* 段落就地编辑：不扩张、不回退。 */
    md_expect_route("alpha\n\n", 120, &plain, 10, 'A', MD_ROUTE_NONE, "段落就地编辑");

    /* 区域跨度：任何编辑都把左右邻居一起拉进区域。编辑可以毁掉一个块
     * （`</div>` 改成 `</biv>` 就不再是 HTML 块、`---` 少一个连字符就不再是
     * 分隔线），剩下的文本会并进前一个块，只重解析编辑点所在的块就会把邻居
     * 的终点留在旧位置。区域因此是三个顶层块，但仍然只覆盖这三块。 */
    md_expect_region("alpha\n\n", 120, &plain, 10, 'A', 11, 41, "段落就地编辑扩张两个邻居");
    /* 区域里出现 `]` 但后面不是冒号：这不是引用定义，必须继续走区域重解析。
     * 把它当成定义会静默退回全量，路由码与区域跨度都会暴露这一点。 */
    md_expect_region("a]b\n\n", 120, &plain, 10, 'A', 11, 200, "含 ] 的段落仍走区域");
    md_expect_route("a]b\n\n", 120, &plain, 10, 'A', MD_ROUTE_NONE, "含 ] 的段落仍走区域");
    /* 区域里确实有引用定义：定义是文档全局的，改它可能影响区域外的行内解析，
     * 所以这条守卫有自己的路由码，不能与“定义凭空出现”混在一起。 */
    md_expect_route("seed [b]\n\n[b]: /u\n\ntail\n\n", 120, &plain, 16, 'v',
                    MD_ROUTE_DEFINITION, "区域里出现引用定义");
    /* 区域文本的倒数第二个字节是 `]`（后面只有一个换行，`to` 是开区间）：
     * 扫描在循环边界上收尾，走的是“扫完没找到冒号”的落空分支，而不是中途
     * `!hit` 早退的那一条。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("tail]\n");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 2;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "tail]\n", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'x';
            doc = yamd_md_parse(text, len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }
    {
        size_t code_span_head = strlen(code_head);
        md_expect_region(code_head, 100, &plain, 7, 'C', code_span_head + 1, 200,
                         "代码块就地编辑扩张");
        md_expect_region(math_head, 120, &math, 3, 'y', strlen(math_head) + 1, 200,
                         "公式块就地编辑扩张");
    }

    /* 在文档末尾插入（edit_start == edit_end == len）：这是正常的区域路径，
     * 不能因为插入分支被换成就近的回退。 */
    {
        size_t units = 200;
        size_t old_len = units * unit_len;
        char *old_text = (char *)malloc(old_len + 1);
        char *new_text = (char *)malloc(old_len + 8);
        yamd_md_document *doc = NULL;
        size_t i;

        YAMD_CHECK(old_text != NULL && new_text != NULL);
        if (old_text && new_text) {
            for (i = 0; i < units; i++) memcpy(old_text + i * unit_len, "para text\n\n", unit_len);
            old_text[old_len] = '\0';
            memcpy(new_text, old_text, old_len);
            memcpy(new_text + old_len, "tail\n", 5);
            doc = yamd_md_parse(old_text, old_len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, new_text, old_len + 5, old_len, old_len) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(old_text);
        free(new_text);
    }

    /* 文末的类型 6 HTML 块（靠空行结束）停在文件末尾：它没有终止符，边界就是
     * 它的真实结尾，尾部判定不能因为“块还开着”就回退全量——类型 6-7 与表格
     * 的终点由空行/最后一行决定，区域停在块尾时终点字节不变。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("<div>\nraw\n");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 6;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "<div>\nraw\n", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'R';
            doc = yamd_md_parse(text, len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }

    /* 文末已闭合的公式块，后面还跟一个空行：区域最后一块就是它，但块已经闭合
     * （`was_open` 是假），而且它的终点比区域终点早几个字节。尾部判定必须先看
     * “有没有块开着”，再看终点是否落在边界上——只看最后一块的类型，任何以公式
     * 块结尾的文档每次编辑都会回退全量。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("$$\nx = 1\n$$\n\n");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 3;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "$$\nx = 1\n$$\n\n", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'y';
            doc = yamd_md_parse(text, len, &math);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }

    /* 文末已闭合的围栏代码块，且文件末尾没有换行：块的终点正好落在区域终点上，
     * 但块已经闭合（`was_open` 是假）。尾部判定必须先看“有没有块开着”，
     * 不能只看最后一块的类型和终点位置。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("```\ncode\n```");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 7;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "```\ncode\n```", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'C';
            doc = yamd_md_parse(text, len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }

    /* 文末的缩进代码块：它没有围栏，边界就是它的真实结尾，就地编辑不能因为
     * “最后一块停在区域边界上”就回退全量。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("    code line\n    more code\n");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 5;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "    code line\n    more code\n", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'C';
            doc = yamd_md_parse(text, len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }

    /* 文末已闭合的围栏代码块：最后一块就是它自己，闭合围栏在区域里，
     * 不能因为“它停在区域边界上”而回退。 */
    {
        size_t units = 120;
        size_t tail_len = strlen("```\ncode line\n```\n");
        size_t len = units * unit_len + tail_len;
        char *text = (char *)malloc(len + 1);
        char *next = (char *)malloc(len + 1);
        yamd_md_document *doc;
        size_t i, pos = units * unit_len + 6;

        YAMD_CHECK(text != NULL && next != NULL);
        if (text && next) {
            for (i = 0; i < units; i++) memcpy(text + i * unit_len, "para text\n\n", unit_len);
            memcpy(text + units * unit_len, "```\ncode line\n```\n", tail_len);
            text[len] = '\0';
            memcpy(next, text, len + 1);
            next[pos] = 'C';
            doc = yamd_md_parse(text, len, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, next, len, pos, pos + 1) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                yamd_md_free(doc);
            }
        }
        free(text);
        free(next);
    }

    /* 整篇替换成只有空白行的文档：区域重解析出 0 个块，尾部检查必须能处理
     * 空链表。 */
    {
        size_t n = 1100;
        char *old_text = (char *)malloc(n + 10);
        char *new_text = (char *)malloc(n + 10);
        yamd_md_document *doc;

        YAMD_CHECK(old_text != NULL && new_text != NULL);
        if (old_text && new_text) {
            memcpy(old_text, "```\n", 4);
            memset(old_text + 4, 'x', n);
            memcpy(old_text + 4 + n, "\n```\n", 5);
            memset(new_text, ' ', n + 9);
            new_text[n + 9] = '\0';
            doc = yamd_md_parse(old_text, n + 9, &plain);
            YAMD_CHECK(doc != NULL);
            if (doc) {
                YAMD_CHECK(yamd_md_update(doc, new_text, n + 9, 0, n + 9) == 1);
                YAMD_CHECK(md_test_update_route() == MD_ROUTE_NONE);
                YAMD_CHECK(yamd_md_root_const(doc)->first_child == NULL);
                yamd_md_free(doc);
            }
        }
        free(old_text);
        free(new_text);
    }
}

/* 第二批白盒探针：公共 API 构造不出的空切片/伪造节点状态，直接问扫描器 —
 * 守卫被绕过后返回值和“空行”这件事实分裂，测试才有东西可断言。 */
static void case_block_guard_sites2(void) {
    YAMD_CHECK(md_test_block_guard_site2(1) == 0); /* 围栏代码，空行 */
    YAMD_CHECK(md_test_block_guard_site2(2) == 0); /* 分隔线，空行 */
    YAMD_CHECK(md_test_block_guard_site2(3) == 0); /* setext，空行 */
    YAMD_CHECK(md_test_block_guard_site2(4) == 0); /* 列表标记，空行 */
    YAMD_CHECK(md_test_block_guard_site2(5) == 0); /* maybe_special，空行 */
    YAMD_CHECK(md_test_block_guard_site2(6) == 0); /* 段落里的 "2." 必须撤销 */
    YAMD_CHECK(md_test_block_guard_site2(7) == (int)YAMD_MD_DOCUMENT); /* 空行不建段落 */
    YAMD_CHECK(md_test_block_guard_site2(8) == 11); /* 段内 raw 映射到第一段 */
    YAMD_CHECK(md_test_block_guard_site2(9) == 0); /* 空白到切片末尾的开标签 */
}

static void case_inline_guard_sites2(void) {
    YAMD_CHECK(md_test_inline_guard_site2(1) == 0); /* URI autolink 切片用尽 */
    YAMD_CHECK(md_test_inline_guard_site2(2) == 0); /* email autolink 首字符非法 */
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
    { "TC-MD-ALLOC-RET", "分配失败返回值：行内 29 处分配失败返回 0，成功路径返回 1", 1, case_alloc_return_edges },
    { "TC-MD-INLINE-GUARD", "行内守卫：空 Emoji 名、缺失/双定界符、未闭合标签与空实体名", 1, case_inline_guard_edges },
    { "TC-MD-BLOCK-EDGE", "块级边界：HTML 标签属性、表格结束、尾随空白与更新守卫", 1, case_block_edges },
    { "TC-MD-UTF8-EDGE", "UTF-8 解码边界：overlong、截断、代理区、上限与孤立续字节", 1, case_utf8_decode_edges },
    { "TC-MD-BUF-EDGE", "缓冲区边界：扩容失败与注入计数用尽后的返回值", 1, case_buf_alloc_edges },
    { "TC-MD-ANCHOR-EDGE", "标题锚点：代码段、软换行、空 slug 与重复标题后缀", 1, case_heading_anchor_edges },
    { "TC-MD-UPDATE-EDGE", "增量更新边界：范围越界、索引缺失、扩容失败与全量重解析失败", 1, case_update_alloc_edges },
    { "TC-MD-BLOCK-GUARD", "块级守卫探针：扫描器截断、段映射空隙与行内容分配失败", 1, case_block_guard_sites },
    { "TC-MD-CONTAIN", "容器关系矩阵：文档/引用/列表项/列表与全部节点类型的配对判定", 1, case_can_contain_matrix },
    { "TC-MD-UPDATE-DIFF", "增量更新等价性：各类块的插入删除与全量解析逐字节一致", 1, case_update_differential },
    { "TC-MD-UPDATE-GLOBAL", "文档级状态：打开 toc 时增量更新必须与全量解析一致", 1, case_update_global_features },
    { "TC-MD-UPDATE-ROUTE", "增量更新回退路由：截断标记必须清除，尾部空白后的编辑必须整体回退", 1, case_update_route_guards },
    { "TC-MD-UPDATE-BYPASS", "增量更新旁路守卫：文档过小、全局特性、表格块与末尾插入的路由", 1, case_update_bypass_guards },
    { "TC-MD-BLOCK-GUARD2", "块级守卫探针二：空行上的围栏/分隔线/setext/列表标记与段映射", 1, case_block_guard_sites2 },
    { "TC-MD-INLINE-GUARD2", "行内守卫探针二：autolink 切片用尽与非法首字符", 1, case_inline_guard_sites2 },
    { "TC-MD-INDENT-EDGE", "块起始标记的缩进边界：四位缩进与关闭扩展时的判定", 1, case_marker_indent_edges },
    { "TC-MD-TABLE-EDGE", "表格语法边界：代码段管道、分隔行校验、表头行数与表体终止", 1, case_table_syntax_edges },
    { "TC-MD-LIMIT", "复杂度上限：深层嵌套与超长单行安全截断，普通输入不受影响", 1, case_complexity_limit },
    { "TC-MD-OPTIONS", "选项矩阵：Typora/GFM 选项的 4096 种组合均可解析且满足 I2", 1, case_option_matrix },
    { "TC-MD-M2-TREE", "语法树：标题、引用、列表与链接的节点类型和属性", 1, case_tree_shape },
    { "TC-MD-TABLE-RANGE", "表格源码范围：表头与数据行满足不变量 I2", 1, case_table_ranges },
};

const yamd_test_suite yamd_suite_md = { "md", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
