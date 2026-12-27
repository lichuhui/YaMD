/* FR-UI-009: theme compatibility report — unapplied rules/declarations of a
 * Typora-style CSS subset, counted and explained consistently with the
 * importer `yamd_theme_apply_css`. */

#include "test.h"

#include "service/theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int rgba_eq(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int rgba_is(yamd_rgba c, unsigned r, unsigned g, unsigned b, unsigned a) {
    return c.r == (unsigned char)r && c.g == (unsigned char)g &&
           c.b == (unsigned char)b && c.a == (unsigned char)a;
}

static int bytes_are(const unsigned char *p, size_t n, unsigned char v) {
    size_t i;
    for (i = 0; i < n; i++)
        if (p[i] != v) return 0;
    return 1;
}

static const yamd_theme_compat_item *find_item(const yamd_theme_compat_report *r,
                                                yamd_theme_compat_reason reason,
                                                const char *selector, const char *property) {
    int i, n;
    if (!r) return NULL;
    n = r->item_count;
    if (n > YAMD_THEME_COMPAT_REPORT_CAPACITY) n = YAMD_THEME_COMPAT_REPORT_CAPACITY;
    for (i = 0; i < n; i++) {
        const yamd_theme_compat_item *it = &r->items[i];
        if (it->reason != reason) continue;
        if (selector && strcmp(it->selector, selector) != 0) continue;
        if (property && strcmp(it->property, property) != 0) continue;
        return it;
    }
    return NULL;
}

static int report_invariants_hold(const yamd_theme_compat_report *r) {
    int i, n;
    if (!r) return 0;
    if (r->applied_rules + r->partial_rules + r->not_applied_rules != r->total_rules) return 0;
    if (r->applied_declarations + r->not_applied_declarations != r->total_declarations) return 0;
    if (r->item_count < 0 || r->item_count > YAMD_THEME_COMPAT_REPORT_CAPACITY) return 0;
    if (r->overflow_count < 0) return 0;
    if (r->unsupported_selector_count + r->unsupported_property_count +
            r->invalid_value_count + r->at_rule_count !=
        r->item_count + r->overflow_count)
        return 0;
    if (r->import_count < 0 || r->import_count > r->at_rule_count) return 0;
    for (i = 0, n = r->item_count; i < n; i++) {
        const yamd_theme_compat_item *it = &r->items[i];
        if (it->reason == YAMD_THEME_COMPAT_APPLIED) return 0;
        if (!memchr(it->selector, '\0', sizeof it->selector)) return 0;
        if (!memchr(it->property, '\0', sizeof it->property)) return 0;
        if (!memchr(it->value, '\0', sizeof it->value)) return 0;
    }
    return 1;
}

static void case_m11t_mixed_css_report(void) {
    /* FR-UI-009 */
    static const char k_css[] =
        "/* theme compatibility sample */\n"                                          /* line 1 */
        "@import \"night.css\";\n"                                                     /* line 2 */
        "body { color: #336699; background-color: #fafafa; }\n"                         /* line 3 */
        "#write { color: #223344; }\n"                                                  /* line 4 */
        "h1 { color: #112233; text-shadow: 0 1px 2px #000; transform: scale(1.1); }\n"  /* line 5 */
        ".custom-card { color: #445566; padding: 4px; }\n"                              /* line 6 */
        "@media screen {\n"                                                            /* line 7 */
        "  h1 { color: #ff0000; }\n"                                                   /* line 8 */
        "  .inside-media { color: #00ff00; }\n"                                        /* line 9 */
        "}\n"                                                                          /* line 10 */
        "a { color: #0000ee; }\n";                                                     /* line 11 */
    yamd_theme_compat_report r;
    yamd_theme t, base;
    const yamd_theme_compat_item *it;
    char text[8192];
    int n;

    yamd_theme_compat_report_init(&r);
    YAMD_CHECK_INT(yamd_theme_analyze_css(k_css, strlen(k_css), &r), 1);
    YAMD_CHECK(report_invariants_hold(&r));

    YAMD_CHECK_INT(r.total_rules, 7);
    YAMD_CHECK_INT(r.applied_rules, 3);
    YAMD_CHECK_INT(r.partial_rules, 1);
    YAMD_CHECK_INT(r.not_applied_rules, 3);

    YAMD_CHECK_INT(r.total_declarations, 9);
    YAMD_CHECK_INT(r.applied_declarations, 5);
    YAMD_CHECK_INT(r.not_applied_declarations, 4);

    YAMD_CHECK_INT(r.at_rule_count, 2);
    YAMD_CHECK_INT(r.import_count, 1);
    YAMD_CHECK_INT(r.unsupported_property_count, 3);
    YAMD_CHECK_INT(r.unsupported_selector_count, 1);
    YAMD_CHECK_INT(r.invalid_value_count, 0);
    YAMD_CHECK_INT(r.item_count, 6);
    YAMD_CHECK_INT(r.overflow_count, 0);

    it = find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, "h1", "text-shadow");
    YAMD_CHECK(it != NULL);
    if (it) YAMD_CHECK_INT(it->line, 5);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, "h1", "transform") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, ".custom-card", "padding") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, ".custom-card", "color") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE, NULL, "@import") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE, "@media screen", "@media") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_INVALID_VALUE, NULL, NULL) == NULL);

    /* Importer cross-check: applied count and tokens match, ignored pieces do not leak. */
    yamd_theme_init(&base, YAMD_THEME_LIGHT);
    t = base;
    YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css, strlen(k_css)), r.applied_declarations);
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_TEXT], 0x22, 0x33, 0x44, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_BACKGROUND], 0xfa, 0xfa, 0xfa, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x11, 0x22, 0x33, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_LINK], 0x00, 0x00, 0xee, 255));
    YAMD_CHECK(rgba_eq(t.token[YAMD_THEME_QUOTE_BAR], base.token[YAMD_THEME_QUOTE_BAR]));

    memset(text, 0, sizeof text);
    n = yamd_theme_compat_report_format(&r, text, sizeof text);
    YAMD_CHECK(n > 0);
    YAMD_CHECK((size_t)n < sizeof text);
    YAMD_CHECK_INT(strlen(text), (size_t)n);
    YAMD_CHECK(strstr(text, "total=7") != NULL);
    YAMD_CHECK(strstr(text, "total=9") != NULL);
    YAMD_CHECK(strstr(text, "text-shadow") != NULL);
    YAMD_CHECK(strstr(text, "transform") != NULL);
    YAMD_CHECK(strstr(text, ".custom-card") != NULL);
    YAMD_CHECK(strstr(text, "@import") != NULL);
    YAMD_CHECK(strstr(text, "@media") != NULL);
    YAMD_CHECK(strstr(text, "unsupported property: text-shadow (selector: h1)") != NULL);
    YAMD_CHECK(strstr(text, "unsupported property") != NULL);
    YAMD_CHECK(strstr(text, "unsupported selector") != NULL);
    YAMD_CHECK(strstr(text, "unsupported at-rule") != NULL);
}

static void case_m11t_parse_boundaries(void) {
    /* FR-UI-009 */
    static const char k_css[] =
        "\r\n/* fake { h9 { color: #bad; } ; } */\r\n"
        "h1, .cm-keyword, .missing-sel {\r\n"
        "  Color : #123456 /* trailing */ ;;; ;\r\n"
        "}\r\n"
        "#write { background-color: #abcdef }\r\n"
        "blockquote, td { border-left-color: #445566 }\r\n"
        ":root { --main: #102030 }\r\n"
        ".cm-comment { color: var(--main) }\r\n"
        "h2 { color: notacolor; }\r\n"
        ";; ;\r\n";
    yamd_theme_compat_report r;
    yamd_theme t;
    const yamd_theme_compat_item *it;

    YAMD_CHECK_INT(yamd_theme_analyze_css(k_css, strlen(k_css), &r), 1);
    YAMD_CHECK(report_invariants_hold(&r));

    YAMD_CHECK_INT(r.total_rules, 6);
    YAMD_CHECK_INT(r.applied_rules, 4);
    YAMD_CHECK_INT(r.partial_rules, 1);
    YAMD_CHECK_INT(r.not_applied_rules, 1);

    YAMD_CHECK_INT(r.total_declarations, 6);
    YAMD_CHECK_INT(r.applied_declarations, 5);
    YAMD_CHECK_INT(r.not_applied_declarations, 1);

    YAMD_CHECK_INT(r.unsupported_selector_count, 1);
    YAMD_CHECK_INT(r.invalid_value_count, 1);
    YAMD_CHECK_INT(r.item_count, 2);
    YAMD_CHECK_INT(r.overflow_count, 0);

    it = find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, ".missing-sel", "color");
    YAMD_CHECK(it != NULL);
    if (it) YAMD_CHECK_INT(it->line, 3);
    it = find_item(&r, YAMD_THEME_COMPAT_INVALID_VALUE, "h2", "color");
    YAMD_CHECK(it != NULL);
    if (it) {
        YAMD_CHECK_STR(it->value, "notacolor");
        YAMD_CHECK_INT(it->line, 10);
    }

    yamd_theme_init(&t, YAMD_THEME_LIGHT);
    YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css, strlen(k_css)), 4);
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x12, 0x34, 0x56, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 0x12, 0x34, 0x56, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_BACKGROUND], 0xab, 0xcd, 0xef, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_QUOTE_BAR], 0x44, 0x55, 0x66, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_TABLE_BORDER], 0x44, 0x55, 0x66, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_CODE_COMMENT], 0x10, 0x20, 0x30, 255));
}

static void case_m11t_cross_verify_importer(void) {
    /* FR-UI-009 */
    static const char k_css[] =
        "body { color: #101112; background-color: #202122; }\n"
        "#write h3 { color: #303132; }\n"
        ".cm-s-inner .cm-keyword { color: #404142; }\n"
        "blockquote { border-left-color: #505152; background: #606162; }\n"
        "::selection { background-color: #707172; }\n"
        "::selection { color: #808182; }\n"
        "th { color: #909192; }\n"
        "td { background-color: #a0a1a2; }\n"
        "hr { color: #b0b1b2; }\n"
        ".unknown-widget { color: #c0c1c2; }\n"
        "h1 { font-size: 20px; line-height: 1.5; color: notacolor; }\n";
    static const int k_changed[8] = {
        YAMD_THEME_TEXT, YAMD_THEME_BACKGROUND, YAMD_THEME_HEADING, YAMD_THEME_CODE_KEYWORD,
        YAMD_THEME_QUOTE_BAR, YAMD_THEME_QUOTE_BACKGROUND, YAMD_THEME_SELECTION_BACKGROUND,
        YAMD_THEME_RULE
    };
    yamd_theme_compat_report r;
    yamd_theme t, base;
    int i, j;

    YAMD_CHECK_INT(yamd_theme_analyze_css(k_css, strlen(k_css), &r), 1);
    YAMD_CHECK(report_invariants_hold(&r));
    YAMD_CHECK_INT(r.total_rules, 11);
    YAMD_CHECK_INT(r.applied_rules, 6);
    YAMD_CHECK_INT(r.partial_rules, 0);
    YAMD_CHECK_INT(r.not_applied_rules, 5);
    YAMD_CHECK_INT(r.total_declarations, 15);
    YAMD_CHECK_INT(r.applied_declarations, 8);
    YAMD_CHECK_INT(r.not_applied_declarations, 7);
    YAMD_CHECK_INT(r.unsupported_selector_count, 4);
    YAMD_CHECK_INT(r.unsupported_property_count, 2);
    YAMD_CHECK_INT(r.invalid_value_count, 1);
    YAMD_CHECK_INT(r.item_count, 7);

    yamd_theme_init(&base, YAMD_THEME_LIGHT);
    t = base;
    /* Exact agreement with the importer's own applied-declaration count. */
    YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_css, strlen(k_css)), r.applied_declarations);

    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_TEXT], 0x10, 0x11, 0x12, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_BACKGROUND], 0x20, 0x21, 0x22, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x30, 0x31, 0x32, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 0x40, 0x41, 0x42, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_QUOTE_BAR], 0x50, 0x51, 0x52, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_QUOTE_BACKGROUND], 0x60, 0x61, 0x62, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_SELECTION_BACKGROUND], 0x70, 0x71, 0x72, 255));
    YAMD_CHECK(rgba_is(t.token[YAMD_THEME_RULE], 0xb0, 0xb1, 0xb2, 255));

    /* Every token not listed as applied must remain byte-for-byte untouched. */
    for (i = 0; i < YAMD_THEME_TOKEN_COUNT; i++) {
        int expected_change = 0;
        for (j = 0; j < 8; j++)
            if (k_changed[j] == i) expected_change = 1;
        if (!expected_change) YAMD_CHECK(rgba_eq(t.token[i], base.token[i]));
    }

    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, "::selection", "color") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, "th", "color") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, "td", "background-color") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, ".unknown-widget", "color") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, "h1", "font-size") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY, "h1", "line-height") != NULL);
    YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_INVALID_VALUE, "h1", "color") != NULL);
}

static void case_m11t_overflow_stress_canary(void) {
    /* FR-UI-009 */
    typedef struct guard {
        unsigned char before[64];
        yamd_theme_compat_report r;
        unsigned char after[64];
    } guard;
    enum { N_RULES = 300, BUF_CAP = 65536 };
    guard g;
    size_t used = 0;
    char *css = NULL;
    char probe[64];
    char *full = NULL;
    int i, need;

    memset(&g, 0x5A, sizeof g);
    yamd_theme_compat_report_init(&g.r);

    css = (char *)malloc(BUF_CAP);
    YAMD_CHECK(css != NULL);
    if (!css) return;
    for (i = 0; i < N_RULES; i++) {
        int written;
        if ((i % 2) == 0)
            written = snprintf(css + used, (size_t)BUF_CAP - used,
                               ".missing-%d { color: #112233; }\n", i);
        else
            written = snprintf(css + used, (size_t)BUF_CAP - used,
                               "h1 { custom-prop-%d: 12px; }\n", i);
        YAMD_CHECK(written > 0 && (size_t)written < (size_t)BUF_CAP - used);
        if (written < 0 || (size_t)written >= (size_t)BUF_CAP - used) break;
        used += (size_t)written;
    }

    YAMD_CHECK_INT(yamd_theme_analyze_css(css, used, &g.r), 1);
    YAMD_CHECK(report_invariants_hold(&g.r));
    YAMD_CHECK_INT(YAMD_THEME_COMPAT_REPORT_CAPACITY, 128);
    YAMD_CHECK_INT(g.r.total_rules, N_RULES);
    YAMD_CHECK_INT(g.r.not_applied_rules, N_RULES);
    YAMD_CHECK_INT(g.r.applied_rules, 0);
    YAMD_CHECK_INT(g.r.partial_rules, 0);
    YAMD_CHECK_INT(g.r.total_declarations, N_RULES);
    YAMD_CHECK_INT(g.r.not_applied_declarations, N_RULES);
    YAMD_CHECK_INT(g.r.applied_declarations, 0);
    YAMD_CHECK_INT(g.r.unsupported_selector_count, N_RULES / 2);
    YAMD_CHECK_INT(g.r.unsupported_property_count, N_RULES / 2);
    YAMD_CHECK_INT(g.r.item_count, YAMD_THEME_COMPAT_REPORT_CAPACITY);
    YAMD_CHECK_INT(g.r.overflow_count, N_RULES - YAMD_THEME_COMPAT_REPORT_CAPACITY);

    for (i = 0; i < g.r.item_count; i++) {
        yamd_theme_compat_reason rsn = g.r.items[i].reason;
        YAMD_CHECK(rsn == YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR ||
                   rsn == YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY);
        YAMD_CHECK(g.r.items[i].selector[0] != '\0');
        YAMD_CHECK(g.r.items[i].property[0] != '\0');
    }

    /* Canary bytes surrounding the report must never be overwritten. */
    YAMD_CHECK(bytes_are(g.before, sizeof g.before, 0x5A));
    YAMD_CHECK(bytes_are(g.after, sizeof g.after, 0x5A));

    need = yamd_theme_compat_report_format(&g.r, probe, sizeof probe);
    YAMD_CHECK(need > (int)sizeof probe);
    YAMD_CHECK(bytes_are(g.after, sizeof g.after, 0x5A));

    full = (char *)malloc((size_t)need + 1);
    YAMD_CHECK(full != NULL);
    if (full) {
        YAMD_CHECK_INT(yamd_theme_compat_report_format(&g.r, full, (size_t)need + 1), need);
        YAMD_CHECK_INT(strlen(full), (size_t)need);
        YAMD_CHECK(strstr(full, "overflow=172") != NULL);
        YAMD_CHECK(strstr(full, "more unapplied detail(s) omitted") != NULL);
        free(full);
    }

    {
        yamd_theme t;
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, css, used), 0);
    }
    YAMD_CHECK(bytes_are(g.before, sizeof g.before, 0x5A));
    YAMD_CHECK(bytes_are(g.after, sizeof g.after, 0x5A));
    free(css);
}

static void case_m11t_format_limits_and_null(void) {
    /* FR-UI-009 */
    static const char k_css[] =
        "h1 { text-shadow: 1px; color: notacolor; } .unknown-x { color: #123456; }";
    typedef struct buf_guard32 {
        unsigned char pre[16];
        char buf[32];
        unsigned char post[16];
    } buf_guard32;
    buf_guard32 small;
    yamd_theme_compat_report r;
    char *full = NULL, *tight = NULL, one[1];
    char empty_text[512], zero_cap[1];
    int need, need_one, need_zero, need_tight;

    memset(&small, 0xA5, sizeof small);
    YAMD_CHECK_INT(yamd_theme_analyze_css(k_css, strlen(k_css), &r), 1);

    need = yamd_theme_compat_report_format(&r, small.buf, sizeof small.buf);
    YAMD_CHECK(need > (int)sizeof small.buf);
    YAMD_CHECK_INT(small.buf[sizeof small.buf - 1], '\0');
    YAMD_CHECK(small.buf[0] != '\0');
    YAMD_CHECK(bytes_are(small.pre, sizeof small.pre, 0xA5));
    YAMD_CHECK(bytes_are(small.post, sizeof small.post, 0xA5));

    need_one = yamd_theme_compat_report_format(&r, one, 1);
    YAMD_CHECK_INT(need_one, need);
    YAMD_CHECK_INT(one[0], '\0');

    zero_cap[0] = 'Z';
    need_zero = yamd_theme_compat_report_format(&r, zero_cap, 0);
    YAMD_CHECK_INT(need_zero, need);
    YAMD_CHECK_INT(zero_cap[0], 'Z');

    full = (char *)malloc((size_t)need + 1);
    YAMD_CHECK(full != NULL);
    if (full) {
        YAMD_CHECK_INT(yamd_theme_compat_report_format(&r, full, (size_t)need + 1), need);
        YAMD_CHECK_INT(strlen(full), (size_t)need);
        YAMD_CHECK(strstr(full, "unsupported property: text-shadow") != NULL);
        YAMD_CHECK(strstr(full, "invalid value") != NULL);
        free(full);
    }
    /* Exact-size buffer without room for the last byte still NUL-terminates safely. */
    tight = (char *)malloc((size_t)need);
    YAMD_CHECK(tight != NULL);
    if (tight) {
        memset(tight, 0x7B, (size_t)need);
        YAMD_CHECK_INT(yamd_theme_compat_report_format(&r, tight, (size_t)need), need);
        YAMD_CHECK_INT(tight[need - 1], '\0');
        YAMD_CHECK(tight[0] != '\0');
        need_tight = need - 1;
        YAMD_CHECK((size_t)need_tight < (size_t)need);
        free(tight);
    }

    /* NULL parameter safety. */
    yamd_theme_compat_report_init(NULL);
    YAMD_CHECK_INT(yamd_theme_analyze_css(NULL, 0, &r), 0);
    YAMD_CHECK_INT(r.total_rules, 0);
    YAMD_CHECK_INT(r.item_count, 0);
    YAMD_CHECK_INT(yamd_theme_analyze_css(k_css, strlen(k_css), NULL), 0);

    memset(&small, 0xA5, sizeof small);
    YAMD_CHECK_INT(yamd_theme_compat_report_format(NULL, small.buf, sizeof small.buf), 0);
    YAMD_CHECK_INT(small.buf[0], '\0');
    YAMD_CHECK(bytes_are(small.pre, sizeof small.pre, 0xA5));
    YAMD_CHECK(bytes_are(small.post, sizeof small.post, 0xA5));
    YAMD_CHECK_INT(yamd_theme_compat_report_format(&r, NULL, 0), 0);

    /* Empty CSS and comment-only CSS produce an all-zero report. */
    yamd_theme_compat_report_init(&r);
    YAMD_CHECK(report_invariants_hold(&r));
    YAMD_CHECK_INT(yamd_theme_analyze_css("", 0, &r), 1);
    YAMD_CHECK_INT(r.total_rules, 0);
    YAMD_CHECK_INT(r.applied_rules, 0);
    YAMD_CHECK_INT(r.partial_rules, 0);
    YAMD_CHECK_INT(r.not_applied_rules, 0);
    YAMD_CHECK_INT(r.total_declarations, 0);
    YAMD_CHECK_INT(r.applied_declarations, 0);
    YAMD_CHECK_INT(r.not_applied_declarations, 0);
    YAMD_CHECK_INT(r.item_count, 0);
    YAMD_CHECK_INT(r.overflow_count, 0);
    YAMD_CHECK_INT(r.at_rule_count, 0);
    YAMD_CHECK_INT(r.import_count, 0);

    {
        static const char k_only_comment[] = "  /* comment only */\r\n ";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_only_comment, strlen(k_only_comment), &r), 1);
    }
    YAMD_CHECK_INT(r.total_rules, 0);
    YAMD_CHECK_INT(r.total_declarations, 0);
    YAMD_CHECK_INT(r.item_count, 0);
    need_tight = yamd_theme_compat_report_format(&r, empty_text, sizeof empty_text);
    YAMD_CHECK(need_tight > 0 && (size_t)need_tight < sizeof empty_text);
    YAMD_CHECK(strstr(empty_text, "total=0") != NULL);
}

static void case_m11t_at_rules_and_malformed(void) {
    /* FR-UI-009 */
    yamd_theme_compat_report r;
    yamd_theme t, base;

    /* `@font-face` block skipped whole; inner font-family/src are not top-level declarations. */
    {
        static const char k_font[] =
            "@font-face { font-family: \"My Font\"; src: url(\"a.woff2\"); }\n"
            "h2 { color: #123abc; }\n";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_font, strlen(k_font), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 2);
        YAMD_CHECK_INT(r.applied_rules, 1);
        YAMD_CHECK_INT(r.not_applied_rules, 1);
        YAMD_CHECK_INT(r.total_declarations, 1);
        YAMD_CHECK_INT(r.applied_declarations, 1);
        YAMD_CHECK_INT(r.not_applied_declarations, 0);
        YAMD_CHECK_INT(r.at_rule_count, 1);
        YAMD_CHECK_INT(r.import_count, 0);
        YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE, NULL, "@font-face") != NULL);
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_font, strlen(k_font)), 1);
        YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x12, 0x3a, 0xbc, 255));
    }

    /* `:root` direct colour ignored, custom property drives `var()`. */
    {
        static const char k_root[] =
            ":root { color: #ff0000; --x: #010203; }\n"
            ".cm-keyword { color: var(--x); }\n";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_root, strlen(k_root), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 2);
        YAMD_CHECK_INT(r.applied_rules, 1);
        YAMD_CHECK_INT(r.partial_rules, 1);
        YAMD_CHECK_INT(r.not_applied_rules, 0);
        YAMD_CHECK_INT(r.total_declarations, 3);
        YAMD_CHECK_INT(r.applied_declarations, 2);
        YAMD_CHECK_INT(r.not_applied_declarations, 1);
        YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, ":root", "color") != NULL);
        yamd_theme_init(&base, YAMD_THEME_LIGHT);
        t = base;
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_root, strlen(k_root)), 1);
        YAMD_CHECK(rgba_eq(t.token[YAMD_THEME_TEXT], base.token[YAMD_THEME_TEXT]));
        YAMD_CHECK(rgba_is(t.token[YAMD_THEME_CODE_KEYWORD], 0x01, 0x02, 0x03, 255));
    }

    /* Unclosed comments, stray braces and top-level semicolons do not loop or invent rules. */
    {
        static const char k_junk[] = "}}}; ;; } /* unclosed { h1 { color: red; } ";
        static const char k_frag[] = "a; h1 { color: #010203; }";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_junk, strlen(k_junk), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 0);
        YAMD_CHECK_INT(r.total_declarations, 0);
        YAMD_CHECK_INT(r.item_count, 0);
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_frag, strlen(k_frag), &r), 1);
        YAMD_CHECK_INT(r.total_rules, 1);
        YAMD_CHECK_INT(r.total_declarations, 1);
        YAMD_CHECK_INT(r.applied_declarations, 1);
    }

    /* Semicolons/braces inside quoted values and missing final semicolon. */
    {
        static const char k_quote[] = "body { color: \"; }\"; background: #445566 }";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_quote, strlen(k_quote), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 1);
        YAMD_CHECK_INT(r.partial_rules, 1);
        YAMD_CHECK_INT(r.total_declarations, 2);
        YAMD_CHECK_INT(r.applied_declarations, 1);
        YAMD_CHECK_INT(r.not_applied_declarations, 1);
        YAMD_CHECK_INT(r.invalid_value_count, 1);
        YAMD_CHECK_INT(r.item_count, 1);
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_quote, strlen(k_quote)), r.applied_declarations);
        YAMD_CHECK(rgba_is(t.token[YAMD_THEME_BACKGROUND], 0x44, 0x55, 0x66, 255));
    }

    /* Unterminated `@media` block runs to EOF safely without parsing inner rules. */
    {
        static const char k_open_media[] = "@media screen { h1 { color: red; }";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_open_media, strlen(k_open_media), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 1);
        YAMD_CHECK_INT(r.not_applied_rules, 1);
        YAMD_CHECK_INT(r.at_rule_count, 1);
        YAMD_CHECK_INT(r.total_declarations, 0);
        YAMD_CHECK_INT(r.item_count, 1);
    }

    /* Comma inside `:not(...)` does not split sub-selectors (same as importer). */
    {
        static const char k_parens[] = "h1:not(.a,.b), h2 { color: #010101 }";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_parens, strlen(k_parens), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 1);
        YAMD_CHECK_INT(r.applied_rules, 1);
        YAMD_CHECK_INT(r.total_declarations, 1);
        YAMD_CHECK_INT(r.applied_declarations, 1);
        YAMD_CHECK_INT(r.item_count, 0);
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_parens, strlen(k_parens)), r.applied_declarations);
        YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x01, 0x01, 0x01, 255));
    }

    /* With a space inside parens the importer's last-compound scan lands after
     * that space (".b)"), so only `h2` takes effect — report matches exactly. */
    {
        static const char k_spaced[] = "h1:not(.a, .b), h2 { color: #010101 }";
        YAMD_CHECK_INT(yamd_theme_analyze_css(k_spaced, strlen(k_spaced), &r), 1);
        YAMD_CHECK(report_invariants_hold(&r));
        YAMD_CHECK_INT(r.total_rules, 1);
        YAMD_CHECK_INT(r.partial_rules, 1);
        YAMD_CHECK_INT(r.total_declarations, 1);
        YAMD_CHECK_INT(r.applied_declarations, 1);
        YAMD_CHECK_INT(r.item_count, 1);
        YAMD_CHECK(find_item(&r, YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR, "h1:not(.a, .b)", "color") != NULL);
        yamd_theme_init(&t, YAMD_THEME_LIGHT);
        YAMD_CHECK_INT(yamd_theme_apply_css(&t, k_spaced, strlen(k_spaced)), r.applied_declarations);
        YAMD_CHECK(rgba_is(t.token[YAMD_THEME_HEADING], 0x01, 0x01, 0x01, 255));
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-M11T-001", "主题兼容性报告：混合 CSS 支持/不支持选择器与属性、@import/@media 跳过、汇总与明细及文本报告", 2,
      case_m11t_mixed_css_report },
    { "TC-M11T-002", "主题兼容性报告解析边界：注释、逗号选择器部分生效、Color 大小写、末条无分号、空声明与 CRLF", 1,
      case_m11t_parse_boundaries },
    { "TC-M11T-003", "主题兼容性报告与 CSS 导入器交叉验证：生效颜色精确命中令牌、未生效声明不改任何令牌", 2,
      case_m11t_cross_verify_importer },
    { "TC-M11T-004", "主题兼容性报告容量压测：300 条未生效规则超出固定明细容量时 overflow 精确且哨兵不被覆盖", 1,
      case_m11t_overflow_stress_canary },
    { "TC-M11T-005", "主题兼容性报告格式化与边界：小缓冲截断 NUL 结尾、NULL 参数安全、空 CSS 全零计数", 1,
      case_m11t_format_limits_and_null },
    { "TC-M11T-006", "主题兼容性报告异常输入鲁棒性：@font-face/:root/引号内分号/未闭合注释与块/伪类括号逗号", 1,
      case_m11t_at_rules_and_malformed }
};

const yamd_test_suite yamd_suite_m11_theme = {
    "m11_theme", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
