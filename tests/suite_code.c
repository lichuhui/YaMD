/* M6 code syntax highlighting (docs/06 §6.5.7, TC-CODE-001..005): thirty core
 * languages colour a representative snippet with the expected lexical classes,
 * a user grammar in the configuration format registers and highlights a custom
 * language, every name in Typora's language list resolves case-insensitively,
 * editing one line re-scans only until the line state matches what it was, and
 * a five-thousand-line block's text is laid out plain first and highlighted
 * within the 50 ms budget. */
#include "test.h"

#include "core/display.h"
#include "core/edit_rules.h"
#include "core/layout.h"
#include "core/lazy.h"
#include "core/md.h"
#include "core/syntax.h"
#include "core/theme.h"
#include "service/theme.h"
#include "shell/app.h"
#include "service/task.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "support/clock.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#else
#  include <sys/stat.h>
#endif

static const yamd_syntax_definition *code_lang(const char *name) {
    return yamd_syntax_lookup(name, strlen(name));
}

static const yamd_box *code_nth(const yamd_box *box, int n) {
    const yamd_box *child = box ? box->first_child : NULL;
    while (child && n > 0) {
        child = child->next;
        n--;
    }
    return child;
}

static int code_count_type(const yamd_box *box, yamd_box_type type) {
    const yamd_box *child;
    int n = 0;
    if (!box) return 0;
    for (child = box->first_child; child; child = child->next) {
        if (child->type == type) n++;
        n += code_count_type(child, type);
    }
    return n;
}

/* Parses `markdown` and lays it out with highlighting on or off. */
static yamd_box *code_layout(const char *markdown, int highlight) {
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *md;
    yamd_box *box;

    yamd_md_options_typora(&md_options);
    md = yamd_md_parse(markdown, strlen(markdown), &md_options);
    if (!md) return NULL;
    yamd_layout_options_init(&options);
    options.width = 480.0;
    options.highlight_code = highlight;
    box = yamd_layout_document(md, &options);
    yamd_md_free(md);
    return box;
}

static void code_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static const yamd_box *code_view_block(yamd_doc_view *view) {
    int i, count = yamd_doc_view_block_count(view);
    for (i = 0; i < count; i++) {
        const yamd_box *box = yamd_doc_view_block_box(view, i);
        if (box && box->role == YAMD_BOX_ROLE_CODE) return box;
    }
    return NULL;
}

static int code_box_has_syntax(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return 0;
    if (box->type == YAMD_BOX_RUN && box->syntax != YAMD_SYNTAX_TEXT) return 1;
    for (child = box->first_child; child; child = child->next)
        if (code_box_has_syntax(child)) return 1;
    return 0;
}

static int code_line_has_kind(const yamd_box *line, const char *text, yamd_syntax_kind kind) {
    const yamd_box *run;
    for (run = line ? line->first_child : NULL; run; run = run->next) {
        if (run->type != YAMD_BOX_RUN) continue;
        if (run->text && strcmp(run->text, text) == 0 && run->syntax == kind) return 1;
    }
    return 0;
}

static const yamd_box *code_find_role(const yamd_box *box, int role) {
    const yamd_box *child;
    if (!box) return NULL;
    if ((int)box->role == role) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = code_find_role(child, role);
        if (hit) return hit;
    }
    return NULL;
}

static const yamd_box *code_view_any_code(yamd_doc_view *view) {
    int i, count = yamd_doc_view_block_count(view);
    for (i = 0; i < count; i++) {
        const yamd_box *box = yamd_doc_view_block_box(view, i);
        const yamd_box *hit = code_find_role(box, YAMD_BOX_ROLE_CODE);
        if (hit) return hit;
    }
    return NULL;
}

typedef struct code_cancel_job {
    volatile int started;
    volatile int release;
    volatile int cancel;
    volatile int ran;
} code_cancel_job;

static void code_spin_wait(volatile int *flag) {
    while (!*flag) {
        /* spin; the worker sets the flag within microseconds */
    }
}

static void code_task_wait_run(void *user) {
    code_cancel_job *job = (code_cancel_job *)user;
    job->started = 1;
    while (!job->release) {
    }
    job->ran++;
}

static void code_task_cancel_run(void *user) {
    code_cancel_job *job = (code_cancel_job *)user;
    double until;
    job->started = 1;
    while (!job->cancel) {
    }
    /* Give the waiter a window to prove it actually waited for this return. */
    until = yamd_clock_system() + 0.005;
    while (yamd_clock_system() < until) {
    }
    job->ran++;
}

static int code_is_span_kind(yamd_syntax_kind k) {
    return (unsigned)k <= (unsigned)YAMD_SYNTAX_TYPE;
}

/* Every byte of `text` is covered by its spans in order, and adjacent spans
 * have different kinds. */
static int code_check_cover(const yamd_syntax_definition *def, const char *text) {
    yamd_syntax_tokens tokens;
    size_t at = 0;
    int i, ok = 1;

    yamd_syntax_tokens_init(&tokens);
    if (yamd_syntax_highlight(def, text, strlen(text), &tokens) != 0) {
        yamd_syntax_tokens_free(&tokens);
        return 0;
    }
    for (i = 0; i < tokens.count; i++) {
        const yamd_syntax_span *sp = &tokens.items[i];
        if (sp->start != at || sp->len == 0 || !code_is_span_kind(sp->kind)) ok = 0;
        if (i > 0 && tokens.items[i - 1].kind == sp->kind) ok = 0;
        at = sp->start + sp->len;
    }
    if (at != strlen(text)) ok = 0;
    yamd_syntax_tokens_free(&tokens);
    return ok;
}

/* The first token of `text` that covers `pos` and its kind. Returns 0 when no
 * token covers it. */
static int code_kind_at(const yamd_syntax_definition *def, const char *text, size_t pos,
                        size_t *span_start, size_t *span_len, yamd_syntax_kind *kind) {
    yamd_syntax_tokens tokens;
    int i, found = 0;
    yamd_syntax_tokens_init(&tokens);
    if (yamd_syntax_highlight(def, text, strlen(text), &tokens) != 0) {
        yamd_syntax_tokens_free(&tokens);
        return 0;
    }
    for (i = 0; i < tokens.count; i++) {
        const yamd_syntax_span *sp = &tokens.items[i];
        if (pos >= sp->start && pos < sp->start + sp->len) {
            if (span_start) *span_start = sp->start;
            if (span_len) *span_len = sp->len;
            if (kind) *kind = sp->kind;
            found = 1;
            break;
        }
    }
    yamd_syntax_tokens_free(&tokens);
    return found;
}

typedef struct code_expect {
    const char *needle;
    yamd_syntax_kind kind;
    int exact; /* 1: the token starts at the needle's first byte */
} code_expect;

typedef struct code_sample {
    const char *lang;
    const char *text;
    const code_expect *expect;
    int expect_count;
} code_sample;

#define E(needle_, kind_) { needle_, kind_, 1 }
#define EP(needle_, kind_) { needle_, kind_, 0 }

/* Thirty languages, one snippet each, with the class of every construct the
 * language's definition claims to colour: comments, keywords, literals, type
 * names, numbers, strings and (for markup) tags and attributes. */
static const code_expect k_expect_c[] = {
    E("#include", YAMD_SYNTAX_KEYWORD), E("size_t", YAMD_SYNTAX_TYPE),
    E("void", YAMD_SYNTAX_KEYWORD), EP("main", YAMD_SYNTAX_TEXT),
    E("// count", YAMD_SYNTAX_COMMENT), EP("printf", YAMD_SYNTAX_TEXT),
    E("\"hi\"", YAMD_SYNTAX_STRING), E("return", YAMD_SYNTAX_KEYWORD),
    E("42", YAMD_SYNTAX_NUMBER)};
static const char k_src_c[] = "#include <stdio.h>\n"
                              "size_t main(void) {\n"
                              "    // count\n"
                              "    printf(\"hi\");\n"
                              "    return 42;\n"
                              "}\n";
static const code_expect k_expect_cpp[] = {
    E("class", YAMD_SYNTAX_KEYWORD), EP("Box", YAMD_SYNTAX_TEXT),
    E("public", YAMD_SYNTAX_KEYWORD), E("int", YAMD_SYNTAX_KEYWORD),
    E("0", YAMD_SYNTAX_NUMBER), E("// note", YAMD_SYNTAX_COMMENT),
    E("const", YAMD_SYNTAX_KEYWORD), E("\"x\"", YAMD_SYNTAX_STRING)};
static const char k_src_cpp[] = "class Box { public: int n = 0; };\n"
                                "// note\n"
                                "const char *s = \"x\";\n";
static const code_expect k_expect_cs[] = {
    E("public", YAMD_SYNTAX_KEYWORD), E("class", YAMD_SYNTAX_KEYWORD),
    E("int", YAMD_SYNTAX_KEYWORD), E("7", YAMD_SYNTAX_NUMBER),
    E("// note", YAMD_SYNTAX_COMMENT), E("true", YAMD_SYNTAX_LITERAL),
    E("\"x\"", YAMD_SYNTAX_STRING), E("string", YAMD_SYNTAX_KEYWORD)};
static const char k_src_cs[] = "public class Box {\n"
                               "  int n = 7; // note\n"
                               "  bool ok = true;\n"
                               "  string s = \"x\";\n"
                               "}\n";
static const code_expect k_expect_java[] = {
    E("public", YAMD_SYNTAX_KEYWORD), E("class", YAMD_SYNTAX_KEYWORD),
    E("static", YAMD_SYNTAX_KEYWORD), E("void", YAMD_SYNTAX_KEYWORD),
    E("String", YAMD_SYNTAX_TYPE), E("\"hi\"", YAMD_SYNTAX_STRING),
    E("3", YAMD_SYNTAX_NUMBER), E("// c", YAMD_SYNTAX_COMMENT)};
static const char k_src_java[] = "public class Main {\n"
                                 "  static void run() { String s = \"hi\"; int n = 3; } // c\n"
                                 "}\n";
static const code_expect k_expect_js[] = {
    E("const", YAMD_SYNTAX_KEYWORD), E("1", YAMD_SYNTAX_NUMBER),
    E("// add", YAMD_SYNTAX_COMMENT), E("let", YAMD_SYNTAX_KEYWORD),
    E("`hi`", YAMD_SYNTAX_STRING), E("return", YAMD_SYNTAX_KEYWORD),
    E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_js[] = "const f = (x) => x + 1; // add\n"
                               "let s = `hi`;\n"
                               "return true;\n";
static const code_expect k_expect_ts[] = {
    E("interface", YAMD_SYNTAX_KEYWORD), E("number", YAMD_SYNTAX_KEYWORD),
    E("const", YAMD_SYNTAX_KEYWORD), E("1", YAMD_SYNTAX_NUMBER),
    E("// note", YAMD_SYNTAX_COMMENT), E("string", YAMD_SYNTAX_KEYWORD),
    E("\"x\"", YAMD_SYNTAX_STRING)};
static const char k_src_ts[] = "interface Point { x: number; }\n"
                               "const p: Point = { x: 1 };\n"
                               "let s: string = \"x\"; // note\n";
static const code_expect k_expect_py[] = {
    E("def", YAMD_SYNTAX_KEYWORD), EP("add", YAMD_SYNTAX_TEXT),
    E("\"\"\"doc", YAMD_SYNTAX_STRING), E("more\"\"\"", YAMD_SYNTAX_STRING),
    E("# note", YAMD_SYNTAX_COMMENT), E("return", YAMD_SYNTAX_KEYWORD),
    E("1", YAMD_SYNTAX_NUMBER), E("None", YAMD_SYNTAX_LITERAL),
    E("int", YAMD_SYNTAX_TYPE)};
static const char k_src_py[] = "def add(a, b):\n"
                               "    \"\"\"doc\n"
                               "more\"\"\"\n"
                               "    # note\n"
                               "    return a + 1\n"
                               "\n"
                               "ok: int = None\n";
static const code_expect k_expect_go[] = {
    E("package", YAMD_SYNTAX_KEYWORD), E("func", YAMD_SYNTAX_KEYWORD),
    E("int", YAMD_SYNTAX_TYPE), E("// note", YAMD_SYNTAX_COMMENT),
    E("return", YAMD_SYNTAX_KEYWORD), E("1", YAMD_SYNTAX_NUMBER),
    E("var", YAMD_SYNTAX_KEYWORD), E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_go[] = "package main\n"
                               "\n"
                               "func add(a int) int {\n"
                               "    // note\n"
                               "    return a + 1\n"
                               "}\n"
                               "\n"
                               "var ok = true\n";
static const code_expect k_expect_rust[] = {
    E("fn", YAMD_SYNTAX_KEYWORD), E("let", YAMD_SYNTAX_KEYWORD),
    E("i32", YAMD_SYNTAX_TYPE), E("5", YAMD_SYNTAX_NUMBER),
    E("// note", YAMD_SYNTAX_COMMENT), E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_rust[] = "fn main() {\n"
                                 "    let x: i32 = 5; // note\n"
                                 "    println!(\"hi\");\n"
                                 "}\n";
static const code_expect k_expect_ruby[] = {
    E("def", YAMD_SYNTAX_KEYWORD), E("\"hi ", YAMD_SYNTAX_STRING),
    E("#{name}", YAMD_SYNTAX_TEXT),
    E("# note", YAMD_SYNTAX_COMMENT), E("42", YAMD_SYNTAX_NUMBER),
    E("end", YAMD_SYNTAX_KEYWORD), E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_ruby[] = "def greet(name)\n"
                                 "  puts \"hi #{name}\"\n"
                                 "  # note\n"
                                 "  ok = true\n"
                                 "  42\n"
                                 "end\n";
static const code_expect k_expect_php[] = {
    E("<?php", YAMD_SYNTAX_KEYWORD), E("function", YAMD_SYNTAX_KEYWORD),
    E("// note", YAMD_SYNTAX_COMMENT), E("return", YAMD_SYNTAX_KEYWORD),
    E("1", YAMD_SYNTAX_NUMBER), E("\"hi\"", YAMD_SYNTAX_STRING),
    E("?>", YAMD_SYNTAX_KEYWORD)};
static const char k_src_php[] = "<?php\n"
                                "function f($x) {\n"
                                "    // note\n"
                                "    return $x + 1;\n"
                                "}\n"
                                "$s = \"hi\";\n"
                                "?>\n";
static const code_expect k_expect_swift[] = {
    E("func", YAMD_SYNTAX_KEYWORD), E("Int", YAMD_SYNTAX_TYPE),
    E("// note", YAMD_SYNTAX_COMMENT), E("return", YAMD_SYNTAX_KEYWORD),
    E("1", YAMD_SYNTAX_NUMBER), E("let", YAMD_SYNTAX_KEYWORD),
    E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_swift[] = "func add(a: Int, b: Int) -> Int {\n"
                                  "    // note\n"
                                  "    return a + 1\n"
                                  "}\n"
                                  "let s = \"hi\"\n";
static const code_expect k_expect_kotlin[] = {
    E("fun", YAMD_SYNTAX_KEYWORD), E("// note", YAMD_SYNTAX_COMMENT),
    E("val", YAMD_SYNTAX_KEYWORD), E("Int", YAMD_SYNTAX_TYPE),
    E("3", YAMD_SYNTAX_NUMBER), E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_kotlin[] = "fun main() {\n"
                                   "    // note\n"
                                   "    val x: Int = 3\n"
                                   "    println(\"hi\")\n"
                                   "}\n";
static const code_expect k_expect_scala[] = {
    E("object", YAMD_SYNTAX_KEYWORD), E("// note", YAMD_SYNTAX_COMMENT),
    E("def", YAMD_SYNTAX_KEYWORD), E("Int", YAMD_SYNTAX_TYPE),
    E("1", YAMD_SYNTAX_NUMBER), E("val", YAMD_SYNTAX_KEYWORD),
    E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_scala[] = "object Main {\n"
                                  "  // note\n"
                                  "  def add(a: Int): Int = a + 1\n"
                                  "}\n"
                                  "val s = \"hi\"\n";
static const code_expect k_expect_dart[] = {
    E("void", YAMD_SYNTAX_KEYWORD), E("// note", YAMD_SYNTAX_COMMENT),
    E("var", YAMD_SYNTAX_KEYWORD), E("3", YAMD_SYNTAX_NUMBER),
    E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_dart[] = "void main() {\n"
                                 "  // note\n"
                                 "  var x = 3;\n"
                                 "  print(\"hi\");\n"
                                 "}\n";
static const code_expect k_expect_objc[] = {
    E("@interface", YAMD_SYNTAX_KEYWORD), E("NSObject", YAMD_SYNTAX_TYPE),
    E("void", YAMD_SYNTAX_KEYWORD), E("// note", YAMD_SYNTAX_COMMENT),
    E("return", YAMD_SYNTAX_KEYWORD), E("@end", YAMD_SYNTAX_KEYWORD)};
static const char k_src_objc[] = "@interface Foo : NSObject\n"
                                 "- (void)run {\n"
                                 "    // note\n"
                                 "    return;\n"
                                 "}\n"
                                 "@end\n";
static const code_expect k_expect_shell[] = {
    E("if", YAMD_SYNTAX_KEYWORD), E("\"$x\"", YAMD_SYNTAX_STRING),
    E("1", YAMD_SYNTAX_NUMBER), E("then", YAMD_SYNTAX_KEYWORD),
    E("# note", YAMD_SYNTAX_COMMENT), E("echo", YAMD_SYNTAX_KEYWORD),
    E("\"hi\"", YAMD_SYNTAX_STRING), E("fi", YAMD_SYNTAX_KEYWORD)};
static const char k_src_shell[] = "if [ \"$x\" = 1 ]; then\n"
                                  "  # note\n"
                                  "  echo \"hi\"\n"
                                  "fi\n";
static const code_expect k_expect_ps[] = {
    E("function", YAMD_SYNTAX_KEYWORD), E("# note", YAMD_SYNTAX_COMMENT),
    E("param", YAMD_SYNTAX_KEYWORD), E("return", YAMD_SYNTAX_KEYWORD),
    E("1", YAMD_SYNTAX_NUMBER), E("$true", YAMD_SYNTAX_LITERAL)};
static const char k_src_ps[] = "function Get-Item {\n"
                               "  # note\n"
                               "  param($path)\n"
                               "  return 1\n"
                               "}\n"
                               "$ok = $true\n";
static const code_expect k_expect_sql[] = {
    E("select", YAMD_SYNTAX_KEYWORD), E("from", YAMD_SYNTAX_KEYWORD),
    E("42", YAMD_SYNTAX_NUMBER), E("and", YAMD_SYNTAX_KEYWORD),
    E("'x'", YAMD_SYNTAX_STRING), E("-- note", YAMD_SYNTAX_COMMENT),
    E("null", YAMD_SYNTAX_LITERAL)};
static const char k_src_sql[] = "select id, name from users\n"
                                "where id = 42 and name = 'x' -- note\n"
                                "or name is null\n";
static const code_expect k_expect_html[] = {
    E("<!-- note -->", YAMD_SYNTAX_COMMENT), E("div", YAMD_SYNTAX_KEYWORD),
    E("class", YAMD_SYNTAX_TYPE), E("\"box\"", YAMD_SYNTAX_STRING),
    E("id", YAMD_SYNTAX_TYPE), E("'a'", YAMD_SYNTAX_STRING),
    EP("hi", YAMD_SYNTAX_TEXT)};
static const char k_src_html[] = "<!-- note -->\n"
                                 "<div class=\"box\" id='a'>hi</div>\n";
static const code_expect k_expect_css[] = {
    E("/* note */", YAMD_SYNTAX_COMMENT), EP("body", YAMD_SYNTAX_TEXT),
    E("color", YAMD_SYNTAX_TYPE), E("#ff0000", YAMD_SYNTAX_NUMBER),
    E("margin", YAMD_SYNTAX_TYPE), E("10px", YAMD_SYNTAX_NUMBER)};
static const char k_src_css[] = "/* note */\n"
                                "body {\n"
                                "  color: #ff0000;\n"
                                "  margin: 10px;\n"
                                "}\n";
static const code_expect k_expect_xml[] = {
    E("xml", YAMD_SYNTAX_KEYWORD), E("version", YAMD_SYNTAX_TYPE),
    E("\"1.0\"", YAMD_SYNTAX_STRING), E("root", YAMD_SYNTAX_KEYWORD),
    E("id", YAMD_SYNTAX_TYPE), E("\"1\"", YAMD_SYNTAX_STRING),
    EP("text", YAMD_SYNTAX_TEXT)};
static const char k_src_xml[] = "<?xml version=\"1.0\"?>\n"
                                "<root id=\"1\">text</root>\n";
static const code_expect k_expect_json[] = {
    E("\"name\"", YAMD_SYNTAX_STRING), E("\"x\"", YAMD_SYNTAX_STRING),
    E("12", YAMD_SYNTAX_NUMBER), E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_json[] = "{\n"
                                 "  \"name\": \"x\",\n"
                                 "  \"n\": 12,\n"
                                 "  \"ok\": true\n"
                                 "}\n";
static const code_expect k_expect_yaml[] = {
    E("name", YAMD_SYNTAX_TYPE), EP("demo", YAMD_SYNTAX_TEXT),
    E("# note", YAMD_SYNTAX_COMMENT), E("count", YAMD_SYNTAX_TYPE),
    E("3", YAMD_SYNTAX_NUMBER), E("ok", YAMD_SYNTAX_TYPE),
    E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_yaml[] = "name: demo # note\n"
                                 "count: 3\n"
                                 "ok: true\n";
static const code_expect k_expect_toml[] = {
    E("\"x\"", YAMD_SYNTAX_STRING), E("# note", YAMD_SYNTAX_COMMENT),
    E("3", YAMD_SYNTAX_NUMBER), E("true", YAMD_SYNTAX_LITERAL)};
static const char k_src_toml[] = "name = \"x\" # note\n"
                                 "count = 3\n"
                                 "ok = true\n";
static const code_expect k_expect_lua[] = {
    E("local", YAMD_SYNTAX_KEYWORD), E("function", YAMD_SYNTAX_KEYWORD),
    E("-- note", YAMD_SYNTAX_COMMENT), E("return", YAMD_SYNTAX_KEYWORD),
    E("1", YAMD_SYNTAX_NUMBER), E("end", YAMD_SYNTAX_KEYWORD),
    E("\"hi\"", YAMD_SYNTAX_STRING)};
static const char k_src_lua[] = "local function add(a)\n"
                                "  -- note\n"
                                "  return a + 1\n"
                                "end\n"
                                "local s = \"hi\"\n";
static const code_expect k_expect_perl[] = {
    E("sub", YAMD_SYNTAX_KEYWORD), E("# note", YAMD_SYNTAX_COMMENT),
    E("my", YAMD_SYNTAX_KEYWORD), E("\"hi\"", YAMD_SYNTAX_STRING),
    E("return", YAMD_SYNTAX_KEYWORD), E("1", YAMD_SYNTAX_NUMBER)};
static const char k_src_perl[] = "sub add {\n"
                                 "  # note\n"
                                 "  my $x = \"hi\";\n"
                                 "  return 1;\n"
                                 "}\n";
static const code_expect k_expect_r[] = {
    E("function", YAMD_SYNTAX_KEYWORD), E("# note", YAMD_SYNTAX_COMMENT),
    E("if", YAMD_SYNTAX_KEYWORD), E("1", YAMD_SYNTAX_NUMBER),
    E("return", YAMD_SYNTAX_KEYWORD), E("TRUE", YAMD_SYNTAX_LITERAL)};
static const char k_src_r[] = "f <- function(x) {\n"
                              "  # note\n"
                              "  if (x > 1) return(TRUE)\n"
                              "}\n";
static const code_expect k_expect_hs[] = {
    E("Int", YAMD_SYNTAX_TYPE), E("1", YAMD_SYNTAX_NUMBER),
    E("-- note", YAMD_SYNTAX_COMMENT), E("\"hi\"", YAMD_SYNTAX_STRING),
    E("True", YAMD_SYNTAX_LITERAL)};
static const char k_src_hs[] = "add :: Int -> Int\n"
                               "add x = x + 1 -- note\n"
                               "msg = \"hi\"\n"
                               "ok = True\n";
static const code_expect k_expect_md[] = {
    E("# Title", YAMD_SYNTAX_KEYWORD), E("-", YAMD_SYNTAX_KEYWORD),
    E("`code`", YAMD_SYNTAX_STRING)};
static const char k_src_md[] = "# Title\n"
                               "\n"
                               "- item\n"
                               "\n"
                               "`code`\n";

#define SAMPLE_(langname_, src_, expect_)                                                              \
    { langname_, src_, expect_, (int)(sizeof(expect_) / sizeof((expect_)[0])) }
#define SAMPLE(lang_, expect_) SAMPLE_(#lang_, k_src_##lang_, expect_)

static const code_sample k_samples[] = {
    SAMPLE(c, k_expect_c),       SAMPLE(cpp, k_expect_cpp),   SAMPLE(cs, k_expect_cs),
    SAMPLE(java, k_expect_java), SAMPLE(js, k_expect_js),     SAMPLE(ts, k_expect_ts),
    SAMPLE(py, k_expect_py),     SAMPLE(go, k_expect_go),     SAMPLE(rust, k_expect_rust),
    SAMPLE(ruby, k_expect_ruby), SAMPLE(php, k_expect_php),   SAMPLE(swift, k_expect_swift),
    SAMPLE(kotlin, k_expect_kotlin), SAMPLE(scala, k_expect_scala), SAMPLE(dart, k_expect_dart),
    SAMPLE(objc, k_expect_objc), SAMPLE(shell, k_expect_shell), SAMPLE(ps, k_expect_ps),
    SAMPLE(sql, k_expect_sql),   SAMPLE(html, k_expect_html), SAMPLE(css, k_expect_css),
    SAMPLE(xml, k_expect_xml),   SAMPLE(json, k_expect_json), SAMPLE(yaml, k_expect_yaml),
    SAMPLE(toml, k_expect_toml), SAMPLE(lua, k_expect_lua),   SAMPLE(perl, k_expect_perl),
    SAMPLE(r, k_expect_r),       SAMPLE(hs, k_expect_hs),     SAMPLE(md, k_expect_md)};

/* TC-CODE-001: the thirty core languages colour their snippets with the
 * expected lexical classes. Each span stream tiles the whole text; the layout
 * splits a labelled fence into syntax runs, each resolving to its theme token,
 * while an unlabelled fence stays one plain run; switching theme changes ink
 * only - the geometry (line widths, block height) is identical. */
static void case_code_core_languages(void) {
    /* FR-CODE-002, FR-CODE-008, FR-MD-012 */
    static const char k_markdown[] = "```c\n"
                                     "int x = 1; // c\n"
                                     "```\n";
    size_t i, j;
    int count = (int)(sizeof k_samples / sizeof k_samples[0]);

    YAMD_CHECK_INT(count, 30);
    for (i = 0; i < (size_t)count; i++) {
        const code_sample *s = &k_samples[i];
        const yamd_syntax_definition *def = code_lang(s->lang);
        YAMD_CHECK(def != NULL);
        if (!def) { yamd_test_note("missing language %s", s->lang); continue; }
        if (!code_check_cover(def, s->text)) yamd_test_note("cover failed: %s", s->lang);
        YAMD_CHECK(code_check_cover(def, s->text));
        for (j = 0; j < (size_t)s->expect_count; j++) {
            const code_expect *e = &s->expect[j];
            const char *hit = strstr(s->text, e->needle);
            size_t start = 0, len = 0;
            yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;
            YAMD_CHECK(hit != NULL);
            if (!hit) continue;
            YAMD_CHECK(code_kind_at(def, s->text, (size_t)(hit - s->text), &start, &len, &kind));
            if (!e->exact) continue;
            YAMD_CHECK_INT(kind, e->kind);
            YAMD_CHECK_INT(start, (size_t)(hit - s->text));
            YAMD_CHECK_INT(len, strlen(e->needle));
        }
    }

    /* Labelled fence: every run carries its syntax class and the theme resolves
     * it to the matching token; the text still tiles the line. */
    {
        yamd_box *colored = code_layout(k_markdown, 1);
        yamd_box *plain = code_layout(k_markdown, 0);
        const yamd_box *block, *line, *run, *pblock, *pline;
        const yamd_box *kw_run = NULL, *num_run = NULL, *comment_run = NULL;
        const yamd_box *text_run = NULL;
        yamd_theme light, dark;
        yamd_rgba kw_light, kw_dark;
        int runs = 0;
        double run_ink = 0.0;

        YAMD_CHECK(colored != NULL && plain != NULL);
        if (colored && plain) {
            block = code_nth(colored, 0);
            line = block ? block->first_child : NULL;
            pblock = code_nth(plain, 0);
            pline = pblock ? pblock->first_child : NULL;
            YAMD_CHECK(block != NULL && line != NULL && pblock != NULL && pline != NULL);
            YAMD_CHECK(block->role == YAMD_BOX_ROLE_CODE && pblock->role == YAMD_BOX_ROLE_CODE);
            YAMD_CHECK_INT((int)code_count_type(line, YAMD_BOX_RUN) >= 4, 1);
            {
                const yamd_box *prev_code = NULL;
                double last_end = 0.0;
                for (run = line ? line->first_child : NULL; run; run = run->next) {
                    if (run->type != YAMD_BOX_RUN) continue;
                    runs++;
                    /* The label is the first run; code runs tile the code column
                     * without gaps or overlap. */
                    if (run == (line ? line->first_child : NULL)) continue;
                    if (prev_code) YAMD_CHECK_NEAR(run->x, prev_code->x + prev_code->w, 0.001);
                    prev_code = run;
                    last_end = run->x + run->w;
                    if (run->text && strcmp(run->text, "int") == 0) kw_run = run;
                    if (run->text && strcmp(run->text, "1") == 0) num_run = run;
                    if (run->text && strcmp(run->text, "// c") == 0) comment_run = run;
                    if (run->text && strstr(run->text, "x") != NULL) text_run = run;
                    run_ink += run->w;
                }
                if (line && prev_code) YAMD_CHECK_NEAR(last_end, line->w, 0.001);
            }
            YAMD_CHECK(runs >= 4);
            YAMD_CHECK(kw_run != NULL && num_run != NULL && comment_run != NULL);
            YAMD_CHECK(text_run != NULL && text_run->syntax == YAMD_SYNTAX_TEXT);
            if (kw_run) YAMD_CHECK_INT(kw_run->syntax, YAMD_SYNTAX_KEYWORD);
            if (num_run) YAMD_CHECK_INT(num_run->syntax, YAMD_SYNTAX_NUMBER);
            if (comment_run) YAMD_CHECK_INT(comment_run->syntax, YAMD_SYNTAX_COMMENT);
            /* The runs end where the plain line ended, and the two layouts have
             * the same line width and block height: colour is not geometry. */
            if (line && pline) {
                YAMD_CHECK_NEAR(line->w, pline->w, 0.001);
                YAMD_CHECK_NEAR(block->h, pblock->h, 0.001);
                YAMD_CHECK_NEAR(line->w, ((const yamd_box *)pline->last_child)->x +
                                              ((const yamd_box *)pline->last_child)->w,
                                0.001);
            }
            (void)run_ink;

            yamd_theme_init(&light, YAMD_THEME_LIGHT);
            yamd_theme_init(&dark, YAMD_THEME_DARK);
            if (kw_run) {
                kw_light = yamd_theme_foreground(&light, kw_run, YAMD_PLACE_CODE);
                kw_dark = yamd_theme_foreground(&dark, kw_run, YAMD_PLACE_CODE);
                YAMD_CHECK_MEM(&kw_light, &light.token[YAMD_THEME_CODE_KEYWORD],
                               sizeof kw_light);
                YAMD_CHECK_MEM(&kw_dark, &dark.token[YAMD_THEME_CODE_KEYWORD], sizeof kw_dark);
                YAMD_CHECK(kw_light.r != kw_dark.r || kw_light.g != kw_dark.g ||
                           kw_light.b != kw_dark.b);
            }
            if (text_run) {
                yamd_rgba ink = yamd_theme_foreground(&light, text_run, YAMD_PLACE_CODE);
                YAMD_CHECK_MEM(&ink, &light.token[YAMD_THEME_CODE_TEXT], sizeof ink);
            }
        }
        yamd_box_free(colored);
        yamd_box_free(plain);
    }

    /* Unlabelled fence stays one plain run per line (the old path is untouched). */
    {
        yamd_box *box = code_layout("```\nx = 1 // y\n```\n", 1);
        const yamd_box *block = code_nth(box, 0);
        const yamd_box *line = block ? block->first_child : NULL;
        YAMD_CHECK(line != NULL);
        if (line) {
            YAMD_CHECK_INT((int)code_count_type(line, YAMD_BOX_RUN), 2); /* label + text */
            YAMD_CHECK_INT(code_nth(line, 1)->syntax, YAMD_SYNTAX_TEXT);
        }
        yamd_box_free(box);
    }
}

/* TC-CODE-002: a user grammar loaded from the configuration format highlights
 * a custom language; `extends` inherits the base language's rules and can add
 * its own words; aliases are case-insensitive; a grammar file and a directory
 * of `*.lang` files register the same way; clearing removes only user
 * definitions. */
static void case_code_custom_syntax(void) {
    /* FR-CODE-002 */
    static const char k_grammar[] =
        "# a tiny demo language built on C's comments\n"
        "name: mylang\n"
        "alias: ml, my-lang\n"
        "extends: c\n"
        "keyword: shazam let fn\n"
        "literal: yes no\n"
        "line_comment: ;;\n";
    static const char k_source[] =
        "shazam let x = yes; // old\n"
        "fn add(a) { /* block */ return a + 1;; tail\n";
    const yamd_syntax_definition *def;
    const yamd_syntax_definition *by_alias;
    yamd_syntax_tokens tokens;
    size_t pos;
    char dir[512], path[600];
    FILE *f;
    int rescanned = 0;
    yamd_syntax_session *session;

    yamd_syntax_clear_user();
    def = yamd_syntax_define(k_grammar, strlen(k_grammar));
    YAMD_CHECK(def != NULL);
    if (!def) return;
    YAMD_CHECK_STR(yamd_syntax_name(def), "mylang");
    by_alias = yamd_syntax_lookup("MY-LANG", 7);
    YAMD_CHECK(by_alias == def);
    YAMD_CHECK(yamd_syntax_lookup("ml", 2) == def);
    YAMD_CHECK(yamd_syntax_lookup("MyLang", 6) == def);

    YAMD_CHECK(code_check_cover(def, k_source));
    YAMD_CHECK(code_kind_at(def, k_source, 0, &pos, NULL, NULL) != 0);
    {
        size_t start = 0, len = 0;
        yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;
        /* its own keyword and the inherited C keyword both colour */
        YAMD_CHECK(code_kind_at(def, k_source, 0, &start, &len, &kind));
        YAMD_CHECK_INT(start, 0);
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_KEYWORD);
        pos = (size_t)(strstr(k_source, "let") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_KEYWORD);
        pos = (size_t)(strstr(k_source, "return") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_KEYWORD);
        pos = (size_t)(strstr(k_source, "yes") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_LITERAL);
        pos = (size_t)(strstr(k_source, ";; tail") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_COMMENT);
        /* the inherited block comment still closes before `return` */
        pos = (size_t)(strstr(k_source, "/* block */") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_COMMENT);
        YAMD_CHECK_INT(start, pos);
        YAMD_CHECK_INT(len, strlen("/* block */"));
    }
    /* Extending C keeps C's `//` marker beside the grammar's own `;;`. */
    {
        size_t start = 0, len = 0;
        yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;
        pos = (size_t)(strstr(k_source, "// old") - k_source);
        YAMD_CHECK(code_kind_at(def, k_source, pos, &start, &len, &kind));
        YAMD_CHECK_INT(kind, YAMD_SYNTAX_COMMENT);
        YAMD_CHECK_INT(start, pos);
    }
    yamd_syntax_tokens_init(&tokens);
    YAMD_CHECK_INT(yamd_syntax_highlight(def, k_source, strlen(k_source), &tokens), 0);
    YAMD_CHECK(tokens.count > 0);
    yamd_syntax_tokens_free(&tokens);

    /* Grammar file and directory loading use the same definition path. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/mylang.lang", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (f) {
        fwrite(k_grammar, 1, strlen(k_grammar), f);
        fclose(f);
    }
    yamd_syntax_clear_user();
    YAMD_CHECK(yamd_syntax_lookup("mylang", 6) == NULL);
    YAMD_CHECK(yamd_syntax_load_file(path) != NULL);
    YAMD_CHECK(yamd_syntax_lookup("mylang", 6) != NULL);
    yamd_syntax_clear_user();
    YAMD_CHECK(yamd_syntax_load_dir(dir) >= 1);
    YAMD_CHECK(yamd_syntax_lookup("mylang", 6) != NULL);
    yamd_test_temp_cleanup(dir);
    yamd_syntax_clear_user();
    YAMD_CHECK(yamd_syntax_lookup("mylang", 6) == NULL);
    /* Built-ins survive clearing. */
    YAMD_CHECK(code_lang("c") != NULL);

    /* A malformed definition is refused and leaves no lookup behind. */
    {
        static const char k_bad[] = "alias: nameless\nkeyword: x\n";
        YAMD_CHECK(yamd_syntax_define(k_bad, strlen(k_bad)) == NULL);
        YAMD_CHECK(yamd_syntax_lookup("nameless", 8) == NULL);
    }

    /* The incremental session uses the same engine on the custom grammar. */
    def = yamd_syntax_define(k_grammar, strlen(k_grammar));
    YAMD_CHECK(def != NULL);
    session = def ? yamd_syntax_session_new(def) : NULL;
    YAMD_CHECK(session != NULL);
    if (session) {
        YAMD_CHECK_INT(yamd_syntax_session_set_text(session, k_source, strlen(k_source)), 0);
        YAMD_CHECK_INT(yamd_syntax_session_update(session, k_source, strlen(k_source), 0,
                                                  &rescanned), 0);
        YAMD_CHECK_INT(rescanned, 1);
        yamd_syntax_session_free(session);
    }
    yamd_syntax_clear_user();
}

/* TC-CODE-003: every language and alias Typora lists resolves, case-insensitively
 * and with surrounding info-string words ignored; the built-in registry exposes
 * at least that list; unknown names return NULL. */
static const char *const k_typora_languages[] = {
    "asp", "aspx", "c", "cpp", "c++", "csharp", "c#", "cs", "css", "coffeescript", "coffee",
    "diff", "patch", "dockerfile", "docker", "elixir", "erlang", "fortran", "go", "golang",
    "groovy", "haskell", "hs", "html", "htm", "http", "ini", "java", "javascript", "js", "jsx",
    "json", "julia", "kotlin", "kt", "latex", "tex", "less", "lisp", "lua", "makefile", "make",
    "markdown", "md", "gfm", "matlab", "nginx", "objective-c", "objc", "ocaml", "pascal", "perl",
    "php", "powershell", "ps1", "properties", "python", "py", "r", "ruby", "rb", "rust", "rs",
    "sass", "scss", "scala", "shell", "sh", "bash", "zsh", "sql", "mysql", "postgresql", "swift",
    "toml", "text", "txt", "plaintext", "typescript", "ts", "tsx", "vb", "vbnet", "verilog",
    "vhdl", "xml", "yaml", "yml", "zig", "dart", "solidity", "protobuf", "proto", "graphql",
    "gql", "nginxconf", "gradle", "clojure", "scheme", "fsharp", "cobol", "prolog", "tcl",
    "awk", "sed", "vim", "viml", "stylus", "pug", "jade", "handlebars", "hbs", "ejs", "vue",
    "svelte", "matlab", "octave", "assembly", "asm", "nasm", "cuda", "glsl", "hlsl", "wgsl",
    "sol", "cr", "crystal", "nim", "d", "ada", "delphi", "vbs", "vbscript", "jl", "elixir", "ex",
    "cljs", "edn", "mli", "fsx", "cbl", "f90", "f95", "pp", "pas", "gawk", "mawk", "nginxconf",
    "dockerfile", "mk", "cmake", "udiff", "restructuredtext", "rst", "asciidoc", "adoc", "org",
    "csv", "tsv", "mermaid", "flow", "plantuml", "puml", "dot", "graphviz", "gql", "proto",
    "systemverilog", "sv", "vhdl", "vhd", "pl", "pm"};

static void case_code_language_list(void) {
    /* FR-CODE-001 */
    size_t i, n = sizeof k_typora_languages / sizeof k_typora_languages[0];
    int count = yamd_syntax_alias_count();
    char buf[128];
    int listed = 0;

    for (i = 0; i < n; i++) {
        const char *name = k_typora_languages[i];
        const yamd_syntax_definition *def = yamd_syntax_lookup(name, strlen(name));
        char upper[64];
        size_t k, len = strlen(name);
        YAMD_CHECK(def != NULL);
        if (!def) continue;
        /* The same name in upper case resolves to the same definition. */
        if (len < sizeof upper) {
            for (k = 0; k <= len; k++) {
                char c = name[k];
                upper[k] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
            }
            YAMD_CHECK(yamd_syntax_lookup(upper, len) == def);
        }
    }

    /* The registry's own name list: at least the ~125 Typora entries, every
     * name resolves, and both listings cover the same languages. */
    YAMD_CHECK(count >= 125);
    for (i = 0; i < (size_t)count; i++) {
        const yamd_syntax_definition *def;
        YAMD_CHECK_INT(yamd_syntax_alias((int)i, buf, sizeof buf), 1);
        def = yamd_syntax_lookup(buf, strlen(buf));
        YAMD_CHECK(def != NULL);
        if (def) listed++;
    }
    YAMD_CHECK_INT(listed, count);
    for (i = 0; i < (size_t)yamd_syntax_language_count(); i++) {
        const yamd_syntax_definition *def = yamd_syntax_language((int)i);
        YAMD_CHECK(def != NULL);
        if (def) YAMD_CHECK(yamd_syntax_lookup(yamd_syntax_name(def),
                                               strlen(yamd_syntax_name(def))) != NULL);
    }

    /* Info-string forms: first word only, leading lang- prefix stripped,
     * unknown and empty names refused. */
    YAMD_CHECK(yamd_syntax_lookup("python title=demo", 18) == code_lang("py"));
    YAMD_CHECK(yamd_syntax_lookup("  Python  ", 10) == code_lang("python"));
    YAMD_CHECK(yamd_syntax_lookup("lang-js", 7) == code_lang("javascript"));
    YAMD_CHECK(yamd_syntax_lookup("not-a-language", 14) == NULL);
    YAMD_CHECK(yamd_syntax_lookup("", 0) == NULL);
    YAMD_CHECK(yamd_syntax_lookup(NULL, 3) == NULL);

    /* Every one of the thirty core languages has its canonical name and is not
     * the plain-text language. */
    for (i = 0; i < sizeof k_samples / sizeof k_samples[0]; i++) {
        const yamd_syntax_definition *def = code_lang(k_samples[i].lang);
        YAMD_CHECK(def != NULL);
        if (def) YAMD_CHECK_INT(yamd_syntax_is_plain(def), 0);
    }
    YAMD_CHECK_INT(yamd_syntax_is_plain(code_lang("text")), 1);
}

/* Writes the lines of a C document: 200 simple statements, unless `comment`
 * is set, in which case lines 8..12 hold one block comment. */
static void code_make_200(char *buf, size_t cap, int comment) {
    size_t n = 0;
    int i;
    for (i = 0; i < 200; i++) {
        if (comment) {
            if (i == 8) n += (size_t)snprintf(buf + n, cap - n, "/* open\n");
            else if (i == 12) n += (size_t)snprintf(buf + n, cap - n, "close */\n");
            else if (i > 8 && i < 12) n += (size_t)snprintf(buf + n, cap - n, "inside %d\n", i);
            else n += (size_t)snprintf(buf + n, cap - n, "int v%d = %d;\n", i, i);
        } else {
            n += (size_t)snprintf(buf + n, cap - n, "int v%d = %d;\n", i, i);
        }
    }
}

/* Replaces line `line` (0-based) in `text` with `replacement` and returns a
 * fresh malloc'd copy; `*offset` receives the byte offset where the edit
 * started. */
static char *code_replace_line(const char *text, int line, const char *replacement,
                               size_t *offset) {
    size_t len = strlen(text), pos = 0, ls = 0, le = 0, le_end = 0;
    int i = 0;
    char *out;
    while (pos < len) {
        ls = pos;
        while (pos < len && text[pos] != '\n' && text[pos] != '\r') pos++;
        le = pos;
        if (pos < len) {
            if (text[pos] == '\r') {
                pos++;
                if (pos < len && text[pos] == '\n') pos++;
            } else {
                pos++;
            }
        }
        le_end = pos;
        if (i == line) break;
        i++;
    }
    if (le_end == 0) le_end = le;
    if (offset) *offset = ls;
    out = (char *)malloc(len - (le_end - ls) + strlen(replacement) + 1);
    if (!out) return NULL;
    memcpy(out, text, ls);
    memcpy(out + ls, replacement, strlen(replacement));
    strcpy(out + ls + strlen(replacement), text + le_end);
    return out;
}

/* The token stream of one line from a session, compacted to "kind:start:len"
 * triples in a caller buffer, for comparing unchanged lines exactly. */
static int code_line_digest(yamd_syntax_session *s, int line, char *out, size_t cap) {
    int count = 0, i;
    const yamd_syntax_span *sp = yamd_syntax_session_spans(s, line, &count);
    size_t n = 0;
    for (i = 0; i < count; i++) {
        int w = snprintf(out + n, cap - n, "%d:%zu:%zu;", (int)sp[i].kind, sp[i].start, sp[i].len);
        if (w < 0 || (size_t)w >= cap - n) return -1;
        n += (size_t)w;
    }
    return (int)n;
}

static int code_sessions_equal(yamd_syntax_session *a, yamd_syntax_session *b) {
    int lines = yamd_syntax_session_line_count(a);
    int i;
    if (lines != yamd_syntax_session_line_count(b)) return 0;
    for (i = 0; i < lines; i++) {
        int ca = 0, cb = 0;
        const yamd_syntax_span *sa = yamd_syntax_session_spans(a, i, &ca);
        const yamd_syntax_span *sb = yamd_syntax_session_spans(b, i, &cb);
        if (ca != cb) return 0;
        {
            int k;
            for (k = 0; k < ca; k++)
                if (sa[k].start != sb[k].start || sa[k].len != sb[k].len ||
                    sa[k].kind != sb[k].kind)
                    return 0;
        }
    }
    return 1;
}

/* TC-CODE-004: editing line 100 of a 200-line block re-scans one line, not the
 * rest; opening a block comment re-scans only until the comment closes; the
 * incremental result is token-for-token equal to a fresh full scan after every
 * edit, and lines before the edit keep their cached spans. */
static void case_code_incremental(void) {
    /* FR-CODE-009 */
    const yamd_syntax_definition *def = code_lang("c");
    yamd_syntax_session *inc, *fresh;
    char base[8192], *edited, *edited2 = NULL;
    size_t offset = 0;
    int rescanned = -1, lines;
    char before_0[2048], behind[2048], after_behind[2048];

    YAMD_CHECK(def != NULL);
    if (!def) return;
    code_make_200(base, sizeof base, 0);
    inc = yamd_syntax_session_new(def);
    fresh = yamd_syntax_session_new(def);
    YAMD_CHECK(inc != NULL && fresh != NULL);
    if (!inc || !fresh) {
        yamd_syntax_session_free(inc);
        yamd_syntax_session_free(fresh);
        return;
    }
    YAMD_CHECK_INT(yamd_syntax_session_set_text(inc, base, strlen(base)), 0);
    YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, base, strlen(base)), 0);
    lines = yamd_syntax_session_line_count(inc);
    YAMD_CHECK_INT(lines, 200);
    YAMD_CHECK_INT(yamd_syntax_session_last_scanned(inc), 200);
    YAMD_CHECK(code_line_digest(inc, 0, before_0, sizeof before_0) > 0);
    YAMD_CHECK(code_line_digest(inc, 100, behind, sizeof behind) > 0);

    /* Edit line 99 (the 100th line): only that line is re-scanned. */
    edited = code_replace_line(base, 99, "return 99;\n", &offset);
    YAMD_CHECK(edited != NULL);
    if (!edited) return;
    YAMD_CHECK_INT(yamd_syntax_session_update(inc, edited, strlen(edited), 99, &rescanned), 0);
    YAMD_CHECK_INT(rescanned, 1);
    YAMD_CHECK_INT(yamd_syntax_session_last_scanned(inc), 1);
    YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, edited, strlen(edited)), 0);
    YAMD_CHECK(code_sessions_equal(inc, fresh));
    /* line 99 now starts with `return` (keyword) and holds 99 as a number */
    {
        int count = 0, k;
        const yamd_syntax_span *sp = yamd_syntax_session_spans(inc, 99, &count);
        const char *line_text = edited + offset;
        int saw_return = 0, saw_num = 0;
        for (k = 0; k < count; k++) {
            if (sp[k].kind == YAMD_SYNTAX_KEYWORD && sp[k].len == 6 &&
                strncmp(line_text + sp[k].start, "return", 6) == 0)
                saw_return = 1;
            if (sp[k].kind == YAMD_SYNTAX_NUMBER && sp[k].len == 2 &&
                strncmp(line_text + sp[k].start, "99", 2) == 0)
                saw_num = 1;
        }
        YAMD_CHECK(saw_return);
        YAMD_CHECK(saw_num);
    }
    /* Earlier lines and lines after the edit kept their cached token stream. */
    YAMD_CHECK(code_line_digest(inc, 0, after_behind, sizeof after_behind) > 0);
    YAMD_CHECK_STR(after_behind, before_0);
    YAMD_CHECK(code_line_digest(inc, 100, after_behind, sizeof after_behind) > 0);
    YAMD_CHECK_STR(after_behind, behind);
    free(edited);
    edited = NULL;

    /* A line edit inside a block comment: state at line end is unchanged, so
     * only that line is scanned. */
    code_make_200(base, sizeof base, 1);
    YAMD_CHECK_INT(yamd_syntax_session_set_text(inc, base, strlen(base)), 0);
    YAMD_CHECK_INT(yamd_syntax_session_line_count(inc), 200);
    edited = code_replace_line(base, 10, "inside changed\n", &offset);
    YAMD_CHECK(edited != NULL);
    if (edited) {
        YAMD_CHECK_INT(yamd_syntax_session_update(inc, edited, strlen(edited), 10, &rescanned), 0);
        YAMD_CHECK_INT(rescanned, 1);
        YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, edited, strlen(edited)), 0);
        YAMD_CHECK(code_sessions_equal(inc, fresh));
        /* still one comment token over the edited line */
        {
            int count = 0;
            const yamd_syntax_span *sp = yamd_syntax_session_spans(inc, 10, &count);
            YAMD_CHECK_INT(count, 1);
            if (count == 1) YAMD_CHECK_INT(sp[0].kind, YAMD_SYNTAX_COMMENT);
        }
        free(edited);
    }
    edited = NULL;

    /* Removing the opener on line 8: scanning starts there and stops at line
     * 12, where the closing "* /" ends in the same state the old comment block left
     * the following lines in; lines 13..199 are not scanned. */
    YAMD_CHECK_INT(yamd_syntax_session_set_text(inc, base, strlen(base)), 0);
    edited2 = code_replace_line(base, 8, "int opener = 8;\n", &offset);
    YAMD_CHECK(edited2 != NULL);
    if (edited2) {
        YAMD_CHECK_INT(yamd_syntax_session_update(inc, edited2, strlen(edited2), 8,
                                                  &rescanned), 0);
        YAMD_CHECK_INT(rescanned, 5); /* lines 8,9,10,11,12 */
        YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, edited2, strlen(edited2)), 0);
        YAMD_CHECK(code_sessions_equal(inc, fresh));
        /* line 9 `inside 9` is no longer a comment; line 13 after the old
         * comment is still an ordinary statement. */
        {
            int count = 0, k, has_comment = 0;
            const yamd_syntax_span *sp = yamd_syntax_session_spans(inc, 9, &count);
            for (k = 0; k < count; k++)
                if (sp[k].kind == YAMD_SYNTAX_COMMENT) has_comment = 1;
            YAMD_CHECK_INT(has_comment, 0);
        }
    }

    /* Inserting a line shifts the line numbers, so the session cannot stop on
     * a matching state before the end: it re-scans from the insertion point
     * through the last line, and the result still equals a fresh scan. */
    YAMD_CHECK_INT(yamd_syntax_session_set_text(inc, base, strlen(base)), 0);
    {
        size_t pos = (size_t)(strstr(base, "int v50") - base);
        size_t len = strlen(base);
        char *grown = (char *)malloc(len + 3);
        YAMD_CHECK(grown != NULL);
        if (grown) {
            memcpy(grown, base, pos);
            memcpy(grown + pos, "x\n", 2);
            memcpy(grown + pos + 2, base + pos, len - pos + 1);
            YAMD_CHECK_INT(yamd_syntax_session_update(inc, grown, len + 2, 50, &rescanned), 0);
            YAMD_CHECK_INT(rescanned, 151); /* 201 - 50 */
            YAMD_CHECK_INT(yamd_syntax_session_line_count(inc), 201);
            YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, grown, len + 2), 0);
            YAMD_CHECK(code_sessions_equal(inc, fresh));
            /* line 50 is the inserted line; line 51 is the old line 50. */
            {
                int count = 0, k, saw_x = 0, saw_int = 0;
                const yamd_syntax_span *sp = yamd_syntax_session_spans(inc, 50, &count);
                for (k = 0; k < count; k++)
                    if (sp[k].kind == YAMD_SYNTAX_TEXT && sp[k].len == 1) saw_x++;
                YAMD_CHECK(saw_x >= 1);
                sp = yamd_syntax_session_spans(inc, 51, &count);
                for (k = 0; k < count; k++)
                    if (sp[k].kind == YAMD_SYNTAX_KEYWORD && sp[k].len == 3) saw_int++;
                YAMD_CHECK(saw_int == 1);
            }
            free(grown);
        }
    }

    /* A plain `int v` edit on the very first line re-scans just that line. */
    YAMD_CHECK_INT(yamd_syntax_session_set_text(inc, base, strlen(base)), 0);
    edited = code_replace_line(base, 0, "long v0 = 0;\n", &offset);
    YAMD_CHECK(edited != NULL);
    if (edited) {
        YAMD_CHECK_INT(yamd_syntax_session_update(inc, edited, strlen(edited), 0, &rescanned), 0);
        YAMD_CHECK_INT(rescanned, 1);
        free(edited);
    }
    free(edited2);

    /* Chunked scanning: begin splits the lines without scanning any, scan_some
     * advances a bounded number of lines and complete only becomes true when
     * the last line is done. The resulting tokens equal set_text's. */
    {
        yamd_syntax_session *chunk = yamd_syntax_session_new(def);
        char *edit3 = NULL, *edit4 = NULL;
        int scanned_count = -1;
        YAMD_CHECK(chunk != NULL);
        if (chunk) {
            YAMD_CHECK_INT(yamd_syntax_session_begin(chunk, base, strlen(base)), 0);
            YAMD_CHECK_INT(yamd_syntax_session_complete(chunk), 0);
            YAMD_CHECK_INT(yamd_syntax_session_scan_some(chunk, 50, &scanned_count), 0);
            YAMD_CHECK_INT(scanned_count, 50);
            YAMD_CHECK_INT(yamd_syntax_session_complete(chunk), 0);
            YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, base, strlen(base)), 0);
            while (!yamd_syntax_session_complete(chunk)) {
                YAMD_CHECK_INT(yamd_syntax_session_scan_some(chunk, 100, &scanned_count), 0);
                YAMD_CHECK(scanned_count > 0 && scanned_count <= 100);
            }
            YAMD_CHECK_INT(yamd_syntax_session_line_count(chunk), 200);
            YAMD_CHECK(code_sessions_equal(chunk, fresh));

            /* Editing line 99 after 120 lines were scanned: lines 99..199 are
             * re-scanned (the unscanned tail has no old tokens to trust), and
             * the result equals a fresh full scan. */
            YAMD_CHECK_INT(yamd_syntax_session_begin(chunk, base, strlen(base)), 0);
            YAMD_CHECK_INT(yamd_syntax_session_scan_some(chunk, 120, &scanned_count), 0);
            YAMD_CHECK_INT(scanned_count, 120);
            edit3 = code_replace_line(base, 99, "return 99;\n", &offset);
            YAMD_CHECK(edit3 != NULL);
            if (edit3) {
                YAMD_CHECK_INT(yamd_syntax_session_update(chunk, edit3, strlen(edit3), 99,
                                                          &rescanned), 0);
                YAMD_CHECK_INT(rescanned, 101);
                YAMD_CHECK_INT(yamd_syntax_session_complete(chunk), 1);
                YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, edit3, strlen(edit3)), 0);
                YAMD_CHECK(code_sessions_equal(chunk, fresh));
                free(edit3);
            }

            /* Editing line 150 when only 120 lines were scanned starts at the
             * unscanned line 120, not at 150 (lines 120..149 were never done). */
            YAMD_CHECK_INT(yamd_syntax_session_begin(chunk, base, strlen(base)), 0);
            YAMD_CHECK_INT(yamd_syntax_session_scan_some(chunk, 120, &scanned_count), 0);
            edit4 = code_replace_line(base, 150, "return 150;\n", &offset);
            YAMD_CHECK(edit4 != NULL);
            if (edit4) {
                YAMD_CHECK_INT(yamd_syntax_session_update(chunk, edit4, strlen(edit4), 150,
                                                          &rescanned), 0);
                YAMD_CHECK_INT(rescanned, 80);
                YAMD_CHECK_INT(yamd_syntax_session_set_text(fresh, edit4, strlen(edit4)), 0);
                YAMD_CHECK(code_sessions_equal(chunk, fresh));
                free(edit4);
            }
            yamd_syntax_session_free(chunk);
        }
    }

    /* Task queue cancellation: a queued job is removed before it runs; a
     * running job is waited for after its own cancel flag is set. */
    {
        yamd_task_queue *q = yamd_task_queue_new();
        code_cancel_job j1, j2, j3;
        void *user = NULL;
        YAMD_CHECK(q != NULL);
        if (q) {
            memset(&j1, 0, sizeof j1);
            memset(&j2, 0, sizeof j2);
            memset(&j3, 0, sizeof j3);
            YAMD_CHECK_INT(yamd_task_queue_submit(q, code_task_wait_run, &j1), 1);
            code_spin_wait(&j1.started);
            YAMD_CHECK_INT(yamd_task_queue_submit(q, code_task_wait_run, &j2), 1);
            YAMD_CHECK_INT(yamd_task_queue_cancel(q, &j2), 1);
            j2.release = 1;
            j1.release = 1;
            YAMD_CHECK_INT(yamd_task_queue_wait_idle(q), 1);
            YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 1);
            YAMD_CHECK(user == &j1);
            YAMD_CHECK_INT(j1.ran, 1);
            YAMD_CHECK_INT(j2.ran, 0);
            YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 0);

            YAMD_CHECK_INT(yamd_task_queue_submit(q, code_task_cancel_run, &j3), 1);
            code_spin_wait(&j3.started);
            j3.cancel = 1;
            YAMD_CHECK_INT(yamd_task_queue_cancel(q, &j3), 0);
            YAMD_CHECK_INT(j3.ran, 1);
            YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 1);
            YAMD_CHECK(user == &j3);
            YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 0);
            yamd_task_queue_free(q);
        }
    }

    yamd_syntax_session_free(inc);
    yamd_syntax_session_free(fresh);

    /* The reading view uses the same session incrementally: an edit on line 100
     * of the rendered block updates the cached session from that line only and
     * re-lays the block with the new tokens, without spawning a fresh job. */
    {
        yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
        yamd_app app;
        char *markdown;
        size_t markdown_len, code_len = strlen(base), pos;
        const char *needle = "int v99 = 99;";
        const yamd_box *block, *line;

        YAMD_CHECK(ui != NULL);
        if (!ui) return;
        markdown = (char *)malloc(code_len + 16);
        YAMD_CHECK(markdown != NULL);
        if (!markdown) {
            yamd_ui_destroy(ui);
            return;
        }
        markdown_len = (size_t)snprintf(markdown, code_len + 16, "```c\n%s```\n", base);
        yamd_app_init(&app);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, markdown, markdown_len), 1);
        code_frame(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
        yamd_doc_view_syntax_wait(&app.shell.view);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        code_frame(&app, ui);
        block = code_view_block(&app.shell.view);
        YAMD_CHECK(block != NULL);
        line = code_nth(block, 99);
        YAMD_CHECK(line != NULL && code_line_has_kind(line, "int", YAMD_SYNTAX_KEYWORD));
        YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 0);
        YAMD_CHECK_INT(yamd_doc_view_syntax_rescanned(&app.shell.view), -1);
        /* Replace `int v99 = 99;` on line 99 with `return 99;`. */
        pos = (size_t)(strstr(markdown, needle) - markdown);
        YAMD_CHECK(pos < markdown_len);
        YAMD_CHECK_INT(yamd_doc_replace(&app.doc, pos, pos + strlen(needle), "return 99;", 9), 1);
        code_frame(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 1);
        YAMD_CHECK_INT(yamd_doc_view_syntax_rescanned(&app.shell.view), 1);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        block = code_view_block(&app.shell.view);
        line = code_nth(block, 99);
        YAMD_CHECK(line != NULL && code_line_has_kind(line, "return", YAMD_SYNTAX_KEYWORD));
        YAMD_CHECK(line != NULL && code_line_has_kind(line, "99", YAMD_SYNTAX_NUMBER));
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        free(markdown);
    }
}

/* Builds the 5000-line C code block (`int vN = N;`, comment lines every 100). */
static char *code_make_5000(size_t *out_len) {
    const int n = 5000;
    size_t cap = (size_t)n * 32 + 64;
    char *buf = (char *)malloc(cap);
    size_t len = 0;
    int i;
    if (!buf) return NULL;
    for (i = 0; i < n; i++) {
        if (i % 500 == 0) len += (size_t)snprintf(buf + len, cap - len, "// line %d\n", i);
        else len += (size_t)snprintf(buf + len, cap - len, "int v%d = %d;\n", i, i);
    }
    *out_len = len;
    return buf;
}

/* TC-CODE-005: a 5000-line code block can be laid out plain before any colour
 * is applied (the text a reader sees immediately), the highlight of all 5000
 * lines produces the right tokens within 50 ms, and switching highlighting on
 * keeps every line's geometry identical while adding the coloured runs. */
static void case_code_highlight_performance(void) {
    const yamd_syntax_definition *def = code_lang("c");
    size_t code_len = 0, markdown_len, i;
    char *code = code_make_5000(&code_len);
    char *markdown;
    double ms = -1.0;
    yamd_syntax_tokens tokens;
    yamd_box *plain = NULL, *colored = NULL;
    const yamd_box *pblock, *cblock;
    int rc;

    YAMD_CHECK(def != NULL);
    YAMD_CHECK(code != NULL);
    if (!def || !code) {
        free(code);
        return;
    }
    markdown = (char *)malloc(code_len + 32);
    YAMD_CHECK(markdown != NULL);
    if (!markdown) {
        free(code);
        return;
    }
    markdown_len = (size_t)snprintf(markdown, code_len + 32, "```c\n%s```\n", code);
    YAMD_CHECK(markdown_len > code_len);

    /* Plain first: 5000 lines of text with no syntax runs, no highlight wait. */
    plain = code_layout(markdown, 0);
    YAMD_CHECK(plain != NULL);
    pblock = code_nth(plain, 0);
    YAMD_CHECK(pblock != NULL);
    if (pblock) {
        YAMD_CHECK(pblock->role == YAMD_BOX_ROLE_CODE);
        YAMD_CHECK_INT((long long)code_count_type(pblock, YAMD_BOX_LINE), 5000);
        {
            const yamd_box *first = pblock->first_child;
            const yamd_box *last = first;
            while (last && last->next) last = last->next;
            YAMD_CHECK(first != NULL && last != NULL);
            if (first) {
                const yamd_box *text = code_nth(first, 1);
                YAMD_CHECK(text != NULL && text->syntax == YAMD_SYNTAX_TEXT);
                YAMD_CHECK(text != NULL && strcmp(text->text, "// line 0") == 0);
            }
            if (last) {
                const yamd_box *text = code_nth(last, 1);
                YAMD_CHECK(text != NULL && text->syntax == YAMD_SYNTAX_TEXT);
                YAMD_CHECK(text != NULL && strcmp(text->text, "int v4999 = 4999;") == 0);
            }
        }
    }

    /* The full highlight of the 5000-line text. */
    yamd_syntax_tokens_init(&tokens);
    ms = yamd_clock_system();
    rc = yamd_syntax_highlight(def, code, code_len, &tokens);
    ms = (yamd_clock_system() - ms) * 1000.0;
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK(tokens.count > 15000);
    /* token stream covers the text and starts with a comment, includes keywords
     * and numbers. */
    {
        int saw_kw = 0, saw_num = 0, saw_comment = 0;
        size_t at = 0;
        for (i = 0; i < (size_t)tokens.count; i++) {
            if (tokens.items[i].start != at) break;
            at += tokens.items[i].len;
            if (tokens.items[i].kind == YAMD_SYNTAX_KEYWORD) saw_kw++;
            if (tokens.items[i].kind == YAMD_SYNTAX_NUMBER) saw_num++;
            if (tokens.items[i].kind == YAMD_SYNTAX_COMMENT) saw_comment++;
        }
        YAMD_CHECK_INT(at, code_len);
        YAMD_CHECK(saw_kw > 4000);
        YAMD_CHECK(saw_num > 4000);
        YAMD_CHECK(saw_comment > 5);
    }
    yamd_test_note("5000-line C highlight: %.2f ms, %d spans (budget 50 ms)", ms, tokens.count);
#if defined(__SANITIZE_ADDRESS__)
    yamd_test_note("sanitizer build: the highlight time above is measured, not judged");
#else
    {
        const char *timing = getenv("YAMD_TEST_TIMING");
        int judge = !(timing && strcmp(timing, "0") == 0);
        if (judge) {
            YAMD_CHECK(ms <= 50.0);
        } else {
            yamd_test_note("shared-runner timing: the highlight time above is measured, not judged");
        }
    }
#endif
    yamd_syntax_tokens_free(&tokens);

    /* Highlighted layout: same lines and widths as the plain one, now split
     * into coloured runs (the first line is a comment, the second a keyword). */
    colored = code_layout(markdown, 1);
    YAMD_CHECK(colored != NULL);
    cblock = code_nth(colored, 0);
    YAMD_CHECK(cblock != NULL);
    if (pblock && cblock) {
        const yamd_box *pl = pblock->first_child, *cl = cblock->first_child;
        YAMD_CHECK_NEAR(cblock->w, pblock->w, 0.001);
        YAMD_CHECK_NEAR(cblock->h, pblock->h, 0.001);
        YAMD_CHECK_INT((long long)code_count_type(cblock, YAMD_BOX_LINE), 5000);
        /* Compare the geometry of every line and the first/last line's runs. */
        while (pl && cl) {
            if (pl->w != cl->w || pl->h != cl->h) {
                YAMD_CHECK(0);
                break;
            }
            pl = pl->next;
            cl = cl->next;
        }
        {
            const yamd_box *first = pblock->first_child;
            const yamd_box *second = first ? first->next : NULL;
            const yamd_box *first_color = cblock->first_child;
            const yamd_box *second_color = first_color ? first_color->next : NULL;
            const yamd_box *r;
            int saw_comment = 0, saw_kw = 0;
            if (first && first_color) YAMD_CHECK_NEAR(first_color->w, first->w, 0.001);
            for (r = first_color ? first_color->first_child : NULL; r; r = r->next)
                if (r->syntax == YAMD_SYNTAX_COMMENT) saw_comment = 1;
            for (r = second_color ? second_color->first_child : NULL; r; r = r->next)
                if (r->syntax == YAMD_SYNTAX_KEYWORD) saw_kw = 1;
            YAMD_CHECK(saw_comment);
            YAMD_CHECK(saw_kw);
            (void)second;
        }
    }
    yamd_box_free(plain);
    yamd_box_free(colored);

    /* In the real view a 5000-line block first appears as plain text while a
     * background job computes the session, then re-lays coloured once adopted;
     * the block's geometry is identical before and after, and the job stays
     * inside the 50 ms budget. */
    {
        yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
        yamd_app app;
        const yamd_box *pblock_view, *line0, *line1;
        double plain_w = 0.0, plain_h = 0.0, line0_w = 0.0, line_last_w = 0.0;
        double job_ms;

        YAMD_CHECK(ui != NULL);
        if (ui) {
            yamd_app_init(&app);
            YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, markdown, markdown_len), 1);
            code_frame(&app, ui);
            YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
            pblock_view = code_view_block(&app.shell.view);
            YAMD_CHECK(pblock_view != NULL);
            YAMD_CHECK(pblock_view != NULL && !code_box_has_syntax(pblock_view));
            /* Even a forced re-layout while the job is still pending must keep
             * drawing plain (no synchronous scan slipped into the pending path). */
            if (app.shell.view.lazy) {
                yamd_lazy_invalidate_block(app.shell.view.lazy, 0);
                YAMD_CHECK_INT(yamd_lazy_update(app.shell.view.lazy), 0);
                pblock_view = code_view_block(&app.shell.view);
                YAMD_CHECK(pblock_view != NULL && !code_box_has_syntax(pblock_view));
                YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
            }
            if (pblock_view) {
                const yamd_box *last = pblock_view->first_child;
                while (last && last->next) last = last->next;
                plain_w = pblock_view->w;
                plain_h = pblock_view->h;
                line0 = pblock_view->first_child;
                if (line0) line0_w = line0->w;
                if (last) line_last_w = last->w;
                YAMD_CHECK_INT((long long)code_count_type(pblock_view, YAMD_BOX_LINE), 5000);
            }
            yamd_doc_view_syntax_wait(&app.shell.view);
            YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
            YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
            YAMD_CHECK(yamd_doc_view_syntax_chunks(&app.shell.view) >= 2);
            job_ms = yamd_doc_view_syntax_last_ms(&app.shell.view);
            YAMD_CHECK(job_ms > 0.0);
#if defined(__SANITIZE_ADDRESS__)
            (void)job_ms;
#else
            {
                const char *timing = getenv("YAMD_TEST_TIMING");
                int judge = !(timing && strcmp(timing, "0") == 0);
                if (judge) YAMD_CHECK(job_ms <= 50.0);
            }
#endif
            code_frame(&app, ui);
            pblock_view = code_view_block(&app.shell.view);
            YAMD_CHECK(pblock_view != NULL && code_box_has_syntax(pblock_view));
            if (pblock_view) {
                const yamd_box *last = pblock_view->first_child;
                while (last && last->next) last = last->next;
                line0 = pblock_view->first_child;
                line1 = line0 ? line0->next : NULL;
                YAMD_CHECK_NEAR(pblock_view->w, plain_w, 0.001);
                YAMD_CHECK_NEAR(pblock_view->h, plain_h, 0.001);
                if (line0) {
                    YAMD_CHECK_NEAR(line0->w, line0_w, 0.001);
                    YAMD_CHECK(code_line_has_kind(line0, "// line 0", YAMD_SYNTAX_COMMENT));
                }
                if (last) YAMD_CHECK_NEAR(last->w, line_last_w, 0.001);
                YAMD_CHECK(line1 && code_line_has_kind(line1, "int", YAMD_SYNTAX_KEYWORD));
            }
            yamd_app_free(&app);
            yamd_ui_destroy(ui);
        }
    }
    free(markdown);
    free(code);
}


/* TC-CODE-006: a code block nested in a block quote is highlighted by the
 * same background cache as a top-level block, and an edit inside it is
 * updated incrementally by resolving its child path after the re-parse. */
static void case_code_nested_blocks(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char base[8192], *markdown;
    size_t base_len, markdown_len = 0, pos;
    const char *p, *needle = "int v99 = 99;";
    const yamd_box *code;
    const yamd_box *line;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    code_make_200(base, sizeof base, 0);
    base_len = strlen(base);
    markdown = (char *)malloc(base_len * 3 + 64);
    YAMD_CHECK(markdown != NULL);
    if (!markdown) {
        yamd_ui_destroy(ui);
        return;
    }
    memcpy(markdown + markdown_len, "> ```c\n", 7);
    markdown_len += 7;
    for (p = base; *p; ) {
        const char *eol = strchr(p, '\n');
        size_t n = eol ? (size_t)(eol - p + 1) : strlen(p);
        memcpy(markdown + markdown_len, "> ", 2);
        markdown_len += 2;
        memcpy(markdown + markdown_len, p, n);
        markdown_len += n;
        p = eol ? eol + 1 : p + n;
    }
    memcpy(markdown + markdown_len, "> ```\n", 6);
    markdown_len += 6;
    markdown[markdown_len] = '\0';

    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, markdown, markdown_len), 1);
    code_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
    YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
    yamd_doc_view_syntax_wait(&app.shell.view);
    YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
    code_frame(&app, ui);
    code = code_view_any_code(&app.shell.view);
    YAMD_CHECK(code != NULL);
    YAMD_CHECK(code != NULL && code_box_has_syntax(code));
    line = code_nth(code, 99);
    YAMD_CHECK(line != NULL && code_line_has_kind(line, "int", YAMD_SYNTAX_KEYWORD));
    YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 0);

    /* Replace line 99 inside the quote with `return 99;`: the nested block is
     * resolved by its path and its session is updated from that line only. */
    pos = (size_t)(strstr(markdown, needle) - markdown);
    YAMD_CHECK(pos < markdown_len);
    YAMD_CHECK_INT(yamd_doc_replace(&app.doc, pos, pos + strlen(needle), "return 99;", 9), 1);
    code_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 1);
    YAMD_CHECK_INT(yamd_doc_view_syntax_rescanned(&app.shell.view), 1);
    YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
    code = code_view_any_code(&app.shell.view);
    YAMD_CHECK(code != NULL);
    line = code_nth(code, 99);
    YAMD_CHECK(line != NULL && code_line_has_kind(line, "return", YAMD_SYNTAX_KEYWORD));
    YAMD_CHECK(line != NULL && code_line_has_kind(line, "99", YAMD_SYNTAX_NUMBER));
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(markdown);
}

/* TC-CODE-007: cache lifetime across edits and scrolling.
 * A block-count change before a cached code block shifts its top-level index
 * and keeps its ready session (it is not re-submitted or cleared); scrolling a
 * block more than a screen away evicts its session, and scrolling back
 * re-highlights it in the background. */
static void case_code_cache_remap_evict(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const yamd_box *code;
    int chunks_before, evict_before;
    char big[4096], *markdown;
    size_t big_len = 0, mlen = 0, pos;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Three long paragraphs then a fenced code block: splitting the first
     * paragraph adds a block in the changed region, shifting the code block's
     * index without touching its content. */
    {
        const char *doc =
            "AAAA aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa "
            "aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa "
            "aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa.\n\n"
            "BBBB bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb "
            "bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb "
            "bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb bbbb.\n\n"
            "CCCC cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc "
            "cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc "
            "cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc cccc.\n\n"
            "DDDD dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd "
            "dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd dddd.\n\n"
            "```c\nint q = 7;\n// mark\n```\n";
        size_t dlen = strlen(doc);
        YAMD_CHECK(dlen > 1024);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, dlen), 1);
        code_frame(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
        yamd_doc_view_syntax_wait(&app.shell.view);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        code_frame(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
        code = code_view_any_code(&app.shell.view);
        YAMD_CHECK(code != NULL && code_box_has_syntax(code));
        chunks_before = yamd_doc_view_syntax_chunks(&app.shell.view);
        /* Split the first paragraph in two: one extra top-level block before
         * the code block, inside the re-parsed region. */
        pos = (size_t)(strstr(doc, "AAAA aaaa") - doc) + 4;
        YAMD_CHECK_INT(yamd_doc_replace(&app.doc, pos, pos, "\n\nIntro", 7), 1);
        code_frame(&app, ui);
        /* The code block moved from index 3 to 4; its session is still ready
         * (no pending job, no re-scan chunks, still coloured). */
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
        YAMD_CHECK_INT(yamd_doc_view_syntax_chunks(&app.shell.view), chunks_before);
        YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 0);
        code = code_view_any_code(&app.shell.view);
        YAMD_CHECK(code != NULL && code_box_has_syntax(code));
    }

    /* Eviction: a short code block, 120 filler paragraphs, then another code
     * block. Scrolling to the bottom leaves the first block far outside the
     * kept range, so its session is evicted; scrolling back re-highlights it. */
    for (i = 0; i < 100; i++)
        big_len += (size_t)snprintf(big + big_len, sizeof big - big_len, "int a%d = %d;\n", i, i);
    markdown = (char *)malloc(big_len + 4096);
    YAMD_CHECK(markdown != NULL);
    if (markdown) {
        mlen = (size_t)snprintf(markdown, big_len + 4096, "```c\n%s```\n\n", big);
        for (i = 0; i < 120; i++)
            mlen += (size_t)snprintf(markdown + mlen, big_len + 4096 - mlen,
                                     "filler paragraph %d\n\n", i);
        mlen += (size_t)snprintf(markdown + mlen, big_len + 4096 - mlen,
                                 "```js\nconst x = 1;\n```\n");
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, markdown, mlen), 1);
        code_frame(&app, ui);
        yamd_doc_view_syntax_wait(&app.shell.view);
        code_frame(&app, ui);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
        code = code_view_any_code(&app.shell.view);
        YAMD_CHECK(code != NULL && code_box_has_syntax(code));
        evict_before = yamd_doc_view_syntax_evictions(&app.shell.view);
        chunks_before = yamd_doc_view_syntax_chunks(&app.shell.view);

        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view,
                                               yamd_doc_view_total_height(&app.shell.view)),
                       0);
        code_frame(&app, ui);
        yamd_doc_view_syntax_wait(&app.shell.view);
        code_frame(&app, ui);
        YAMD_CHECK(yamd_doc_view_syntax_evictions(&app.shell.view) > evict_before);
        YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);

        evict_before = yamd_doc_view_syntax_evictions(&app.shell.view);
        chunks_before = yamd_doc_view_syntax_chunks(&app.shell.view);
        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 0.0), 0);
        code_frame(&app, ui);
        yamd_doc_view_syntax_wait(&app.shell.view);
        code_frame(&app, ui);
        YAMD_CHECK(yamd_doc_view_syntax_evictions(&app.shell.view) > evict_before);
        YAMD_CHECK(yamd_doc_view_syntax_chunks(&app.shell.view) > chunks_before);
        YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
        YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
        code = code_view_any_code(&app.shell.view);
        YAMD_CHECK(code != NULL && code_box_has_syntax(code));
        free(markdown);
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-CODE-008: an edit on a block whose background highlight is still pending
 * does not drop the job and start over: the job is stopped, whatever session
 * it built is updated from the changed line and adopted on the same frame,
 * and the block is already coloured on the next paint. */
static void case_code_pending_edit(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char base[8192];
    char *markdown;
    size_t markdown_len, code_len, pos;
    const char *needle = "int v99 = 99;";
    const yamd_box *code, *line;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    code_make_200(base, sizeof base, 0);
    code_len = strlen(base);
    markdown = (char *)malloc(code_len + 16);
    YAMD_CHECK(markdown != NULL);
    if (!markdown) {
        yamd_ui_destroy(ui);
        return;
    }
    markdown_len = (size_t)snprintf(markdown, code_len + 16, "```c\n%s```\n", base);
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, markdown, markdown_len), 1);
    code_frame(&app, ui);
    /* The job was submitted during the layout and has not been polled yet: the
     * block is pending no matter how fast the worker is. */
    YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 1);
    YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
    pos = (size_t)(strstr(markdown, needle) - markdown);
    YAMD_CHECK(pos < markdown_len);
    YAMD_CHECK_INT(yamd_doc_replace(&app.doc, pos, pos + strlen(needle), "return 99;", 9), 1);
    code_frame(&app, ui);
    YAMD_CHECK_INT(yamd_doc_view_syntax_updates(&app.shell.view), 1);
    YAMD_CHECK_INT(yamd_doc_view_syntax_pending(&app.shell.view), 0);
    YAMD_CHECK_INT(yamd_doc_view_syntax_cached(&app.shell.view), 1);
    YAMD_CHECK(yamd_doc_view_syntax_rescanned(&app.shell.view) >= 1);
    YAMD_CHECK(yamd_doc_view_syntax_rescanned(&app.shell.view) <= 200);
    code = code_view_any_code(&app.shell.view);
    YAMD_CHECK(code != NULL && code_box_has_syntax(code));
    line = code_nth(code, 99);
    YAMD_CHECK(line != NULL && code_line_has_kind(line, "return", YAMD_SYNTAX_KEYWORD));
    YAMD_CHECK(line != NULL && code_line_has_kind(line, "99", YAMD_SYNTAX_NUMBER));
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    free(markdown);
}

static void code_frames(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) code_frame(app, ui);
}

static void code_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    code_frames(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    code_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    code_frames(app, ui, 2);
}

static void code_hover_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_input_mouse_move(yamd_ui_ctx(ui), x, y);
    code_frames(app, ui, 2);
}

static void code_tap_key(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    cui_input_key(ctx, key, false, mods);
    code_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
}

static cui_rect code_ctrl_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, "code-controls");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    return r;
}

/* TC-CODE-009: code block controls (FR-CODE-001/005, docs/03 §3.9.5). An
 * active code block shows the language field with its info string; typing a
 * new language rewrites the fence's info string in one undo step and clears
 * invalid input; moving the caret out collapses the field to a language label
 * on hover and clicking it puts the caret back; the Copy button puts the code
 * literal on the clipboard; read-only blocks keep the field disabled; the
 * controls appear only over the hovered/active block. */
static void case_code_block_controls(void) {
    /* FR-CODE-001, FR-CODE-005 */
    const char *md = "# Title\n\n```python\nprint(\"hi\")\n```\n\nTail\n";
    char tmp[512];
    yamd_app app;
    yamd_ui *ui;
    cui_rect in, copy, label;
    double cx = 0.0, cy = 0.0, ch = 0.0, scroll;
    float body_wx, body_wy;
    size_t body;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, md, strlen(md)), 1);
    body = (size_t)(strstr(md, "print") - md) + 2;
    app.doc.caret = app.doc.anchor = body;
    code_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.code_ui_visible, 1);
    YAMD_CHECK_INT(app.shell.code_ui_block, 1);
    YAMD_CHECK_INT(app.shell.code_ui_editing, 1);
    in = code_ctrl_rect(ui, "code-language-input");
    copy = code_ctrl_rect(ui, "Copy");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);
    YAMD_CHECK(copy.w > 0.0f && copy.h > 0.0f);
    YAMD_CHECK(app.shell.code_ui_editing == 1);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "python");

    /* Copy puts the literal (without fences) on the clipboard. */
    code_click_at(&app, ui, copy.x + copy.w * 0.5f, copy.y + copy.h * 0.5f);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "print(\"hi\")\n");
    YAMD_CHECK_STR(app.message, "Copied code");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), md);

    /* Edit the language in the field: Ctrl+A then type `rust`. */
    code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    YAMD_CHECK(cui_wants_keyboard(yamd_ui_ctx(ui)));
    YAMD_CHECK_STR(app.shell.code_ui_lang, "python");
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "python");
    cui_input_text(yamd_ui_ctx(ui), "rust");
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "rust");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```rust\nprint(\"hi\")\n```\n\nTail\n");
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(yamd_doc_undo(&app.doc) == 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), md);
    YAMD_CHECK(yamd_doc_redo(&app.doc) == 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```rust\nprint(\"hi\")\n```\n\nTail\n");

    /* Core helper: trimming, same-value no-op, invalid values and nested
     * blocks. */
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, "  rust  "), 0);
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, "bad\nlang"), 0);
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, "bad`lang"), 0);
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 0, "rust"), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```rust\nprint(\"hi\")\n```\n\nTail\n");
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, "  js  "), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```js\nprint(\"hi\")\n```\n\nTail\n");
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```\nprint(\"hi\")\n```\n\nTail\n");

    /* Restore the language, then move the caret out: hovering shows the
     * collapsed language label, not the input. */
    YAMD_CHECK_INT(yamd_edit_set_code_language(&app.doc, 1, "python"), 1);
    app.doc.caret = app.doc.anchor = 0;
    scroll = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, body, &cx, &cy, &ch), 0);
    body_wx = (float)((double)app.shell.canvas_x + cx);
    body_wy = (float)((double)app.shell.canvas_y + cy - scroll + ch * 0.5);
    code_hover_at(&app, ui, body_wx, body_wy);
    YAMD_CHECK_INT(app.shell.code_ui_visible, 1);
    YAMD_CHECK_INT(app.shell.code_ui_block, 1);
    YAMD_CHECK_INT(app.shell.code_ui_editing, 0);
    in = code_ctrl_rect(ui, "code-language-input");
    label = code_ctrl_rect(ui, "###code-language-label");
    YAMD_CHECK(label.w > 0.0f && label.h > 0.0f);

    /* Clicking the label puts the caret at the literal inside the block (not on
     * the opening fence above the card) and expands the field (with the field
     * focused so the next typed characters replace/append). */
    code_click_at(&app, ui, label.x + label.w * 0.5f, label.y + label.h * 0.5f);
    {
        size_t literal_start = (size_t)(strstr(md, "print") - md);
        double bx = 0.0, by = 0.0, bw = 0.0, bh = 0.0;
        YAMD_CHECK_INT((int)app.doc.caret, (int)literal_start);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 1, &bx, &by, &bw, &bh), 1);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cx > bx + YAMD_CODE_PAD_X && cx < bx + bw);
        YAMD_CHECK(cy > by + YAMD_CODE_HEADER_HEIGHT && cy < by + bh);
    }
    YAMD_CHECK_INT(app.shell.code_ui_editing, 1);
    in = code_ctrl_rect(ui, "code-language-input");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);
    YAMD_CHECK(cui_wants_keyboard(yamd_ui_ctx(ui)));
    /* Clicking normal text below while the language field is expanded must
     * still move the caret out of the card and collapse the field. */
    {
        const char *live = yamd_doc_text(&app.doc);
        size_t tail = (size_t)(strstr(live, "Tail") - live);
        double tx = 0.0, ty = 0.0, th = 0.0;
        double scroll2 = yamd_doc_view_scroll_y(&app.shell.view);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, tail, &tx, &ty, &th), 0);
        code_click_at(&app, ui, (float)((double)app.shell.canvas_x + tx + 4.0),
                      (float)((double)app.shell.canvas_y + ty - scroll2 + th * 0.5));
        YAMD_CHECK(app.doc.caret >= tail && app.doc.caret <= tail + 4);
        YAMD_CHECK_INT(app.shell.code_ui_editing, 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > app.shell.code_block_top + app.shell.code_block_height);
        /* The keyboard focus moved to the document too: typing edits the
         * paragraph rather than the folded-away language field. */
        {
            size_t at = app.doc.caret;
            const char *t;
            cui_input_text(yamd_ui_ctx(ui), "Q");
            code_frames(&app, ui, 2);
            t = yamd_doc_text(&app.doc);
            YAMD_CHECK(app.doc.len > 0 && t[at] == 'Q');
            YAMD_CHECK(strstr(t, "```python\nprint(\"hi\")\n```") != NULL);
            YAMD_CHECK(yamd_doc_undo(&app.doc) == 1);
            app.doc.caret = app.doc.anchor = body;
        }
        /* Put the caret back in the block so the rest of the case continues
         * from the active state it expects. */
        app.doc.caret = app.doc.anchor = body;
        code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    }

    /* Move the pointer and caret away: controls disappear. */
    app.doc.caret = app.doc.anchor = 0;
    code_hover_at(&app, ui, 4.0f, 4.0f);
    YAMD_CHECK_INT(app.shell.code_ui_visible, 0);
    YAMD_CHECK_INT(app.shell.code_ctrl_shown, 0);

    /* Read-only: the field stays visible while active but is disabled and
     * cannot change the document; Copy still works. */
    app.doc.readonly_user = 1;
    app.doc.caret = app.doc.anchor = body;
    code_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.code_ui_visible, 1);
    YAMD_CHECK_INT(app.shell.code_ui_readonly, 1);
    in = code_ctrl_rect(ui, "code-language-input");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);
    code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    YAMD_CHECK(!cui_wants_keyboard(yamd_ui_ctx(ui)));
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    cui_input_text(yamd_ui_ctx(ui), "c");
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Title\n\n```python\nprint(\"hi\")\n```\n\nTail\n");
    copy = code_ctrl_rect(ui, "Copy");
    yamd_ui_clipboard_set(ui, "");
    code_click_at(&app, ui, copy.x + copy.w * 0.5f, copy.y + copy.h * 0.5f);
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), "print(\"hi\")\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* Layouts a fenced code block with the given code presentation options. */
static yamd_box *code_layout_opts(const char *markdown, int highlight, int numbers, int wrap,
                                  double width) {
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *md;
    yamd_box *box;
    yamd_md_options_typora(&md_options);
    md = yamd_md_parse(markdown, strlen(markdown), &md_options);
    if (!md) return NULL;
    yamd_layout_options_init(&options);
    options.width = width;
    options.highlight_code = highlight;
    options.code_line_numbers = numbers;
    options.code_wrap = wrap;
    box = yamd_layout_document(md, &options);
    yamd_md_free(md);
    return box;
}

/* The gutter number run of a code row, or NULL when the row has none. */
static const yamd_box *code_row_label(const yamd_box *line) {
    const yamd_box *c = line ? line->first_child : NULL;
    if (c && c->type == YAMD_BOX_RUN && c->src_start == 0 && c->src_end == 0 && c->text &&
        c->text[0] >= '0' && c->text[0] <= '9')
        return c;
    return NULL;
}

/* The first source run of a code row (skipping the gutter label). */
static const yamd_box *code_row_source(const yamd_box *line) {
    const yamd_box *c = line ? line->first_child : NULL;
    if (c && c->type == YAMD_BOX_RUN && c->src_start == 0 && c->src_end == 0 && c->text &&
        c->text[0] >= '0' && c->text[0] <= '9')
        c = c->next;
    return c;
}

/* Concatenated source run text of one code row, skipping its label. */
static void code_row_text(const yamd_box *line, char *out, size_t cap) {
    const yamd_box *c = line ? line->first_child : NULL;
    size_t n = 0;
    if (c && c->type == YAMD_BOX_RUN && c->src_start == 0 && c->src_end == 0 && c->text &&
        c->text[0] >= '0' && c->text[0] <= '9')
        c = c->next;
    if (cap) out[0] = '\0';
    for (; c; c = c->next) {
        size_t len;
        if (c->type != YAMD_BOX_RUN || !c->text) continue;
        len = strlen(c->text);
        if (n + len + 1 > cap) break;
        memcpy(out + n, c->text, len);
        n += len;
        out[n] = '\0';
    }
}

/* TC-CODE-010: Ctrl+Shift+K inserts an empty fenced code block at the caret
 * (FR-CODE-001): a blank document or blank paragraph is replaced, other blocks
 * get blank-line separation, an existing fenced block refuses nesting, and the
 * info string is trimmed/validated. The Format menu command and Ctrl+Shift+K
 * use the configured default language, falling back to the last language used
 * in a block; a read-only document refuses the command. */
static void case_code_insert_default_language(void) {
    /* FR-CODE-007 */
    char dir[512], cfg[600];
    yamd_doc doc;
    yamd_settings st, loaded;
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);

    /* Core insertion: placement, separator lines, caret on the empty line,
     * language trimming and validation, refusal inside an existing fence. */
    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "```\n\n```\n");
    YAMD_CHECK_INT((int)doc.caret, 4);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "");
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, " python "), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "```python\n\n```\n");
    YAMD_CHECK_INT((int)doc.caret, 10);
    YAMD_CHECK_INT(yamd_doc_undo(&doc), 1);
    YAMD_CHECK(yamd_doc_set_text(&doc, "hello\n", 6));
    doc.caret = doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, "bad`lang"), 0);
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, "bad\nlang"), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello\n");
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello\n\n```\n\n```\n");
    YAMD_CHECK_INT((int)doc.caret, 11);
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, "rust"), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello\n\n```\n\n```\n");
    yamd_doc_free(&doc);

    /* A whitespace-only document is blank: the new block replaces it. */
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_doc_set_text(&doc, "  \n", 3));
    doc.caret = doc.anchor = 1;
    YAMD_CHECK_INT(yamd_edit_insert_code_block(&doc, ""), 1);
    YAMD_CHECK_STR(yamd_doc_text(&doc), "```\n\n```\n");
    YAMD_CHECK_INT((int)doc.caret, 4);
    yamd_doc_free(&doc);

    /* Settings defaults and round trip for the code block preferences. */
    yamd_settings_defaults(&st);
    YAMD_CHECK_INT(st.code_line_numbers, 1);
    YAMD_CHECK_INT(st.code_wrap, 0);
    YAMD_CHECK_STR(st.code_default_language, "");
    YAMD_CHECK_STR(st.code_last_language, "");
    st.code_line_numbers = 0;
    st.code_wrap = 1;
    snprintf(st.code_default_language, sizeof st.code_default_language, "python");
    snprintf(st.code_last_language, sizeof st.code_last_language, "rust");
    YAMD_CHECK_INT(yamd_settings_save(&st, cfg), 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.code_line_numbers, 0);
    YAMD_CHECK_INT(loaded.code_wrap, 1);
    YAMD_CHECK_STR(loaded.code_default_language, "python");
    YAMD_CHECK_STR(loaded.code_last_language, "rust");

    /* App command: default language wins, otherwise the last language. */
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/app-config.jsonc", dir);
    code_frames(&app, ui, 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_BLOCK), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```\n\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    snprintf(app.settings.code_last_language, sizeof app.settings.code_last_language, "rust");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_BLOCK), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```rust\n\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    snprintf(app.settings.code_default_language, sizeof app.settings.code_default_language,
             "json");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_BLOCK), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```json\n\n```\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    app.doc.caret = app.doc.anchor = 0;
    code_frames(&app, ui, 2);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_input_key(ctx, CUI_KEY_K, true, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
        cui_input_key(ctx, CUI_KEY_K, false, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        cmd = yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT(cmd, YAMD_CMD_CODE_BLOCK);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        cui_input_key(ctx, CUI_KEY_NONE, false, 0);
        code_frames(&app, ui, 1);
    }
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```json\n\n```\n");

    /* Read-only refuses the syntax command. */
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CODE_BLOCK), 0);
    YAMD_CHECK_STR(app.message, "Read-only mode: this command is unavailable");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```json\n\n```\n");
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* A completion row inside the code-suggestions overlay. */
static cui_rect code_suggest_rect(yamd_ui *ui, const char *name) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    char key[96];
    cui_rect r;
    snprintf(key, sizeof key, "###code-suggest-%s", name);
    cui_push_id(ctx, "code-suggestions");
    r = cui_get_rect(ctx, cui_make_id(ctx, key));
    cui_pop_id(ctx);
    return r;
}

/* TC-CODE-011: language completion (FR-CODE-001/007). When the language field
 * is focused and non-empty, case-insensitive prefix matches from the known
 * language names appear under it; clicking one rewrites the fence and records
 * it as the last language (persisted in config.jsonc). Unmatched or empty text
 * shows no list; an unfocused field shows no list. */
static void case_code_language_completion(void) {
    /* FR-CODE-001, FR-CODE-007 */
    const char *md = "```js\nx\n```\n";
    char tmp[512], cfg[600];
    yamd_app app;
    yamd_ui *ui;
    cui_rect in, py;
    yamd_settings loaded;

    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", tmp);
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK(yamd_doc_set_text(&app.doc, md, strlen(md)));
    app.doc.caret = app.doc.anchor = 6; /* inside the js block, on `x` */
    code_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.code_ui_editing, 1);
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 0);

    in = code_ctrl_rect(ui, "code-language-input");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);
    code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    YAMD_CHECK(cui_wants_keyboard(yamd_ui_ctx(ui)));
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    cui_input_text(yamd_ui_ctx(ui), "py");
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "py");
    YAMD_CHECK_INT((int)app.doc.caret, 6); /* editing the field keeps the caret */
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 1);
    YAMD_CHECK(app.shell.code_suggest_count >= 1);
    py = code_suggest_rect(ui, "python");
    YAMD_CHECK(py.w > 0.0f && py.h > 0.0f);
    /* The exact spelling typed is not offered as a completion of itself. */
    YAMD_CHECK(code_suggest_rect(ui, "py").w == 0.0f);

    /* Clicking the completion applies that language in one edit, records it
     * as the last language and persists it. */
    code_click_at(&app, ui, py.x + py.w * 0.5f, py.y + py.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```python\nx\n```\n");
    YAMD_CHECK_STR(app.shell.code_ui_lang, "python");
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 0);
    YAMD_CHECK_STR(app.settings.code_last_language, "python");
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_STR(loaded.code_last_language, "python");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```py\nx\n```\n");
    code_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.code_ui_editing, 1);

    /* Unmatched text hides the list. */
    in = code_ctrl_rect(ui, "code-language-input");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);
    code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    YAMD_CHECK(cui_wants_keyboard(yamd_ui_ctx(ui)));
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    cui_input_text(yamd_ui_ctx(ui), "zzz");
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "zzz");
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 0);

    /* A case-insensitive prefix still offers the canonical spelling. */
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    cui_input_text(yamd_ui_ctx(ui), "Py");
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "Py");
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 1);
    py = code_suggest_rect(ui, "python");
    YAMD_CHECK(py.w > 0.0f && py.h > 0.0f);

    /* Clearing the field hides the list. */
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    code_tap_key(&app, ui, CUI_KEY_BACKSPACE, 0);
    code_frames(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.code_ui_lang, "");
    YAMD_CHECK_INT(app.shell.code_suggest_count, 0);
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* TC-CODE-012: code block presentation options (FR-CODE-003/004): the block
 * is a rounded card with a 40pt header and 14pt body padding (CUI code-block
 * look), line numbers can be turned off (no gutter label, code starts at the
 * 16pt left pad) and long lines can wrap inside the padded column into
 * continuation rows that share the source line's syntax spans; wrapping and
 * numbers off compose. The window loads both switches from config.jsonc and
 * applies them to the reading view. */
static void case_code_layout_options(void) {
    /* FR-CODE-003, FR-CODE-004 */
    char dir[512], cfg[600], view_md[300];
    const char *long_code =
        "```\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n```\n";
    const char *py_code = "```python\ndef f():\n```\n";
    yamd_box *column;
    const yamd_box *block, *line, *run, *first, *second;
    char row[64];
    yamd_settings st;
    yamd_app app;
    yamd_ui *ui;
    const yamd_box *vblock;

    /* Numbers off: two rows, no label, code text starts at the 16 pt pad. */
    column = code_layout_opts("```\naa\ncccc\n```\n", 0, 0, 0, 400.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = code_nth(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)code_count_type(block, YAMD_BOX_LINE), 2);
            YAMD_CHECK_NEAR(block->h, 40.0 + 14.0 + 2 * 25.6 + 14.0, 0.001);
            YAMD_CHECK_NEAR(block->w, 16.0 + 4 * 9.6 + 16.0, 0.001);
            first = code_nth(block, 0);
            second = code_nth(block, 1);
            YAMD_CHECK(code_row_label(first) == NULL);
            YAMD_CHECK(code_row_label(second) == NULL);
            run = code_row_source(first);
            YAMD_CHECK(run != NULL);
            if (run) {
                YAMD_CHECK_NEAR(run->x, 16.0, 0.001);
                YAMD_CHECK_NEAR(run->w, 19.2, 0.001);
            }
            YAMD_CHECK_NEAR(first->w, 16.0 + 19.2, 0.001);
        }
        yamd_box_free(column);
    }

    /* Wrap on, numbers on, width 125: 2-digit gutter + gap -> code starts at
     * 47.2, room is 61.8 pt, 40 chars wrap at 6 per row giving 7 rows; only
     * the first carries the number. */
    column = code_layout_opts(long_code, 0, 1, 1, 125.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = code_nth(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)code_count_type(block, YAMD_BOX_LINE), 7);
            YAMD_CHECK_NEAR(block->h, 40.0 + 14.0 + 7 * 25.6 + 14.0, 0.001);
            YAMD_CHECK_NEAR(block->w, 47.2 + 6 * 9.6 + 16.0, 0.001);
            YAMD_CHECK(block->w <= 125.0);
            first = code_nth(block, 0);
            YAMD_CHECK(code_row_label(first) != NULL);
            run = code_row_source(first);
            YAMD_CHECK(run != NULL);
            if (run) {
                YAMD_CHECK_NEAR(run->x, 47.2, 0.001);
                YAMD_CHECK_NEAR(run->w, 57.6, 0.001);
                YAMD_CHECK_INT((int)(run->src_end - run->src_start), 6);
            }
            line = code_nth(block, 1);
            YAMD_CHECK(code_row_label(line) == NULL);
            second = code_row_source(line);
            YAMD_CHECK(second != NULL);
            if (second && run) {
                YAMD_CHECK_NEAR(second->x, 47.2, 0.001);
                YAMD_CHECK_NEAR(second->w, 57.6, 0.001);
                YAMD_CHECK_INT((int)(second->src_start - run->src_start), 6);
            }
            line = code_nth(block, 6);
            second = code_row_source(line);
            YAMD_CHECK(second != NULL);
            if (second) {
                YAMD_CHECK_NEAR(second->w, 38.4, 0.001);
                YAMD_CHECK_INT((int)(second->src_end - second->src_start), 4);
            }
        }
        yamd_box_free(column);
    }

    /* Wrap with numbers off: width 113 leaves 81 pt, 8 chars per row, 5 rows. */
    column = code_layout_opts(long_code, 0, 0, 1, 113.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = code_nth(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)code_count_type(block, YAMD_BOX_LINE), 5);
            YAMD_CHECK_NEAR(block->h, 40.0 + 14.0 + 5 * 25.6 + 14.0, 0.001);
            YAMD_CHECK_NEAR(block->w, 16.0 + 8 * 9.6 + 16.0, 0.001);
            first = code_nth(block, 0);
            YAMD_CHECK(code_row_label(first) == NULL);
            run = code_row_source(first);
            YAMD_CHECK(run != NULL);
            if (run) YAMD_CHECK_NEAR(run->x, 16.0, 0.001);
        }
        yamd_box_free(column);
    }

    /* Highlighted spans are sliced across the wrapped rows: "def f():" at 95
     * points wraps 3 characters per row; the keyword `def` stays a keyword run
     * and the source ranges of the rows stay contiguous. */
    column = code_layout_opts(py_code, 1, 1, 1, 95.0);
    YAMD_CHECK(column != NULL);
    if (column) {
        block = code_nth(column, 0);
        YAMD_CHECK(block != NULL);
        if (block) {
            YAMD_CHECK_INT((long long)code_count_type(block, YAMD_BOX_LINE), 3);
            first = code_nth(block, 0);
            second = code_nth(block, 1);
            run = code_row_source(first);
            YAMD_CHECK(run != NULL);
            if (run) {
                YAMD_CHECK_STR(run->text, "def");
                YAMD_CHECK_INT(run->syntax, YAMD_SYNTAX_KEYWORD);
            }
            code_row_text(first, row, sizeof row);
            YAMD_CHECK_STR(row, "def");
            code_row_text(second, row, sizeof row);
            YAMD_CHECK_STR(row, " f(");
            if (run && second) {
                const yamd_box *r2 = code_row_source(second);
                YAMD_CHECK(r2 != NULL);
                if (r2) YAMD_CHECK_INT((int)(r2->src_start - run->src_start), 3);
            }
            code_row_text(code_nth(block, 2), row, sizeof row);
            YAMD_CHECK_STR(row, "):");
        }
        yamd_box_free(column);
    }

    /* Window: config switches load and apply to the reading view. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    yamd_settings_defaults(&st);
    st.auto_save_interval = 0;
    st.code_line_numbers = 0;
    st.code_wrap = 1;
    YAMD_CHECK_INT(yamd_settings_save(&st, cfg), 1);
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        YAMD_CHECK_INT(app.shell.view.layout.code_line_numbers, 0);
        YAMD_CHECK_INT(app.shell.view.layout.code_wrap, 1);
        {
            char big[220];
            size_t bi;
            for (bi = 0; bi < 200; bi++) big[bi] = 'c';
            big[200] = '\0';
            snprintf(view_md, sizeof view_md, "```\n%s\n```\n", big);
        }
        YAMD_CHECK(yamd_doc_set_text(&app.doc, view_md, strlen(view_md)));
        code_frames(&app, ui, 2);
        vblock = code_view_block(&app.shell.view);
        YAMD_CHECK(vblock != NULL);
        if (vblock) {
            YAMD_CHECK(code_count_type(vblock, YAMD_BOX_LINE) >= 2);
            first = code_nth(vblock, 0);
            YAMD_CHECK(code_row_label(first) == NULL);
        }
        /* Live setters rebuild the index: numbers on adds the label, wrap off
         * collapses the long line back to one row, wrap on splits it again. */
        yamd_doc_view_set_code_line_numbers(&app.shell.view, 1);
        code_frames(&app, ui, 2);
        vblock = code_view_block(&app.shell.view);
        YAMD_CHECK(vblock != NULL);
        if (vblock) {
            first = code_nth(vblock, 0);
            YAMD_CHECK(code_row_label(first) != NULL);
            YAMD_CHECK(code_count_type(vblock, YAMD_BOX_LINE) >= 2);
        }
        yamd_doc_view_set_code_wrap(&app.shell.view, 0);
        code_frames(&app, ui, 2);
        vblock = code_view_block(&app.shell.view);
        YAMD_CHECK(vblock != NULL);
        if (vblock) {
            YAMD_CHECK_INT((long long)code_count_type(vblock, YAMD_BOX_LINE), 1);
            first = code_nth(vblock, 0);
            YAMD_CHECK(code_row_label(first) != NULL);
        }
        yamd_doc_view_set_code_wrap(&app.shell.view, 1);
        code_frames(&app, ui, 2);
        vblock = code_view_block(&app.shell.view);
        YAMD_CHECK(vblock != NULL);
        if (vblock) YAMD_CHECK(code_count_type(vblock, YAMD_BOX_LINE) >= 2);
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }
    yamd_test_temp_cleanup(dir);
}

/* ---- TC-CODE-013 / TC-CODE-014 helpers ---------------------------------- */

static int code_kind_of(const yamd_syntax_definition *def, const char *text, const char *needle,
                        size_t occurrence) {
    const char *hit = text;
    size_t start = 0, len = 0, k;
    yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;
    for (k = 0; k <= occurrence; k++) {
        hit = strstr(hit, needle);
        if (!hit) return -1;
        if (k < occurrence) hit++;
    }
    if (!code_kind_at(def, text, (size_t)(hit - text), &start, &len, &kind)) return -1;
    return (int)kind;
}

static int code_expect_span_at(const yamd_syntax_definition *def, const char *text,
                               const char *needle, yamd_syntax_kind kind, size_t expect_len) {
    const char *hit = strstr(text, needle);
    size_t start = 0, len = 0;
    yamd_syntax_kind k = YAMD_SYNTAX_TEXT;
    if (!hit) return 0;
    if (!code_kind_at(def, text, (size_t)(hit - text), &start, &len, &k)) return 0;
    if (k != kind || start != (size_t)(hit - text)) return 0;
    if (expect_len && len != expect_len) return 0;
    return 1;
}

static int code_write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    size_t len = strlen(text), wrote;
    if (!f) return 0;
    wrote = fwrite(text, 1, len, f);
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

static int code_mkdir(const char *path) {
#if defined(_WIN32)
    return _mkdir(path) == 0 || errno == EEXIST;
#else
    return mkdir(path, 0777) == 0 || errno == EEXIST;
#endif
}

static const yamd_box *code_find_run(const yamd_box *line, const char *text,
                                     yamd_syntax_kind kind) {
    const yamd_box *run;
    for (run = line ? line->first_child : NULL; run; run = run->next) {
        if (run->type != YAMD_BOX_RUN) continue;
        if (run->text && strcmp(run->text, text) == 0 && run->syntax == kind) return run;
    }
    return NULL;
}

static int code_rgba_is(yamd_rgba c, unsigned r, unsigned g, unsigned b, unsigned a) {
    return (unsigned)c.r == r && (unsigned)c.g == g && (unsigned)c.b == b && (unsigned)c.a == a;
}

static cui_rect code_pref_rect(yamd_ui *ui, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* TC-CODE-013: deeper lexing (FR-CODE-002): nested block comments (built-in
 * languages and the `nested_comment` grammar flag), JavaScript/TypeScript
 * template interpolation (`${...}` with nested braces, nested templates,
 * multi-line templates and escapes; Go's raw backtick stays a plain string),
 * and HTML `<script>`/`<style>` bodies scanned with the JS/CSS definitions
 * across lines, inline, case-insensitively and with self-closing tags. */
static void case_code_deeper_lexing(void) {
    const yamd_syntax_definition *def;
    size_t start = 0, len = 0;
    yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;

    /* ---- nested block comments ---- */
    {
        static const char k_rust[] = "/* outer /* inner */ still */\n"
                                     "let x = 1;\n"
                                     "fn f() {\n"
                                     "    /* start /* a */ b\n"
                                     "    still comment */ let y = 2;\n"
                                     "}\n"
                                     "/* deep /* two\n"
                                     "close */ let inner */ let after\n"
                                     "/* open\n"
                                     "/* inner */ still */ let after2\n"
                                     "/* a /* b\n"
                                     "still /* c\n"
                                     "end */ x */ y */ let after3\n";
        static const struct {
            const char *lang;
            const char *text;
            const char *kw;
        } k_nest[] = {
            {"swift", "/* a /* b */ let inside */ let after\n", "let"},
            {"kotlin", "/* a /* b */ val inside */ val after\n", "val"},
            {"scala", "/* a /* b */ val inside */ val after\n", "val"},
            {"haskell", "{- a {- b -} let inside -} let after\n", "let"},
            {"ocaml", "(* a (* b *) let inside *) let after\n", "let"},
            {"fsharp", "(* a (* b *) let inside *) let after\n", "let"},
            {"nim", "#[ a #[ b ]# proc inside ]# proc after\n", "proc"},
            {"scheme", "#| a #| b |# define inside |# define after\n", "define"}};
        size_t i;

        def = code_lang("rust");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_rust));
            YAMD_CHECK(code_kind_at(def, k_rust, 0, &start, &len, &kind));
            YAMD_CHECK_INT(kind, YAMD_SYNTAX_COMMENT);
            YAMD_CHECK_INT(start, 0);
            YAMD_CHECK_INT(len, strlen("/* outer /* inner */ still */"));
            YAMD_CHECK(code_kind_of(def, k_rust, "let x", 0) == (int)YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_kind_of(def, k_rust, "inner", 0) == (int)YAMD_SYNTAX_COMMENT);
            YAMD_CHECK(code_kind_of(def, k_rust, "still comment", 0) == (int)YAMD_SYNTAX_COMMENT);
            YAMD_CHECK(code_kind_of(def, k_rust, "let y", 0) == (int)YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_rust, "2;", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK(code_kind_of(def, k_rust, "let inner", 0) == (int)YAMD_SYNTAX_COMMENT);
            YAMD_CHECK(code_kind_of(def, k_rust, "let after", 0) == (int)YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_kind_of(def, k_rust, "still */ let", 0) == (int)YAMD_SYNTAX_COMMENT);
            YAMD_CHECK(code_kind_of(def, k_rust, "let after2", 0) == (int)YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_kind_of(def, k_rust, "x */", 0) == (int)YAMD_SYNTAX_COMMENT);
            YAMD_CHECK(code_kind_of(def, k_rust, "let after3", 0) == (int)YAMD_SYNTAX_KEYWORD);
        }
        /* C block comments do not nest: the first close marker ends it. */
        {
            static const char k_c[] = "/* a /* b */ int x = 1;\n";
            def = code_lang("c");
            YAMD_CHECK(def != NULL);
            if (def) {
                YAMD_CHECK(code_expect_span_at(def, k_c, "/* a /* b */", YAMD_SYNTAX_COMMENT, 12));
                YAMD_CHECK(code_kind_of(def, k_c, "int", 0) == (int)YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_check_cover(def, k_c));
            }
        }
        for (i = 0; i < sizeof k_nest / sizeof k_nest[0]; i++) {
            def = code_lang(k_nest[i].lang);
            YAMD_CHECK(def != NULL);
            if (!def) {
                yamd_test_note("missing language %s", k_nest[i].lang);
                continue;
            }
            if (!code_check_cover(def, k_nest[i].text))
                yamd_test_note("cover failed: %s", k_nest[i].lang);
            YAMD_CHECK(code_check_cover(def, k_nest[i].text));
            if (code_kind_of(def, k_nest[i].text, k_nest[i].kw, 0) != (int)YAMD_SYNTAX_COMMENT)
                yamd_test_note("nested comment inner keyword not COMMENT: %s", k_nest[i].lang);
            YAMD_CHECK_INT(code_kind_of(def, k_nest[i].text, k_nest[i].kw, 0),
                           YAMD_SYNTAX_COMMENT);
            YAMD_CHECK_INT(code_kind_of(def, k_nest[i].text, k_nest[i].kw, 1),
                           YAMD_SYNTAX_KEYWORD);
        }
        /* The grammar flag turns nesting on for a user language. */
        {
            static const char k_g[] =
                "name: nestlang\nkeyword: zed\nblock_comment: /* */\nflags: nested_comment\n";
            static const char k_src[] = "/* a /* b */ zed */ zed\n";
            yamd_syntax_clear_user();
            def = yamd_syntax_define(k_g, strlen(k_g));
            YAMD_CHECK(def != NULL);
            if (def) {
                YAMD_CHECK(code_check_cover(def, k_src));
                YAMD_CHECK_INT(code_kind_of(def, k_src, "zed", 0), YAMD_SYNTAX_COMMENT);
                YAMD_CHECK_INT(code_kind_of(def, k_src, "zed", 1), YAMD_SYNTAX_KEYWORD);
            }
            yamd_syntax_clear_user();
        }
    }

    /* ---- template interpolation ---- */
    {
        static const char k_tmpl[] = "const s = `hi ${name + 1} bye`;\n"
                                     "const t = `line\n"
                                     "${ a ? `in ${b} x` : 0 } tail\n"
                                     "end`;\n"
                                     "let z = 2;\n";
        static const char k_obj[] = "const o = `x ${ {a: 1}.a } y`;\n";
        static const char k_esc[] = "const e = `a \\${b} c`;\n";
        def = code_lang("javascript");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_tmpl));
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "const", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "hi ", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "${name", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "name", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK(code_expect_span_at(def, k_tmpl, "1}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "bye", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "line", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "a ?", 0), YAMD_SYNTAX_TEXT);
            /* `in` is a keyword outside templates, but the nested template's
             * text is still a string. */
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "in ${b}", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "b}", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "x`", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK(code_expect_span_at(def, k_tmpl, "0 }", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "tail", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "end`", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_tmpl, "let", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_tmpl, "2;", YAMD_SYNTAX_NUMBER, 1));
            /* A `{...}` object inside the interpolation keeps the closing `}`
             * of the expression matched. */
            YAMD_CHECK(code_check_cover(def, k_obj));
            YAMD_CHECK(code_expect_span_at(def, k_obj, "1}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_obj, ".a", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_obj, "y`", 0), YAMD_SYNTAX_STRING);
            /* `\${` does not open an interpolation. */
            YAMD_CHECK(code_check_cover(def, k_esc));
            YAMD_CHECK(code_kind_of(def, k_esc, "${b}", 0) == (int)YAMD_SYNTAX_STRING);
            /* The incremental session sees the same multi-line template. */
            {
                yamd_syntax_session *sess = yamd_syntax_session_new(def);
                int rescanned = 0;
                YAMD_CHECK(sess != NULL);
                if (sess) {
                    YAMD_CHECK_INT(yamd_syntax_session_set_text(sess, k_tmpl, strlen(k_tmpl)), 0);
                    YAMD_CHECK_INT(yamd_syntax_session_update(sess, k_tmpl, strlen(k_tmpl), 2,
                                                              &rescanned), 0);
                    YAMD_CHECK_INT(rescanned, 1);
                    YAMD_CHECK_INT(yamd_syntax_session_line_count(sess), 5);
                    /* Changing a line that opens a nested template must not
                     * stop early at an end state whose nesting stack differs:
                     * the next line now closes the outer template instead of
                     * the inner one, so its `z` is code rather than text. */
                    {
                        static const char k_old[] = "const a = `x ${`y\n"
                                                    "y` } z`;\n"
                                                    "let q = 1;\n";
                        static const char k_new[] = "const a = `x\n"
                                                    "y` } z`;\n"
                                                    "let q = 1;\n";
                        int count = 0, i;
                        const yamd_syntax_span *sp;
                        yamd_syntax_kind zk = YAMD_SYNTAX_TEXT;
                        YAMD_CHECK_INT(yamd_syntax_session_set_text(sess, k_old, strlen(k_old)), 0);
                        YAMD_CHECK_INT(yamd_syntax_session_update(sess, k_new, strlen(k_new), 0,
                                                                  &rescanned), 0);
                        YAMD_CHECK(rescanned >= 2);
                        sp = yamd_syntax_session_spans(sess, 1, &count);
                        for (i = 0; i < count; i++)
                            if (sp[i].start <= 4 && 4 < sp[i].start + sp[i].len)
                                zk = sp[i].kind;
                        YAMD_CHECK_INT(zk, YAMD_SYNTAX_TEXT);
                    }
                    yamd_syntax_session_free(sess);
                }
            }
        }
        /* TypeScript uses the same template rule. */
        def = code_lang("typescript");
        YAMD_CHECK(def != NULL);
        if (def) {
            static const char k_ts[] = "const n: number = 1;\nconst s = `n=${n + 2}`;\n";
            YAMD_CHECK(code_check_cover(def, k_ts));
            YAMD_CHECK_INT(code_kind_of(def, k_ts, "n + 2", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK(code_expect_span_at(def, k_ts, "2}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_ts, "number", 0), YAMD_SYNTAX_KEYWORD);
        }
        /* Go raw strings do not interpolate: `${x}` stays a string. */
        def = code_lang("go");
        YAMD_CHECK(def != NULL);
        if (def) {
            static const char k_go[] = "s := `hi ${x}`\nfunc f() {}\n";
            YAMD_CHECK(code_check_cover(def, k_go));
            YAMD_CHECK_INT(code_kind_of(def, k_go, "x}", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_go, "func", 0), YAMD_SYNTAX_KEYWORD);
        }
        /* A user grammar can opt into templates. */
        {
            static const char k_g[] =
                "name: tmpllang\nkeyword: wow\nline_comment: //\nflags: template\n";
            static const char k_src[] = "`a ${wow + 1} b` wow\n";
            yamd_syntax_clear_user();
            def = yamd_syntax_define(k_g, strlen(k_g));
            YAMD_CHECK(def != NULL);
            if (def) {
                YAMD_CHECK(code_check_cover(def, k_src));
                YAMD_CHECK_INT(code_kind_of(def, k_src, "a $", 0), YAMD_SYNTAX_STRING);
                YAMD_CHECK_INT(code_kind_of(def, k_src, "wow", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_expect_span_at(def, k_src, "1}", YAMD_SYNTAX_NUMBER, 1));
            }
            yamd_syntax_clear_user();
        }
    }

    /* ---- HTML embedded JavaScript and CSS ---- */
    {
        static const char k_html[] = "<div id=\"a\">hi</div>\n"
                                     "<script type=\"text/javascript\">\n"
                                     "const x = 1; // note\n"
                                     "let t = `a ${x}`;\n"
                                     "</script>\n"
                                     "<style>\n"
                                     "body { color: #ff0000; margin: 10px; }\n"
                                     "</style>\n"
                                     "<p>end</p>\n";
        def = code_lang("html");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_html));
            YAMD_CHECK_INT(code_kind_of(def, k_html, "div", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_kind_of(def, k_html, "\"a\"", 0) == (int)YAMD_SYNTAX_STRING);
            YAMD_CHECK(code_kind_of(def, k_html, "id", 0) == (int)YAMD_SYNTAX_TYPE);
            YAMD_CHECK(code_kind_of(def, k_html, "script ", 0) == (int)YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_kind_of(def, k_html, "type", 0) == (int)YAMD_SYNTAX_TYPE);
            YAMD_CHECK(code_kind_of(def, k_html, "text/javascript", 0) == (int)YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "const", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_html, "1; // note", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK(code_expect_span_at(def, k_html, "// note", YAMD_SYNTAX_COMMENT, 7));
            YAMD_CHECK_INT(code_kind_of(def, k_html, "let", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "a ${x}", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "x}", 0), YAMD_SYNTAX_TEXT);
            /* second and third `script`: closing tag and the JS keyword inside */
            YAMD_CHECK_INT(code_kind_of(def, k_html, "script>", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "style", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "color", 0), YAMD_SYNTAX_TYPE);
            YAMD_CHECK(code_expect_span_at(def, k_html, "#ff0000", YAMD_SYNTAX_NUMBER, 7));
            YAMD_CHECK_INT(code_kind_of(def, k_html, "margin", 0), YAMD_SYNTAX_TYPE);
            YAMD_CHECK(code_expect_span_at(def, k_html, "10px", YAMD_SYNTAX_NUMBER, 4));
            YAMD_CHECK_INT(code_kind_of(def, k_html, "style", 1), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "p>end", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK_INT(code_kind_of(def, k_html, "end", 0), YAMD_SYNTAX_TEXT);
        }
        /* Inline script, uppercase tags and a self-closing tag. */
        {
            static const char k_inline[] =
                "<p>a</p><SCRIPT>var q = 1;</SCRIPT><b>bold</b>\n";
            static const char k_upper[] = "<style>body{color:red;}</style><p>x</p>\n";
            static const char k_self[] = "<script src=\"x.js\"/><p>ok</p>\n";
            def = code_lang("html");
            YAMD_CHECK(def != NULL);
            if (def) {
                YAMD_CHECK(code_check_cover(def, k_inline));
                YAMD_CHECK_INT(code_kind_of(def, k_inline, "var", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_expect_span_at(def, k_inline, "1;", YAMD_SYNTAX_NUMBER, 1));
                YAMD_CHECK_INT(code_kind_of(def, k_inline, "SCRIPT", 1), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK_INT(code_kind_of(def, k_inline, "bold", 0), YAMD_SYNTAX_TEXT);
                YAMD_CHECK_INT(code_kind_of(def, k_inline, "b>bold", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_check_cover(def, k_upper));
                YAMD_CHECK_INT(code_kind_of(def, k_upper, "style", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK_INT(code_kind_of(def, k_upper, "color", 0), YAMD_SYNTAX_TYPE);
                YAMD_CHECK_INT(code_kind_of(def, k_upper, "style", 1), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK_INT(code_kind_of(def, k_upper, "x</p", 0), YAMD_SYNTAX_TEXT);
                YAMD_CHECK(code_check_cover(def, k_self));
                YAMD_CHECK_INT(code_kind_of(def, k_self, "ok", 0), YAMD_SYNTAX_TEXT);
                YAMD_CHECK_INT(code_kind_of(def, k_self, "p>ok", 0), YAMD_SYNTAX_KEYWORD);
            }
        }
        /* Embedded state carries across lines: block comment, template and a
         * start tag whose `>` sits on the next line. */
        {
            static const char k_multi[] = "<script>\n"
                                          "/* one\n"
                                          "two */ const y = 2;\n"
                                          "const t = `a ${1 +\n"
                                          "2} b`;\n"
                                          "let q = 3;\n"
                                          "</script>\n";
            static const char k_tag[] = "<script\n src=\"x.js\">\nconst a = 1;\n</script>\n";
            def = code_lang("html");
            YAMD_CHECK(def != NULL);
            if (def) {
                YAMD_CHECK(code_check_cover(def, k_multi));
                YAMD_CHECK_INT(code_kind_of(def, k_multi, "two */ const", 0), YAMD_SYNTAX_COMMENT);
                YAMD_CHECK_INT(code_kind_of(def, k_multi, "const y", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_expect_span_at(def, k_multi, "2;", YAMD_SYNTAX_NUMBER, 1));
                YAMD_CHECK(code_expect_span_at(def, k_multi, "1 +", YAMD_SYNTAX_NUMBER, 1));
                YAMD_CHECK(code_expect_span_at(def, k_multi, "2}", YAMD_SYNTAX_NUMBER, 1));
                YAMD_CHECK_INT(code_kind_of(def, k_multi, "let q", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_expect_span_at(def, k_multi, "3;", YAMD_SYNTAX_NUMBER, 1));
                YAMD_CHECK(code_check_cover(def, k_tag));
                YAMD_CHECK_INT(code_kind_of(def, k_tag, "const", 0), YAMD_SYNTAX_KEYWORD);
                YAMD_CHECK(code_expect_span_at(def, k_tag, "1;", YAMD_SYNTAX_NUMBER, 1));
            }
        }
        /* Layout turns the embedded tokens into coloured runs. */
        {
            static const char k_md[] = "```html\n"
                                       "<script>const a = 1;</script>\n"
                                       "```\n";
            yamd_box *box = code_layout(k_md, 1);
            const yamd_box *block = code_nth(box, 0);
            const yamd_box *line = block ? block->first_child : NULL;
            YAMD_CHECK(line != NULL);
            if (line) {
                YAMD_CHECK(code_line_has_kind(line, "const", YAMD_SYNTAX_KEYWORD));
                YAMD_CHECK(code_line_has_kind(line, "1", YAMD_SYNTAX_NUMBER));
            }
            yamd_box_free(box);
        }
    }
}

/* TC-CODE-014: theme files customise the code colours (FR-CODE-008, docs/04
 * §4.10.3/4.10.4): the CSS subset parser maps code selectors to the theme's
 * code tokens, resolves colours (hex, rgb/rgba, hsl/hsla, names), custom
 * properties and `var()`, skips unsupported rules; the cascade loads
 * `<theme>.css`, `base.user.css`, `<theme>.user.css` in that order; the app
 * applies it at startup, follows dark-mode switches and reloads it on
 * Preferences Save. */
static void case_code_theme_colors(void) {
    /* FR-CODE-008, FR-UI-002, FR-UI-003 */
    yamd_theme t;
    yamd_rgba base_heading;

    /* ---- CSS parsing, selectors, colours and variables ---- */
    yamd_theme_init(&t, YAMD_THEME_LIGHT);
    base_heading = t.token[YAMD_THEME_HEADING];
    {
        static const char k_css[] =
            "/* theme */\n"
            ":root { --kw: #112233; --num: rgb(1, 2, 3); }\n"
            ".cm-s-inner .cm-keyword { color: var(--kw); }\n"
            ".cm-comment { color: #abc; }\n"
            ".cm-string, .cm-string-2 { color: hsl(0, 100%, 50%); }\n"
            ".cm-number { color: var(--num) !important; }\n"
            ".cm-atom { color: rebeccapurple; }\n"
            ".md-fences { color: var(--missing, #010203); background-color: #f0f0f0; }\n"
            ".unknown { color: #ffffff; }\n"
            ".cm-keyword { background: #ffffff; }\n"
            "@media print { .cm-literal { color: red; } }\n"
            ".cm-type { color: #778899; }\n"
            ".cm-keyword .unknown { color: #ff00ff; }\n";
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css, strlen(k_css)), 8);
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 0x11, 0x22, 0x33, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_COMMENT], 0xaa, 0xbb, 0xcc, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_STRING], 255, 0, 0, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_NUMBER], 1, 2, 3, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_LITERAL], 0x66, 0x33, 0x99, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_HEADING], base_heading.r, base_heading.g,
                                base_heading.b, base_heading.a));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TYPE], 0x77, 0x88, 0x99, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TEXT], 1, 2, 3, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_BACKGROUND], 0xf0, 0xf0, 0xf0, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_HEADING], base_heading.r, base_heading.g,
                                base_heading.b, base_heading.a));
    }
    {
        static const char k_css2[] =
            ":root { --a: #010203; --b: var(--a); --c: var(--nope, #123456); }\n"
            ".code-keyword { COLOR: RED; }\n"
            ".code-comment { color: #0f0; }\n"
            ".code-string { color: #11223380; }\n"
            ".code-number { color: rgb(100%, 0%, 0%); }\n"
            ".code-literal { color: var(--b); }\n"
            ".code-type { color: var(--c); }\n"
            ".code-text { color: var(--undefined, var(--a)); }\n"
            ".code-background { color: var(--undefined); }\n"
            ".cm-def { color: #12; }\n";
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        base_heading = t.token[YAMD_THEME_CODE_TYPE];
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css2, strlen(k_css2)), 7);
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 255, 0, 0, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_COMMENT], 0, 255, 0, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_STRING], 0x11, 0x22, 0x33, 0x80));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_NUMBER], 255, 0, 0, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_LITERAL], 1, 2, 3, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TYPE], 0x12, 0x34, 0x56, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TEXT], 1, 2, 3, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_BACKGROUND], 0xf6, 0xf8, 0xfa, 255));
        (void)base_heading;
    }
    /* A fresh theme: failed values leave tokens unchanged; a later rule wins. */
    {
        static const char k_css3[] =
            ".cm-comment { color: #12; }\n"
            ".cm-comment { color: #102030; }\n"
            ".cm-type { color: rgba(10, 20, 30, 0.5); }\n"
            ".cm-type { color: notacolor; }\n"
            ".cm-literal { color: hsla(240, 100%, 50%, 0.5); }\n"
            ".cm-keyword { color: #010101; }\n"
            ".cm-keyword { color: #020202; }\n"
            ".cm-string-2 { color: #456789; }\n";
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css3, strlen(k_css3)), 6);
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_STRING], 0x45, 0x67, 0x89, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_COMMENT], 0x10, 0x20, 0x30, 255));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TYPE], 10, 20, 30, 128));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_LITERAL], 0, 0, 255, 128));
        YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 2, 2, 2, 255));
    }

    /* ---- cascade order and theme names ---- */
    {
        char dir[512], path[600], sub[560];
        yamd_theme light, dark;
        YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
        YAMD_CHECK_INT(yamd_theme_dir_from_config("C:\\cfg\\config.jsonc", sub, sizeof sub), 1);
        YAMD_CHECK_STR(sub, "C:\\cfg/themes");
        YAMD_CHECK_INT(yamd_theme_dir_from_config("x/config.jsonc", sub, sizeof sub), 1);
        YAMD_CHECK_STR(sub, "x/themes");
        YAMD_CHECK_INT(yamd_theme_dir_from_config("config.jsonc", sub, sizeof sub), 1);
        YAMD_CHECK_STR(sub, "./themes");
        snprintf(path, sizeof path, "%s/github.css", dir);
        YAMD_CHECK(code_write_text(path, ".cm-keyword { color: #010101; }\n"
                                          ".cm-comment { color: #111111; }\n"));
        snprintf(path, sizeof path, "%s/base.user.css", dir);
        YAMD_CHECK(code_write_text(path, ".cm-keyword { color: #020202; }\n"
                                          ".cm-comment { color: #222222; }\n"
                                          ".cm-string { color: #333333; }\n"));
        snprintf(path, sizeof path, "%s/github.user.css", dir);
        YAMD_CHECK(code_write_text(path, ".cm-keyword { color: #030303; }\n"
                                          ".cm-type { color: #040404; }\n"));
        snprintf(path, sizeof path, "%s/night.css", dir);
        YAMD_CHECK(code_write_text(path, ".cm-number { color: #0a0a0a; }\n"));
        snprintf(path, sizeof path, "%s/night.user.css", dir);
        YAMD_CHECK(code_write_text(path, ".cm-number { color: #0b0b0b; }\n"));

        yamd_theme_init(&light, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_load_cascade(&light, dir, NULL), 7);
        YAMD_CHECK(code_rgba_is(light.token[YAMD_THEME_CODE_KEYWORD], 3, 3, 3, 255));
        YAMD_CHECK(code_rgba_is(light.token[YAMD_THEME_CODE_COMMENT], 0x22, 0x22, 0x22, 255));
        YAMD_CHECK(code_rgba_is(light.token[YAMD_THEME_CODE_STRING], 0x33, 0x33, 0x33, 255));
        YAMD_CHECK(code_rgba_is(light.token[YAMD_THEME_CODE_TYPE], 4, 4, 4, 255));

        yamd_theme_init(&dark, YAMD_THEME_DARK);
        YAMD_CHECK_INT(yamd_theme_load_cascade(&dark, dir, NULL), 5);
        YAMD_CHECK(code_rgba_is(dark.token[YAMD_THEME_CODE_KEYWORD], 2, 2, 2, 255));
        YAMD_CHECK(code_rgba_is(dark.token[YAMD_THEME_CODE_NUMBER], 0x0b, 0x0b, 0x0b, 255));
        YAMD_CHECK(code_rgba_is(dark.token[YAMD_THEME_CODE_TYPE], 255, 166, 87, 255));
        /* Unsafe theme names and missing files change nothing. */
        YAMD_CHECK_INT(yamd_theme_load_cascade(&dark, dir, "../evil"), 0);
        YAMD_CHECK_INT(yamd_theme_apply_file(&dark, "../no-such-theme-file.css"), -1);

        /* ---- the window loads the cascade, follows dark mode and Save ---- */
        {
        char tmp[512], themes[560], cfg[600], tpath[700];
        yamd_app app;
        yamd_ui *ui;
        yamd_settings st;
        const yamd_box *block, *line, *run;
        yamd_rgba ink;
        static const char k_md[] = "```c\nint x = 1;\n```\n";

        YAMD_CHECK_INT(yamd_test_temp_dir(tmp, sizeof tmp), 0);
        snprintf(themes, sizeof themes, "%s/themes", tmp);
        YAMD_CHECK(code_mkdir(themes));
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", tmp);
        snprintf(tpath, sizeof tpath, "%s/github.css", themes);
        YAMD_CHECK(code_write_text(tpath, ".cm-comment { color: #111213; }\n"));
        snprintf(tpath, sizeof tpath, "%s/base.user.css", themes);
        YAMD_CHECK(code_write_text(tpath, ".cm-keyword { color: #123456; }\n"
                                          ".md-fences { background-color: #0a0b0c; }\n"));
        snprintf(tpath, sizeof tpath, "%s/github.user.css", themes);
        YAMD_CHECK(code_write_text(tpath, ".cm-keyword { color: #654321; }\n"));
        snprintf(tpath, sizeof tpath, "%s/night.css", themes);
        YAMD_CHECK(code_write_text(tpath, ".cm-number { color: #abcdef; }\n"));
        yamd_settings_defaults(&st);
        st.auto_save_interval = 0;
        YAMD_CHECK_INT(yamd_settings_save(&st, cfg), 1);

        ui = yamd_ui_create(900, 650, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (ui) {
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_KEYWORD], 0x65,
                                    0x43, 0x21, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_COMMENT], 0x11,
                                    0x12, 0x13, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_BACKGROUND], 0x0a,
                                    0x0b, 0x0c, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_NUMBER],
                                    5, 80, 174, 255));

            /* The rendered code block resolves keyword ink through the file. */
            YAMD_CHECK(yamd_doc_set_text(&app.doc, k_md, strlen(k_md)));
            code_frames(&app, ui, 3);
            block = code_view_block(&app.shell.view);
            line = block ? block->first_child : NULL;
            run = line ? code_find_run(line, "int", YAMD_SYNTAX_KEYWORD) : NULL;
            YAMD_CHECK(run != NULL);
            if (run) {
                ink = yamd_theme_foreground(&app.shell.view.theme, run, YAMD_PLACE_CODE);
                YAMD_CHECK(code_rgba_is(ink, 0x65, 0x43, 0x21, 255));
            }
            /* The shell re-applies the theme every frame; file colours must
             * survive that (the view caches the cascade). */
            code_frames(&app, ui, 2);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_KEYWORD], 0x65,
                                    0x43, 0x21, 255));

            /* Dark mode switches to night.css; github.user.css does not apply
             * to it, while base.user.css still does. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
            code_frames(&app, ui, 2);
            YAMD_CHECK(app.shell.dark == 1);
            YAMD_CHECK_INT(app.shell.view.theme.kind, YAMD_THEME_DARK);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_NUMBER], 0xab,
                                    0xcd, 0xef, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_KEYWORD], 0x12,
                                    0x34, 0x56, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_COMMENT],
                                    139, 148, 158, 255));

            /* Back to light, edit the user override, then Save in Preferences:
             * the cascade reloads on Save. */
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
            code_frames(&app, ui, 2);
            YAMD_CHECK(app.shell.dark == 0);
            snprintf(tpath, sizeof tpath, "%s/github.user.css", themes);
            YAMD_CHECK(code_write_text(tpath, ".cm-keyword { color: #223344; }\n"));
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
            code_frames(&app, ui, 2);
            {
                cui_rect save = code_pref_rect(ui, "Save");
                YAMD_CHECK(save.w > 0.0f && save.h > 0.0f);
                if (save.w > 0.0f && save.h > 0.0f)
                    code_click_at(&app, ui, save.x + save.w * 0.5f, save.y + save.h * 0.5f);
            }
            YAMD_CHECK_FALSE(app.shell.preferences_open);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_CODE_KEYWORD], 0x22,
                                    0x33, 0x44, 255));
            yamd_app_free(&app);
        }
        yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(tmp);
        }

        /* ---- document token selectors, borders, gradients, variables ---- */
        {
            static const char k_css_doc[] =
                ":root { --fg: #111111; --bg: #fafafa; --accent: var(--fg); }\n"
                "body { color: var(--fg); background: var(--bg); }\n"
                "h1, h2 { color: #222222; }\n"
                "a { color: var(--accent); }\n"
                "code { color: #333333; background-color: #eeeeee; }\n"
                "mark { background: #ffff00; }\n"
                "th { background-color: #dddddd; border-color: #cccccc; }\n"
                "td { border-bottom-color: #bbbbbb; }\n"
                "table { border-color: #aaaaaa; }\n"
                "blockquote { color: #444444; border-left-color: #999999; }\n"
                "hr { border-color: #888888; }\n"
                "::selection { background: #777777; }\n"
                ".md-fences { background: linear-gradient(to right, #101010, #202020); }\n"
                ".cm-keyword { color: linear-gradient(rgb(1, 2, 3), #fff); }\n";
            yamd_theme_init(&t, YAMD_THEME_LIGHT);
            YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css_doc, strlen(k_css_doc)), 17);
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TEXT], 0x11, 0x11, 0x11, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_BACKGROUND], 0xfa, 0xfa, 0xfa, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_HEADING], 0x22, 0x22, 0x22, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_LINK], 0x11, 0x11, 0x11, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TEXT], 0x33, 0x33, 0x33, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_INLINE_CODE_BACKGROUND], 0xee, 0xee, 0xee,
                                    255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_HIGHLIGHT_BACKGROUND], 0xff, 0xff, 0, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TABLE_HEAD_BACKGROUND], 0xdd, 0xdd, 0xdd,
                                    255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TABLE_BORDER], 0xaa, 0xaa, 0xaa, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TEXT_MUTED], 0x44, 0x44, 0x44, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_QUOTE_BAR], 0x99, 0x99, 0x99, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_RULE], 0x88, 0x88, 0x88, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_SELECTION_BACKGROUND], 0x77, 0x77, 0x77,
                                    255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_BACKGROUND], 0x10, 0x10, 0x10, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 1, 2, 3, 255));
        }
        {
            static const char k_css_var[] =
                ".cm-keyword { color: var(--late); }\n"
                ":root { --late: #0a0b0c; }\n"
                ".cm-type { color: var(--late); }\n"
                ":root { --late: #0d0e0f; }\n"
                ":root { --v1: #010101; --v2: var(--v1); --v3: var(--v2); --v4: var(--v3);\n"
                "        --v5: var(--v4); --v6: var(--v5); }\n"
                ".cm-comment { color: var(--v6); }\n"
                ":root { --cycle: var(--cycle); }\n"
                ".cm-string { color: var(--cycle); }\n";
            yamd_theme_init(&t, YAMD_THEME_LIGHT);
            YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css_var, strlen(k_css_var)), 3);
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 0x0d, 0x0e, 0x0f, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_TYPE], 0x0d, 0x0e, 0x0f, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_COMMENT], 1, 1, 1, 255));
            YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_STRING], 10, 48, 105, 255));
        }

        /* ---- selected theme names + external edit hot reload ---- */
        {
            char tmp2[512], th2[560], cfg2[600], tp2[700];
            yamd_app app2;
            yamd_ui *ui2;
            yamd_settings st2;
            YAMD_CHECK_INT(yamd_test_temp_dir(tmp2, sizeof tmp2), 0);
            snprintf(th2, sizeof th2, "%s/themes", tmp2);
            YAMD_CHECK(code_mkdir(th2));
            snprintf(cfg2, sizeof cfg2, "%s/config.jsonc", tmp2);
            snprintf(tp2, sizeof tp2, "%s/solar.css", th2);
            YAMD_CHECK(code_write_text(tp2, ".cm-comment { color: #123456; }\n"));
            snprintf(tp2, sizeof tp2, "%s/moon.css", th2);
            YAMD_CHECK(code_write_text(tp2, ".cm-number { color: #654321; }\n"));
            yamd_settings_defaults(&st2);
            st2.auto_save_interval = 0;
            do { char *dst_p = st2.light_theme; size_t mn = strlen("solar"); if (mn >= sizeof st2.light_theme) mn = sizeof st2.light_theme - 1; memcpy(dst_p, "solar", mn); dst_p[mn] = '\0'; } while (0);
            do { char *dst_p = st2.dark_theme; size_t mn = strlen("moon"); if (mn >= sizeof st2.dark_theme) mn = sizeof st2.dark_theme - 1; memcpy(dst_p, "moon", mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_settings_save(&st2, cfg2), 1);
            ui2 = yamd_ui_create(900, 650, 1.0f);
            YAMD_CHECK(ui2 != NULL);
            if (ui2) {
                yamd_app_init(&app2);
                do { char *dst_p = app2.settings_path; size_t mn = strlen(cfg2); if (mn >= sizeof app2.settings_path) mn = sizeof app2.settings_path - 1; memcpy(dst_p, cfg2, mn); dst_p[mn] = '\0'; } while (0);
                YAMD_CHECK_INT(yamd_app_start(&app2, NULL), 1);
                YAMD_CHECK_STR(app2.settings.light_theme, "solar");
                YAMD_CHECK_STR(app2.settings.dark_theme, "moon");
                YAMD_CHECK(code_rgba_is(app2.shell.view.theme.token[YAMD_THEME_CODE_COMMENT],
                                        0x12, 0x34, 0x56, 255));
                YAMD_CHECK(code_rgba_is(app2.shell.view.theme.token[YAMD_THEME_CODE_NUMBER],
                                        5, 80, 174, 255));
                YAMD_CHECK_INT(yamd_app_command(&app2, YAMD_CMD_TOGGLE_DARK), 1);
                code_frames(&app2, ui2, 2);
                YAMD_CHECK_INT(app2.shell.view.theme.kind, YAMD_THEME_DARK);
                YAMD_CHECK(code_rgba_is(app2.shell.view.theme.token[YAMD_THEME_CODE_NUMBER],
                                        0x65, 0x43, 0x21, 255));
                YAMD_CHECK(code_rgba_is(app2.shell.view.theme.token[YAMD_THEME_CODE_COMMENT],
                                        139, 148, 158, 255));
                YAMD_CHECK_INT(yamd_app_command(&app2, YAMD_CMD_TOGGLE_DARK), 1);
                code_frames(&app2, ui2, 2);
                /* External edit: size and mtime change, the next frame reloads. */
                snprintf(tp2, sizeof tp2, "%s/solar.css", th2);
                YAMD_CHECK(code_write_text(
                    tp2, "/* edited */ .cm-comment { color: #abcdef; }\n"));
                code_frames(&app2, ui2, 2);
                YAMD_CHECK(code_rgba_is(app2.shell.view.theme.token[YAMD_THEME_CODE_COMMENT],
                                        0xab, 0xcd, 0xef, 255));
                yamd_app_free(&app2);
            }
            yamd_ui_destroy(ui2);
            yamd_test_temp_cleanup(tmp2);
        }
    }
}

/* TC-CODE-015: known-limitation closure for deeper lexing: Python f-strings
 * ({...} interpolation, {{ }} escapes, raw/triple prefixes, multi-line),
 * Ruby double-quoted #{...} interpolation (single quotes stay literal, nested
 * strings, multi-line), HTML script/style `type` attribute (JS/CSS MIME only,
 * others stay plain text, type does not leak between tags) and a six-level
 * nested template (stack raised from 4 to 8). */
static void case_code_fstring_type(void) {
    const yamd_syntax_definition *def;

    /* ---- Python f-strings ---- */
    {
        static const char k_py[] = "name = \"world\"\n"
                                   "msg = f\"hi {name} {1 + 2} {{lit}}\"\n"
                                   "raw = rf'x={name!s}'\n"
                                   "doc = f\"\"\"line\n"
                                   "{name}\n"
                                   "end\"\"\"\n"
                                   "ok = f'{3}'\n"
                                   "plain = \"no {code}\"\n"
                                   "after = 4\n";
        def = code_lang("python");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_py));
            YAMD_CHECK_INT(code_kind_of(def, k_py, "msg = f\"hi ", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "\"hi ", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "{name}", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK(code_expect_span_at(def, k_py, "{name}", YAMD_SYNTAX_TEXT, 6));
            YAMD_CHECK(code_expect_span_at(def, k_py, "1 +", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK(code_expect_span_at(def, k_py, "2} {{", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_py, "lit", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "x=", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "name!s", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "line\n", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "{name}\n", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK(code_expect_span_at(def, k_py, "end\"\"\"", YAMD_SYNTAX_STRING, 6));
            YAMD_CHECK(code_expect_span_at(def, k_py, "3}'", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_py, "plain", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_py, "{code}", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK(code_expect_span_at(def, k_py, "4\n", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_py, "after", 0), YAMD_SYNTAX_TEXT);
        }
    }

    /* ---- Ruby #{...} interpolation ---- */
    {
        static const char k_rb[] = "name = \"Ann\"\n"
                                   "puts \"hi #{name} and #{1 + 2}\"\n"
                                   "raw = '#{name}'\n"
                                   "nested = \"a #{\"in #{name}\"} : b\"\n"
                                   "tail = \"multi\n"
                                   "line #{name}\"\n"
                                   "ok = 3 # note\n";
        def = code_lang("ruby");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_rb));
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "\"hi ", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "#{name}", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, " and ", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK(code_expect_span_at(def, k_rb, "1 +", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK(code_expect_span_at(def, k_rb, "2}\"", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "#{name}'", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "a #{", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "in #{", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "} : b", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, " : b\"", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "line #{", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_rb, "#{name}\"\n", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK(code_expect_span_at(def, k_rb, "3 # note", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK(code_expect_span_at(def, k_rb, "# note", YAMD_SYNTAX_COMMENT, 6));
        }
    }

    /* ---- HTML script/style type attribute ---- */
    {
        static const char k_types[] =
            "<script type=\"application/json\">{\"a\": 1}</script>\n"
            "<script type=\"module\">const a = 1;</script>\n"
            "<script type=\"text/javascript; charset=utf-8\">let b = 2;</script>\n"
            "<style type=\"text/css\">body { color: #ff0000; }</style>\n"
            "<style type=\"text/less\">@x: 1; color: red;</style>\n"
            "<div type=\"application/json\"></div><script>var c = 3;</script>\n";
        def = code_lang("html");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_types));
            /* application/json: body stays plain text. */
            YAMD_CHECK_INT(code_kind_of(def, k_types, "\"a\": 1", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_types, "1}", 0), YAMD_SYNTAX_TEXT);
            /* module and text/javascript; charset: JavaScript. */
            YAMD_CHECK_INT(code_kind_of(def, k_types, "const a", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_types, "1;", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_types, "let b", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_types, "2;", YAMD_SYNTAX_NUMBER, 1));
            /* text/css: CSS tokens; text/less: plain text. */
            YAMD_CHECK_INT(code_kind_of(def, k_types, "color", 0), YAMD_SYNTAX_TYPE);
            YAMD_CHECK(code_expect_span_at(def, k_types, "#ff0000", YAMD_SYNTAX_NUMBER, 7));
            YAMD_CHECK_INT(code_kind_of(def, k_types, "1; color", 0), YAMD_SYNTAX_TEXT);
            YAMD_CHECK_INT(code_kind_of(def, k_types, "color", 1), YAMD_SYNTAX_TEXT);
            /* The div's type attr does not leak into the next script tag. */
            YAMD_CHECK_INT(code_kind_of(def, k_types, "var c", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_types, "3;", YAMD_SYNTAX_NUMBER, 1));
        }
    }

    /* ---- six nested template levels (the stack holds eight) ---- */
    {
        static const char k_deep[] = "let s = `a${`b${`c${`d${`e${`f${1}g`}e`}d`}c`}b`}a`;\n"
                                     "let after = 2;\n";
        def = code_lang("javascript");
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_deep));
            YAMD_CHECK(code_expect_span_at(def, k_deep, "1}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_deep, "g`", 0), YAMD_SYNTAX_STRING);
            YAMD_CHECK_INT(code_kind_of(def, k_deep, "let after", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_deep, "2;", YAMD_SYNTAX_NUMBER, 1));
        }
    }

    /* ---- user grammar flags for the two interpolation kinds ---- */
    {
        static const char k_gf[] = "name: flang\nkeyword: zed\nflags: fstring\n";
        static const char k_fs[] = "x = f\"a {zed + 1} b\"\n";
        static const char k_gh[] = "name: hlang\nkeyword: zed\nflags: hash_interp\n";
        static const char k_hs[] = "s = \"a #{zed + 2} b\"\n";
        yamd_syntax_clear_user();
        def = yamd_syntax_define(k_gf, strlen(k_gf));
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_fs));
            YAMD_CHECK_INT(code_kind_of(def, k_fs, "zed", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_fs, "1}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_fs, " b\"", 0), YAMD_SYNTAX_STRING);
        }
        def = yamd_syntax_define(k_gh, strlen(k_gh));
        YAMD_CHECK(def != NULL);
        if (def) {
            YAMD_CHECK(code_check_cover(def, k_hs));
            YAMD_CHECK_INT(code_kind_of(def, k_hs, "zed", 0), YAMD_SYNTAX_KEYWORD);
            YAMD_CHECK(code_expect_span_at(def, k_hs, "2}", YAMD_SYNTAX_NUMBER, 1));
            YAMD_CHECK_INT(code_kind_of(def, k_hs, " b\"", 0), YAMD_SYNTAX_STRING);
        }
        yamd_syntax_clear_user();
    }
}


/* TC-CODE-016: the language field and its completion list stay legible and
 * out of the code's way. The controls sit inside the card's header strip; with
 * room above the card, the completion list opens upward instead of covering
 * the code, and each completion is a left-aligned row (its label starts at the
 * left edge, not centred across the overlay). */

static void case_code_input_presentation(void) {
    char md[512], tmp[512];
    size_t used = 0, body;
    int i;
    yamd_app app;
    yamd_ui *ui;
    cui_rect in, py, rust;
    float block_top;
    unsigned char *fb;
    int x0, x1, y0, y1, ink = 0;

    for (i = 0; i < 8; i++)
        used += (size_t)snprintf(md + used, sizeof md - used, "Paragraph %02d\n\n", i);
    used += (size_t)snprintf(md + used, sizeof md - used,
                             "```python\nprint(1)\n```\n\nTail\n");
    if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
        YAMD_CHECK(0);
        return;
    }
    ui = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_test_temp_cleanup(tmp);
        return;
    }
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, md, used), 1);
    body = (size_t)(strstr(md, "print") - md) + 2;
    app.doc.caret = app.doc.anchor = body;
    code_frames(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.code_ui_editing, 1);
    in = code_ctrl_rect(ui, "code-language-input");
    YAMD_CHECK(in.w > 0.0f && in.h > 0.0f);

    code_click_at(&app, ui, in.x + in.w * 0.5f, in.y + in.h * 0.5f);
    YAMD_CHECK(cui_wants_keyboard(yamd_ui_ctx(ui)));
    code_tap_key(&app, ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    cui_input_text(yamd_ui_ctx(ui), "p");
    code_frames(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.code_suggest_shown, 1);
    YAMD_CHECK(app.shell.code_suggest_count >= 2);
    py = code_suggest_rect(ui, "python");
    YAMD_CHECK(py.w > 0.0f && py.h > 0.0f);

    /* The code block is well below the top, so the bar sits above it and the
     * list opens above the bar, leaving the block uncovered. */
    block_top = (float)((double)app.shell.canvas_y + app.shell.code_block_top -
                        yamd_doc_view_scroll_y(&app.shell.view));
    YAMD_CHECK(app.shell.code_block_top > 0.0);
    YAMD_CHECK(py.y + py.h <= in.y - 2.0f);
    YAMD_CHECK(py.y + py.h <= block_top + 0.5f);

    /* The completion row's label sits at the left of the row, not centred. */
    fb = (unsigned char *)malloc(900u * 650u * 4u);
    YAMD_CHECK(fb != NULL);
    if (fb) {
        memset(fb, 0, 900u * 650u * 4u);
        yamd_ui_render(ui, fb, 900, 650);
        x0 = (int)py.x + 4;
        x1 = (int)py.x + 60;
        y0 = (int)py.y + 5;
        y1 = (int)(py.y + py.h) - 5;
        for (i = y0; i < y1 && !ink; i++) {
            int x;
            for (x = x0; x < x1; x++) {
                const unsigned char *p = fb + ((size_t)i * 900u + (size_t)x) * 4u;
                if ((int)p[0] + (int)p[1] + (int)p[2] < 420) { ink = 1; break; }
            }
        }
        YAMD_CHECK_INT(ink, 1);
        free(fb);
    }

    /* A second match sits on its own row in the same list. */
    rust = code_suggest_rect(ui, "php");
    YAMD_CHECK(rust.w > 0.0f && rust.h > 0.0f);
    YAMD_CHECK(rust.y > py.y);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(tmp);
}

/* TC-CODE-017: clicking an empty code block puts the caret inside its card
 * body, not at the fence before it. An empty code line lays out a zero-width
 * run with src_end == src_start; hit testing must treat it as the line under
 * the pointer (the same zero-width run the caret drawer already accepts), and
 * the caret geometry it produces must sit inside the card's padded body. */
static void case_code_empty_hit(void) {
    yamd_ui *ui = yamd_ui_create(600, 400, 1.0f);
    yamd_doc_view view;
    static const char one[] = "Intro\n\n```python\n\n```\n\nTail\n";
    static const char two[] = "```python\n\n\n```\n";
    double left = 0.0, top = 0.0, width = 0.0, height = 0.0;
    double cx = 0.0, cy = 0.0, ch = 0.0, line_h;
    size_t content, hit = (size_t)-1;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, one, sizeof one - 1), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f), 0);
    YAMD_CHECK_INT((int)yamd_doc_view_block_count(&view), 3);
    line_h = (double)view.layout.font_size * (double)view.layout.line_height;
    YAMD_CHECK_INT(yamd_doc_view_code_block_box(&view, 1, &left, &top, &width, &height), 1);
    YAMD_CHECK(width > 100.0 && height > 80.0);
    {
        size_t bs = 0, be = 0;
        const yamd_md_node *node = yamd_md_block_at(view.md, 1, &bs, &be);
        YAMD_CHECK(node != NULL);
        content = node ? node->content_start : 0;
        YAMD_CHECK(content > bs && content < be);
    }

    /* A click in the middle of the empty code body returns the empty line's
     * own offset, not the block's fence start. */
    YAMD_CHECK_INT(yamd_doc_view_hit(&view, left + 120.0,
                                     top + YAMD_CODE_HEADER_HEIGHT + YAMD_CODE_PAD_Y + line_h * 0.5,
                                     &hit),
                   0);
    YAMD_CHECK_INT((int)hit, (int)content);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, hit, &cx, &cy, &ch), 0);
    YAMD_CHECK(cx > left + YAMD_CODE_PAD_X && cx < left + width);
    YAMD_CHECK(cy > top + YAMD_CODE_HEADER_HEIGHT && cy < top + height);
    YAMD_CHECK(ch > 1.0);
    yamd_doc_view_free(&view);

    /* Two empty lines: a click on the second picks the second line's offset,
     * and the caret drops one line below the first. */
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, two, sizeof two - 1), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f), 0);
    YAMD_CHECK_INT((int)yamd_doc_view_block_count(&view), 1);
    YAMD_CHECK_INT(yamd_doc_view_code_block_box(&view, 0, &left, &top, &width, &height), 1);
    {
        const yamd_md_node *node = yamd_md_block_at(view.md, 0, NULL, NULL);
        YAMD_CHECK(node != NULL);
        content = node ? node->content_start : 0;
    }
    YAMD_CHECK_INT(yamd_doc_view_hit(&view, left + 120.0,
                                     top + YAMD_CODE_HEADER_HEIGHT + YAMD_CODE_PAD_Y +
                                         line_h * 1.5,
                                     &hit),
                   0);
    YAMD_CHECK_INT((int)hit, (int)(content + 1));
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, hit, &cx, &cy, &ch), 0);
    YAMD_CHECK(cy > top + YAMD_CODE_HEADER_HEIGHT + line_h);
    yamd_doc_view_free(&view);

    /* Vertical caret movement crosses between the card and the paragraphs
     * above and below it, both for an empty card and a filled one. */
    {
        static const char blank_code[] = "Intro\n\n```python\n\n```\n\nTail\n";
        static const char filled[] = "Intro\n\n```python\nx = 1\ny = 2\n```\n\nTail\n";
        size_t in_code, out = 0, y2, tail;
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, blank_code, sizeof blank_code - 1), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f), 0);
        in_code = yamd_md_block_at(view.md, 1, NULL, NULL)->content_start;
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, in_code, -1, &out), 0);
        YAMD_CHECK(out < in_code);
        yamd_doc_view_free(&view);

        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, filled, sizeof filled - 1), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f), 0);
        y2 = (size_t)(strstr(filled, "y = 2") - filled) + 3;
        tail = (size_t)(strstr(filled, "Tail") - filled);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, y2, 1, &out), 0);
        YAMD_CHECK(out >= tail);
        in_code = yamd_md_block_at(view.md, 1, NULL, NULL)->content_start;
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, in_code, -1, &out), 0);
        YAMD_CHECK(out < in_code);
        yamd_doc_view_free(&view);
    }

    /* The same route through a real click on the window: pressing inside the
     * empty card body moves the model caret into the block so the canvas caret
     * is drawn in the body, not on the card edge. */
    {
        char tmp[512];
        yamd_app app;
        static const char doc[] = "Intro\n\n```python\n\n```\n\nTail\n";
        size_t want = 0, bs = 0, be = 0;
        float wx, wy;
        if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
            yamd_ui_destroy(ui);
            YAMD_CHECK(0);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, sizeof doc - 1), 1);
        app.doc.caret = app.doc.anchor = 0;
        code_frames(&app, ui, 2);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 1, &left, &top, &width,
                                                    &height),
                       1);
        {
            const yamd_md_node *node = yamd_md_block_at(app.shell.view.md, 1, &bs, &be);
            YAMD_CHECK(node != NULL);
            want = node ? node->content_start : 0;
        }
        wx = (float)((double)app.shell.canvas_x + left + 120.0);
        wy = (float)((double)app.shell.canvas_y + top -
                     yamd_doc_view_scroll_y(&app.shell.view) + YAMD_CODE_HEADER_HEIGHT +
                     YAMD_CODE_PAD_Y + line_h * 0.5);
        code_click_at(&app, ui, wx, wy);
        YAMD_CHECK_INT((int)app.doc.caret, (int)want);
        YAMD_CHECK(app.doc.caret > bs && app.doc.caret < be);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cx > left + YAMD_CODE_PAD_X && cx < left + width);
        YAMD_CHECK(cy > top + YAMD_CODE_HEADER_HEIGHT && cy < top + height);
        YAMD_CHECK_INT(app.shell.code_ui_visible, 1);
        /* And clicking the normal paragraph below takes the caret back out of
         * the code card. */
        {
            size_t tail = (size_t)(strstr(doc, "Tail") - doc);
            double tx = 0.0, ty = 0.0, th = 0.0;
            YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, tail, &tx, &ty, &th), 0);
            code_click_at(&app, ui, (float)((double)app.shell.canvas_x + tx + 8.0),
                          (float)((double)app.shell.canvas_y + ty -
                                  yamd_doc_view_scroll_y(&app.shell.view) + th * 0.5));
            YAMD_CHECK(app.doc.caret >= tail && app.doc.caret <= tail + 4);
            YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
            YAMD_CHECK(cy > top + height);
        }
        /* Clicking the paragraph above the card also leaves it. */
        {
            double ix = 0.0, iy = 0.0, ih = 0.0;
            YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, 2, &ix, &iy, &ih), 0);
            code_click_at(&app, ui, (float)((double)app.shell.canvas_x + ix),
                          (float)((double)app.shell.canvas_y + iy -
                                  yamd_doc_view_scroll_y(&app.shell.view) + ih * 0.5));
            YAMD_CHECK(app.doc.caret <= 5);
            YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
            YAMD_CHECK(cy < top);
        }
        /* Re-enter the card and use Down: the keyboard must cross the card's
         * bottom padding into the next paragraph. */
        wx = (float)((double)app.shell.canvas_x + left + 120.0);
        wy = (float)((double)app.shell.canvas_y + top -
                     yamd_doc_view_scroll_y(&app.shell.view) + YAMD_CODE_HEADER_HEIGHT +
                     YAMD_CODE_PAD_Y + line_h * 0.5);
        code_click_at(&app, ui, wx, wy);
        YAMD_CHECK_INT((int)app.doc.caret, (int)want);
        code_tap_key(&app, ui, CUI_KEY_DOWN, 0);
        YAMD_CHECK(app.doc.caret >= (size_t)(strstr(doc, "Tail") - doc));
        yamd_app_free(&app);
        yamd_test_temp_cleanup(tmp);
    }
    /* A fresh window: type a line into the empty block, then click the
     * paragraph below - the caret must leave the now non-empty card too. */
    {
        char tmp[512];
        yamd_app app;
        static const char doc[] = "Intro\n\n```python\n\n```\n\nTail\n";
        size_t want = 0, bs = 0, be = 0, tail;
        double bx = 0.0, by = 0.0, bw = 0.0, bh = 0.0;
        double tx = 0.0, ty = 0.0, th = 0.0;
        float wx, wy;
        if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
            yamd_ui_destroy(ui);
            YAMD_CHECK(0);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, sizeof doc - 1), 1);
        app.doc.caret = app.doc.anchor = 0;
        code_frames(&app, ui, 2);
        {
            const yamd_md_node *node = yamd_md_block_at(app.shell.view.md, 1, &bs, &be);
            YAMD_CHECK(node != NULL);
            want = node ? node->content_start : 0;
        }
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 1, &bx, &by, &bw, &bh), 1);
        wx = (float)((double)app.shell.canvas_x + bx + 120.0);
        wy = (float)((double)app.shell.canvas_y + by -
                     yamd_doc_view_scroll_y(&app.shell.view) + YAMD_CODE_HEADER_HEIGHT +
                     YAMD_CODE_PAD_Y + line_h * 0.5);
        code_click_at(&app, ui, wx, wy);
        YAMD_CHECK_INT((int)app.doc.caret, (int)want);
        cui_input_text(yamd_ui_ctx(ui), "abc");
        code_frames(&app, ui, 2);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Intro\n\n```python\nabc\n```\n\nTail\n");
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 1, &bx, &by, &bw, &bh), 1);
        tail = (size_t)(strstr(yamd_doc_text(&app.doc), "Tail") - yamd_doc_text(&app.doc));
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, tail, &tx, &ty, &th), 0);
        code_click_at(&app, ui, (float)((double)app.shell.canvas_x + tx + 8.0),
                      (float)((double)app.shell.canvas_y + ty -
                              yamd_doc_view_scroll_y(&app.shell.view) + th * 0.5));
        YAMD_CHECK(app.doc.caret >= tail && app.doc.caret <= tail + 4);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > by + bh);
        YAMD_CHECK_INT(app.shell.code_ui_visible, 0);
        /* Typing now edits the paragraph, not the folded-away language field. */
        {
            size_t at = app.doc.caret;
            const char *t = yamd_doc_text(&app.doc);
            YAMD_CHECK(at > 0 && at < app.doc.len && strncmp(t + at, "ail", 3) == 0);
            cui_input_text(yamd_ui_ctx(ui), "Q");
            code_frames(&app, ui, 2);
            t = yamd_doc_text(&app.doc);
            YAMD_CHECK(app.doc.len > 0 && t[at] == 'Q');
            YAMD_CHECK(strstr(t, "```python\nabc\n```") != NULL);
        }
        yamd_app_free(&app);
        yamd_test_temp_cleanup(tmp);
    }
    /* Scrolled window: the card sits mid-screen and leaving it by click must
     * account for the scroll offset. */
    {
        char tmp[512], md[4096];
        size_t n = 0, after;
        int i;
        yamd_app app;
        double bx = 0.0, by = 0.0, bw = 0.0, bh = 0.0;
        double tx = 0.0, ty = 0.0, th = 0.0;
        float wx, wy;
        for (i = 0; i < 20; i++)
            n += (size_t)snprintf(md + n, sizeof md - n, "Before %d\n\n", i);
        n += (size_t)snprintf(md + n, sizeof md - n, "```python\n\n```\n\n");
        for (i = 0; i < 20; i++)
            n += (size_t)snprintf(md + n, sizeof md - n, "After %d\n\n", i);
        if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
            yamd_ui_destroy(ui);
            YAMD_CHECK(0);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, md, n), 1);
        app.doc.caret = app.doc.anchor = 0;
        code_frames(&app, ui, 2);
        YAMD_CHECK_INT((int)yamd_doc_view_block_count(&app.shell.view), 41);
        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view,
                                               yamd_lazy_block_top(app.shell.view.lazy, 20) - 80.0),
                       0);
        code_frames(&app, ui, 2);
        YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 0.0);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 20, &bx, &by, &bw, &bh), 1);
        wx = (float)((double)app.shell.canvas_x + bx + 120.0);
        wy = (float)((double)app.shell.canvas_y + by -
                     yamd_doc_view_scroll_y(&app.shell.view) + YAMD_CODE_HEADER_HEIGHT +
                     YAMD_CODE_PAD_Y + line_h * 0.5);
        code_click_at(&app, ui, wx, wy);
        after = (size_t)(strstr(md, "After 0") - md);
        YAMD_CHECK(app.doc.caret >= after - 10 && app.doc.caret <= after + 7);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, after + 2, &tx, &ty, &th), 0);
        code_click_at(&app, ui, (float)((double)app.shell.canvas_x + tx),
                      (float)((double)app.shell.canvas_y + ty -
                              yamd_doc_view_scroll_y(&app.shell.view) + th * 0.5));
        YAMD_CHECK(app.doc.caret >= after && app.doc.caret <= after + 7);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > by + bh);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(tmp);
    }
    /* A document whose last block is a code card has no paragraph after it yet.
     * Clicking the blank area under the card (or pressing Down from its last
     * code row) must put the caret on that normal paragraph slot below the
     * card instead of snapping back into the last code line; typing there then
     * creates the paragraph. */
    {
        static const char only_code[] = "```python\nx = 1\ny = 2\n```\n";
        double doc_len = (double)(sizeof only_code - 1);
        size_t last_line, hit_out = 0, out = 0;
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, only_code, sizeof only_code - 1), 0);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f), 0);
        YAMD_CHECK_INT((int)yamd_doc_view_block_count(&view), 1);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&view, 0, &left, &top, &width, &height), 1);
        YAMD_CHECK_INT(yamd_doc_view_hit(&view, left + 120.0,
                                         top + height + 30.0, &hit_out),
                       0);
        YAMD_CHECK_INT((int)hit_out, (int)doc_len);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, hit_out, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > top + height);
        YAMD_CHECK(cx < left + YAMD_CODE_PAD_X + 1.0);
        last_line = (size_t)(strstr(only_code, "y = 2") - only_code) + 5;
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, last_line, 1, &out), 0);
        YAMD_CHECK_INT((int)out, (int)doc_len);
        YAMD_CHECK_INT(yamd_doc_view_move_line(&view, out, -1, &out), 0);
        YAMD_CHECK(out >= (size_t)(strstr(only_code, "y = 2") - only_code));
        YAMD_CHECK(out <= (size_t)(strstr(only_code, "y = 2") - only_code) + 5);
        yamd_doc_view_free(&view);
    }
    {
        char tmp[512];
        yamd_app app;
        static const char only_code[] = "```python\nx = 1\ny = 2\n```\n";
        size_t doc_len = sizeof only_code - 1;
        float wx, wy;
        if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
            yamd_ui_destroy(ui);
            YAMD_CHECK(0);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, only_code, sizeof only_code - 1), 1);
        app.doc.caret = app.doc.anchor = 0;
        code_frames(&app, ui, 2);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 0, &left, &top, &width,
                                                    &height),
                       1);
        wx = (float)((double)app.shell.canvas_x + left + 120.0);
        wy = (float)((double)app.shell.canvas_y + top -
                     yamd_doc_view_scroll_y(&app.shell.view) + height + 30.0);
        code_click_at(&app, ui, wx, wy);
        YAMD_CHECK_INT((int)app.doc.caret, (int)doc_len);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > top + height);
        YAMD_CHECK_INT(app.shell.code_ui_visible, 0);
        cui_input_text(yamd_ui_ctx(ui), "Hello");
        code_frames(&app, ui, 2);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "```python\nx = 1\ny = 2\n```\nHello");
        YAMD_CHECK_INT(app.shell.code_ui_visible, 0);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(tmp);
    }
    {
        char tmp[512];
        yamd_app app;
        static const char only_code[] = "```python\nx = 1\ny = 2\n```\n";
        size_t doc_len = sizeof only_code - 1, last_line =
            (size_t)(strstr(only_code, "y = 2") - only_code) + 3;
        float wx, wy;
        if (yamd_test_temp_dir(tmp, sizeof tmp) != 0) {
            yamd_ui_destroy(ui);
            YAMD_CHECK(0);
            return;
        }
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s/config.jsonc", tmp);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, only_code, sizeof only_code - 1), 1);
        app.doc.caret = app.doc.anchor = 0;
        code_frames(&app, ui, 2);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&app.shell.view, 0, &left, &top, &width,
                                                    &height),
                       1);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, last_line, &cx, &cy, &ch), 0);
        wx = (float)((double)app.shell.canvas_x + cx);
        wy = (float)((double)app.shell.canvas_y + cy -
                     yamd_doc_view_scroll_y(&app.shell.view) + ch * 0.5);
        code_click_at(&app, ui, wx, wy);
        YAMD_CHECK(app.doc.caret >= (size_t)(strstr(only_code, "y = 2") - only_code));
        code_tap_key(&app, ui, CUI_KEY_DOWN, 0);
        code_frames(&app, ui, 1);
        YAMD_CHECK_INT((int)app.doc.caret, (int)doc_len);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &cx, &cy, &ch), 0);
        YAMD_CHECK(cy > top + height);
        /* The pointer is still over the card so hover keeps its static header
         * controls visible, but the language field must not be in edit mode. */
        YAMD_CHECK_INT(app.shell.code_ui_editing, 0);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(tmp);
    }
    yamd_ui_destroy(ui);
}

/* FR-UI-001 / S4: six built-in named themes exist without external CSS files,
 * have opaque tokens and readable text, and compose with the user cascade. */
static void case_theme_builtin_six(void) {
    /* FR-UI-001, FR-UI-004 */
    static const char *const names[6] = { "github", "newsprint", "night",
                                          "pixyll", "whitey", "gothic" };
    yamd_theme themes[6];
    int i, j;
    for (i = 0; i < 6; i++) {
        size_t k;
        YAMD_CHECK_INT(yamd_theme_init_named(&themes[i], names[i]), 1);
        for (k = 0; k < YAMD_THEME_TOKEN_COUNT; k++)
            YAMD_CHECK_INT(themes[i].token[k].a, 255);
        YAMD_CHECK(yamd_theme_contrast(themes[i].token[YAMD_THEME_TEXT],
                                       themes[i].token[YAMD_THEME_BACKGROUND]) >= 4.5);
    }
    YAMD_CHECK_INT(yamd_theme_init_named(NULL, "github"), 0);
    YAMD_CHECK_INT(yamd_theme_init_named(&themes[0], "no-such-theme"), 0);
    YAMD_CHECK_INT(yamd_theme_init_named(&themes[0], NULL), 0);
    for (i = 0; i < 6; i++)
        for (j = i + 1; j < 6; j++)
            YAMD_CHECK(memcmp(themes[i].token, themes[j].token,
                              sizeof themes[i].token) != 0);
    /* Signature colours taken from Typora's official default theme sheets. */
    YAMD_CHECK(code_rgba_is(themes[1].token[YAMD_THEME_BACKGROUND], 0xf3, 0xf2, 0xee, 255));
    YAMD_CHECK(code_rgba_is(themes[1].token[YAMD_THEME_TEXT], 0x1f, 0x09, 0x09, 255));
    YAMD_CHECK(code_rgba_is(themes[1].token[YAMD_THEME_LINK], 0x06, 0x55, 0x88, 255));
    YAMD_CHECK(code_rgba_is(themes[2].token[YAMD_THEME_BACKGROUND], 0x0d, 0x11, 0x17, 255));
    YAMD_CHECK(code_rgba_is(themes[2].token[YAMD_THEME_TEXT], 0xc9, 0xd1, 0xd9, 255));
    YAMD_CHECK(code_rgba_is(themes[2].token[YAMD_THEME_HEADING], 0xf0, 0xf6, 0xfc, 255));
    YAMD_CHECK(code_rgba_is(themes[3].token[YAMD_THEME_LINK], 0x46, 0x3f, 0x5c, 255));
    YAMD_CHECK(code_rgba_is(themes[4].token[YAMD_THEME_LINK], 0x24, 0x84, 0xc1, 255));
    YAMD_CHECK(code_rgba_is(themes[4].token[YAMD_THEME_BACKGROUND], 0xfe, 0xfe, 0xfe, 255));
    YAMD_CHECK(code_rgba_is(themes[5].token[YAMD_THEME_LINK], 0x99, 0x00, 0x00, 255));
    YAMD_CHECK(code_rgba_is(themes[5].token[YAMD_THEME_BACKGROUND], 0xfc, 0xfc, 0xfc, 255));
    {
        yamd_theme def_light;
        yamd_theme_init(&def_light, YAMD_THEME_LIGHT);
        YAMD_CHECK(memcmp(themes[0].token, def_light.token,
                          sizeof def_light.token) == 0);
    }

    {
        char tmp[512], th[560], cfg[600], tp[700];
        yamd_settings st;
        yamd_app app;
        yamd_ui *ui;
        yamd_doc_view view;
        YAMD_CHECK_INT(yamd_test_temp_dir(tmp, sizeof tmp), 0);
        snprintf(th, sizeof th, "%s/themes", tmp);
        YAMD_CHECK(code_mkdir(th));
        snprintf(cfg, sizeof cfg, "%s/config.jsonc", tmp);
        yamd_settings_defaults(&st);
        st.auto_save_interval = 0;
        do { char *dst_p = st.light_theme; size_t mn = strlen("newsprint"); if (mn >= sizeof st.light_theme) mn = sizeof st.light_theme - 1; memcpy(dst_p, "newsprint", mn); dst_p[mn] = '\0'; } while (0);
        do { char *dst_p = st.dark_theme; size_t mn = strlen("night"); if (mn >= sizeof st.dark_theme) mn = sizeof st.dark_theme - 1; memcpy(dst_p, "night", mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_settings_save(&st, cfg), 1);
        ui = yamd_ui_create(900, 650, 1.0f);
        YAMD_CHECK(ui != NULL);
        if (ui) {
            yamd_app_init(&app);
            do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
            YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
            code_frames(&app, ui, 2);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_BACKGROUND],
                                    0xf3, 0xf2, 0xee, 255));
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_LINK],
                                    0x06, 0x55, 0x88, 255));
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TOGGLE_DARK), 1);
            code_frames(&app, ui, 3);
            YAMD_CHECK_INT(app.shell.view.theme.kind, YAMD_THEME_DARK);
            YAMD_CHECK(code_rgba_is(app.shell.view.theme.token[YAMD_THEME_BACKGROUND],
                                    0x0d, 0x11, 0x17, 255));
            yamd_app_free(&app);
            yamd_ui_destroy(ui);
        }
        /* A user CSS file still overrides its slot on top of the built-in base. */
        snprintf(tp, sizeof tp, "%s/pixyll.css", th);
        YAMD_CHECK(code_write_text(tp, "a { color: #123456; }\n"));
        yamd_doc_view_init(&view);
        yamd_doc_view_set_theme_files(&view, th, "pixyll", "gothic");
        yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
        YAMD_CHECK(code_rgba_is(view.theme.token[YAMD_THEME_LINK], 0x12, 0x34, 0x56, 255));
        YAMD_CHECK(code_rgba_is(view.theme.token[YAMD_THEME_BACKGROUND], 0xff, 0xff, 0xff, 255));
        yamd_doc_view_set_theme(&view, YAMD_THEME_DARK);
        YAMD_CHECK(code_rgba_is(view.theme.token[YAMD_THEME_BACKGROUND], 0xfc, 0xfc, 0xfc, 255));
        YAMD_CHECK(code_rgba_is(view.theme.token[YAMD_THEME_LINK], 0x99, 0x00, 0x00, 255));
        yamd_doc_view_free(&view);
        yamd_test_temp_cleanup(tmp);
    }
}

static void case_theme_typora_css_subset(void) {
    /* FR-UI-002 */
    static const char k_typora_css[] =
        "#write { background: #f3f2ee; color: #1f0909; font-size: 16px; line-height: 1.6; "
        "max-width: 860px; margin: 0 auto; }\n"
        "h1, h2, h3 { color: #1a1a1a; border-bottom: 1px solid #ccc; }\n"
        "a { color: #065588; text-decoration: none; }\n"
        "blockquote { border-left: 4px solid #bababa; border-left-color: #bababa; "
        "color: #656565; background: #ecebe7; }\n"
        "code, .md-fences { background-color: #dadada; color: #222222; }\n"
        "th { background-color: #e6e4de; border-color: #bababa; }\n"
        "hr { border-color: #c5c5c5; }\n"
        "::selection { background-color: #c8d8e8; }\n";
    yamd_theme t;
    yamd_theme_init(&t, YAMD_THEME_LIGHT);
    YAMD_CHECK(yamd_theme_apply_css(&t, k_typora_css, strlen(k_typora_css)) >= 10);
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_BACKGROUND], 0xf3, 0xf2, 0xee, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TEXT], 0x1f, 0x09, 0x09, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_HEADING], 0x1a, 0x1a, 0x1a, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_LINK], 0x06, 0x55, 0x88, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_QUOTE_BAR], 0xba, 0xba, 0xba, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TEXT_MUTED], 0x65, 0x65, 0x65, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_CODE_BACKGROUND], 0xda, 0xda, 0xda, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_TABLE_BORDER], 0xba, 0xba, 0xba, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_RULE], 0xc5, 0xc5, 0xc5, 255));
    YAMD_CHECK(code_rgba_is(t.token[YAMD_THEME_SELECTION_BACKGROUND], 0xc8, 0xd8, 0xe8, 255));
}

static double css_probe_lum(unsigned char v) {
    double c = v / 255.0;
    return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double css_probe_contrast(yamd_rgba a, yamd_rgba b) {
    double la = 0.2126 * css_probe_lum(a.r) + 0.7152 * css_probe_lum(a.g) +
                0.0722 * css_probe_lum(a.b);
    double lb = 0.2126 * css_probe_lum(b.r) + 0.7152 * css_probe_lum(b.g) +
                0.0722 * css_probe_lum(b.b);
    if (la < lb) {
        double t = la;
        la = lb;
        lb = t;
    }
    return (la + 0.05) / (lb + 0.05);
}

static void css_probe_hex(const yamd_theme *t, yamd_theme_token tok, char out[8]) {
    snprintf(out, 8, "#%02x%02x%02x", t->token[tok].r, t->token[tok].g, t->token[tok].b);
}

static void case_theme_official_css_cascade(void) {
    static const char *const k_names[6] = {
        "github", "newsprint", "night", "pixyll", "whitey", "gothic"
    };
    const char *dir = getenv("YAMD_TYPORA_THEMES_DIR");
    int i;
    if (!dir || !dir[0]) {
        YAMD_CHECK(1);
        return;
    }
    for (i = 0; i < 6; i++) {
        yamd_theme t, tl;
        char bg[8], tx[8], hd[8], ln[8], cb[8], ct[8], qb[8], tb[8], sb[8];
        double cr;
        int n = 0, nf = 0;
        yamd_theme_init_named(&t, k_names[i]);
        n = yamd_theme_load_cascade(&t, dir, k_names[i]);
        {
            char path[1200];
            snprintf(path, sizeof path, "%s/%s.css", dir, k_names[i]);
            yamd_theme_init(&tl, YAMD_THEME_LIGHT);
            nf = yamd_theme_apply_file(&tl, path);
        }
        YAMD_CHECK(n >= 5);
        YAMD_CHECK_INT(n, nf);
        YAMD_CHECK(t.token[YAMD_THEME_BACKGROUND].a == 255);
        YAMD_CHECK(t.token[YAMD_THEME_TEXT].a == 255);
        cr = css_probe_contrast(t.token[YAMD_THEME_BACKGROUND], t.token[YAMD_THEME_TEXT]);
        YAMD_CHECK(cr >= 4.5);
        css_probe_hex(&t, YAMD_THEME_BACKGROUND, bg);
        css_probe_hex(&t, YAMD_THEME_TEXT, tx);
        css_probe_hex(&t, YAMD_THEME_HEADING, hd);
        css_probe_hex(&t, YAMD_THEME_LINK, ln);
        css_probe_hex(&t, YAMD_THEME_CODE_BACKGROUND, cb);
        css_probe_hex(&t, YAMD_THEME_CODE_TEXT, ct);
        css_probe_hex(&t, YAMD_THEME_QUOTE_BAR, qb);
        css_probe_hex(&t, YAMD_THEME_TABLE_BORDER, tb);
        css_probe_hex(&t, YAMD_THEME_SELECTION_BACKGROUND, sb);
        printf("THEME_CSS_MEASURE name=%s decls=%d contrast=%.2f BG=%s TEXT=%s HEAD=%s LINK=%s "
               "CODE_BG=%s CODE_TX=%s QBAR=%s TBL_BD=%s SEL=%s\n",
               k_names[i], n, cr, bg, tx, hd, ln, cb, ct, qb, tb, sb);
        fflush(stdout);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-CODE-001", "核心语言高亮：30 种语言样例的词法分类、布局着色与主题解析", 4,
      case_code_core_languages },
    { "TC-CODE-002", "自定义语法：从定义与 grammars 目录加载后高亮、extends 继承、别名不区分大小写", 1,
      case_code_custom_syntax },
    { "TC-CODE-003", "语言清单：Typora 列出的语言与别名全部识别，大小写与附加信息不敏感", 1,
      case_code_language_list },
    { "TC-CODE-004", "增量高亮：修改第 100 行只重扫该行，注释状态恢复即停，与全量结果一致", 1,
      case_code_incremental },
    { "TC-CODE-005", "高亮性能：5000 行代码块先显示纯文本、完整高亮不超过 50 毫秒、几何不变", 6,
      case_code_highlight_performance },
    { "TC-CODE-006", "嵌套代码块：引用内代码块走后台缓存与路径增量编辑", 5,
      case_code_nested_blocks },
    { "TC-CODE-007", "缓存生命周期：块数变化后索引移位保留会话、移出视口淘汰并重新高亮", 5,
      case_code_cache_remap_evict },
    { "TC-CODE-008", "待处理编辑：高亮任务未完成时编辑不从零重扫、同帧接管会话并着色", 5,
      case_code_pending_edit },
    { "TC-CODE-009", "代码块控件：语言输入框改写围栏信息串、语法补全外的非法值拒绝、移出收起为标签、复制代码与只读", 3,
      case_code_block_controls },
    { "TC-CODE-010", "Ctrl+Shift+K 插入空代码块：空白替换/段落分隔/围栏拒绝、默认语言与上次语言、配置持久化、快捷键与只读", 4,
      case_code_insert_default_language },
    { "TC-CODE-011", "语言补全：聚焦输入框按前缀列出语言（不区分大小写）、点击应用并记录上次语言、无匹配/空串/未聚焦隐藏", 4,
      case_code_language_completion },
    { "TC-CODE-012", "代码块行号与自动换行：行号关闭无槽位、换行按列宽拆行且只首行编号、语法着色跨行切片、配置加载应用到视图", 4,
      case_code_layout_options },
    { "TC-CODE-013", "更深词法：块注释嵌套、模板字符串插值（嵌套/跨行/转义）、HTML 内嵌 JS/CSS 跨行与大小写", 1,
      case_code_deeper_lexing },
    { "TC-CODE-014", "主题文件代码配色与文档令牌：CSS 子集解析/颜色/变量/选择器/渐变/层叠、主题名选择与热重载", 1,
      case_code_theme_colors },
    { "TC-CODE-015", "更深词法限制补齐：Python f-string、Ruby 插值、HTML type 属性与 8 层嵌套模板", 1,
      case_code_fstring_type },
    { "TC-CODE-016", "代码语言输入框呈现：补全列表在块上方且有空间时向上展开、不遮挡代码块，补全项左对齐", 3,
      case_code_input_presentation },
    { "TC-CODE-017", "空代码块点击命中：点击空行落到代码框内的空行偏移，光标绘制在卡片正文内，多空行逐行命中", 3,
      case_code_empty_hit },
    { "TC-THEME-001", "内置 6 主题：github/newsprint/night/pixyll/whitey/gothic 调色板独立可用、对比度合格、设置端到端加载与用户 CSS 覆盖（FR-UI-001）", 4,
      case_theme_builtin_six },
    { "TC-THEME-002", "Typora 官方主题 CSS 颜色选择器子集：正文/标题/链接/引用/代码/表格/分割线/选区映射且几何属性安全忽略", 2,
      case_theme_typora_css_subset },
    { "TC-THEME-003", "Typora 官方 6 主题 CSS 文件层叠导入：声明数一致、令牌不透明、正文对比度达标（设置 YAMD_TYPORA_THEMES_DIR 启用外部样本实测）", 4,
      case_theme_official_css_cascade }
};

const yamd_test_suite yamd_suite_code = { "code", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0]) };
