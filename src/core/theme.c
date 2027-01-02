#include "core/theme.h"

#include <math.h>
#include <string.h>

/* The two tables are written out in full, side by side, in token order. That is
 * deliberate duplication: a theme is a set of decisions, and a decision that is
 * only present in one table is a bug (dark mode showing a white surface), so
 * the pair has to be readable as a pair. TC-LAY-011 checks every row differs.
 *
 * Light follows the palette of a printed page: white paper, near-black ink, one
 * blue for links. Dark inverts the paper without inverting the relationships -
 * the code surface is still a shade off the page, the muted ink is still
 * between the body and the rules. The rule/quote/border lines share one grey on
 * purpose: they meet on the same boundary, and a page whose rules disagree with
 * its table borders looks assembled rather than designed. */
static const yamd_rgba k_light[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {255, 255, 255, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {246, 248, 250, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {255, 255, 255, 255},
    /* YAMD_THEME_CODE_BORDER */ {222, 226, 231, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {239, 241, 243, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {255, 248, 197, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {246, 248, 250, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {173, 214, 255, 255},
    /* YAMD_THEME_TEXT */ {36, 41, 47, 255},
    /* YAMD_THEME_TEXT_MUTED */ {87, 96, 106, 255},
    /* YAMD_THEME_HEADING */ {31, 35, 40, 255},
    /* YAMD_THEME_LINK */ {9, 105, 218, 255},
    /* YAMD_THEME_CODE_TEXT */ {36, 41, 47, 255},
    /* YAMD_THEME_CODE_COMMENT */ {87, 96, 106, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {207, 34, 46, 255},
    /* YAMD_THEME_CODE_STRING */ {10, 48, 105, 255},
    /* YAMD_THEME_CODE_NUMBER */ {5, 80, 174, 255},
    /* YAMD_THEME_CODE_LITERAL */ {130, 80, 223, 255},
    /* YAMD_THEME_CODE_TYPE */ {149, 56, 0, 255},
    /* YAMD_THEME_QUOTE_BAR */ {59, 130, 246, 255},
    /* YAMD_THEME_RULE */ {208, 215, 222, 255},
    /* YAMD_THEME_TABLE_BORDER */ {208, 215, 222, 255},
    /* YAMD_THEME_SPELL_ERROR */ {207, 34, 46, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {244, 247, 252, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {248, 250, 252, 255},
    /* YAMD_THEME_ALERT_NOTE */ {9, 105, 218, 255},
    /* YAMD_THEME_ALERT_TIP */ {26, 127, 55, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {130, 80, 223, 255},
    /* YAMD_THEME_ALERT_WARNING */ {154, 103, 0, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {207, 34, 46, 255}
};

static const yamd_rgba k_dark[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {13, 17, 23, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {22, 27, 34, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {33, 38, 45, 255},
    /* YAMD_THEME_CODE_BORDER */ {48, 54, 61, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {42, 48, 58, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {75, 59, 22, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {22, 27, 34, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {31, 111, 235, 255},
    /* YAMD_THEME_TEXT */ {201, 209, 217, 255},
    /* YAMD_THEME_TEXT_MUTED */ {139, 148, 158, 255},
    /* YAMD_THEME_HEADING */ {240, 246, 252, 255},
    /* YAMD_THEME_LINK */ {88, 166, 255, 255},
    /* YAMD_THEME_CODE_TEXT */ {201, 209, 217, 255},
    /* YAMD_THEME_CODE_COMMENT */ {139, 148, 158, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {255, 123, 114, 255},
    /* YAMD_THEME_CODE_STRING */ {165, 214, 255, 255},
    /* YAMD_THEME_CODE_NUMBER */ {121, 192, 255, 255},
    /* YAMD_THEME_CODE_LITERAL */ {210, 168, 255, 255},
    /* YAMD_THEME_CODE_TYPE */ {255, 166, 87, 255},
    /* YAMD_THEME_QUOTE_BAR */ {88, 166, 255, 255},
    /* YAMD_THEME_RULE */ {48, 54, 61, 255},
    /* YAMD_THEME_TABLE_BORDER */ {48, 54, 61, 255},
    /* YAMD_THEME_SPELL_ERROR */ {248, 81, 73, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {19, 26, 35, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {18, 23, 30, 255},
    /* YAMD_THEME_ALERT_NOTE */ {47, 129, 247, 255},
    /* YAMD_THEME_ALERT_TIP */ {63, 185, 80, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {163, 113, 247, 255},
    /* YAMD_THEME_ALERT_WARNING */ {210, 153, 34, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {248, 81, 73, 255}
};

static const yamd_rgba k_transparent = {0, 0, 0, 0};

void yamd_theme_init(yamd_theme *theme, yamd_theme_kind kind) {
    if (!theme) return;
    if (kind == YAMD_THEME_DARK) {
        theme->kind = YAMD_THEME_DARK;
        memcpy(theme->token, k_dark, sizeof k_dark);
    } else {
        theme->kind = YAMD_THEME_LIGHT;
        memcpy(theme->token, k_light, sizeof k_light);
    }
}

/* Five additional built-in palettes based on Typora's official default theme
 * palettes (FR-UI-001). "github" and "night" reuse k_light and k_dark so the
 * long-standing default light/dark palettes never drift; official CSS files
 * applied on top override colours through the cascade. Every token is
 * opaque; body ink keeps at least 4.5:1 contrast against the page. */
static const yamd_rgba k_newsprint[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {243, 242, 238, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {218, 218, 218, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {208, 207, 203, 255},
    /* YAMD_THEME_CODE_BORDER */ {186, 186, 186, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {218, 218, 218, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {239, 227, 178, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {230, 229, 224, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {205, 217, 227, 255},
    /* YAMD_THEME_TEXT */ {31, 9, 9, 255},
    /* YAMD_THEME_TEXT_MUTED */ {101, 101, 101, 255},
    /* YAMD_THEME_HEADING */ {0, 0, 0, 255},
    /* YAMD_THEME_LINK */ {6, 85, 136, 255},
    /* YAMD_THEME_CODE_TEXT */ {31, 9, 9, 255},
    /* YAMD_THEME_CODE_COMMENT */ {101, 101, 101, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {154, 42, 42, 255},
    /* YAMD_THEME_CODE_STRING */ {45, 90, 39, 255},
    /* YAMD_THEME_CODE_NUMBER */ {6, 85, 136, 255},
    /* YAMD_THEME_CODE_LITERAL */ {91, 60, 136, 255},
    /* YAMD_THEME_CODE_TYPE */ {122, 75, 29, 255},
    /* YAMD_THEME_QUOTE_BAR */ {155, 118, 83, 255},
    /* YAMD_THEME_RULE */ {197, 197, 197, 255},
    /* YAMD_THEME_TABLE_BORDER */ {186, 186, 186, 255},
    /* YAMD_THEME_SPELL_ERROR */ {176, 0, 32, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {236, 233, 226, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {236, 235, 230, 255},
    /* YAMD_THEME_ALERT_NOTE */ {42, 98, 148, 255},
    /* YAMD_THEME_ALERT_TIP */ {62, 112, 62, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {116, 76, 148, 255},
    /* YAMD_THEME_ALERT_WARNING */ {148, 102, 38, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {164, 52, 46, 255}
};

static const yamd_rgba k_pixyll[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {255, 255, 255, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {245, 245, 245, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {240, 240, 240, 255},
    /* YAMD_THEME_CODE_BORDER */ {224, 224, 224, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {245, 245, 245, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {245, 240, 200, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {245, 245, 245, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {216, 212, 224, 255},
    /* YAMD_THEME_TEXT */ {51, 51, 51, 255},
    /* YAMD_THEME_TEXT_MUTED */ {85, 85, 85, 255},
    /* YAMD_THEME_HEADING */ {34, 34, 34, 255},
    /* YAMD_THEME_LINK */ {70, 63, 92, 255},
    /* YAMD_THEME_CODE_TEXT */ {85, 85, 85, 255},
    /* YAMD_THEME_CODE_COMMENT */ {110, 110, 110, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {70, 63, 92, 255},
    /* YAMD_THEME_CODE_STRING */ {45, 102, 74, 255},
    /* YAMD_THEME_CODE_NUMBER */ {43, 95, 138, 255},
    /* YAMD_THEME_CODE_LITERAL */ {107, 76, 122, 255},
    /* YAMD_THEME_CODE_TYPE */ {90, 75, 42, 255},
    /* YAMD_THEME_QUOTE_BAR */ {70, 63, 92, 255},
    /* YAMD_THEME_RULE */ {221, 221, 221, 255},
    /* YAMD_THEME_TABLE_BORDER */ {221, 221, 221, 255},
    /* YAMD_THEME_SPELL_ERROR */ {176, 0, 32, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {247, 247, 250, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {250, 250, 252, 255},
    /* YAMD_THEME_ALERT_NOTE */ {70, 92, 150, 255},
    /* YAMD_THEME_ALERT_TIP */ {56, 114, 86, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {112, 80, 148, 255},
    /* YAMD_THEME_ALERT_WARNING */ {148, 112, 42, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {168, 58, 62, 255}
};

static const yamd_rgba k_whitey[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {254, 254, 254, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {244, 245, 246, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {238, 240, 242, 255},
    /* YAMD_THEME_CODE_BORDER */ {224, 224, 224, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {240, 241, 242, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {255, 242, 179, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {244, 245, 246, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {204, 228, 245, 255},
    /* YAMD_THEME_TEXT */ {51, 51, 51, 255},
    /* YAMD_THEME_TEXT_MUTED */ {102, 102, 102, 255},
    /* YAMD_THEME_HEADING */ {34, 34, 34, 255},
    /* YAMD_THEME_LINK */ {36, 132, 193, 255},
    /* YAMD_THEME_CODE_TEXT */ {51, 51, 51, 255},
    /* YAMD_THEME_CODE_COMMENT */ {119, 119, 119, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {11, 83, 148, 255},
    /* YAMD_THEME_CODE_STRING */ {29, 111, 66, 255},
    /* YAMD_THEME_CODE_NUMBER */ {27, 90, 166, 255},
    /* YAMD_THEME_CODE_LITERAL */ {91, 62, 150, 255},
    /* YAMD_THEME_CODE_TYPE */ {122, 77, 31, 255},
    /* YAMD_THEME_QUOTE_BAR */ {36, 132, 193, 255},
    /* YAMD_THEME_RULE */ {221, 221, 221, 255},
    /* YAMD_THEME_TABLE_BORDER */ {221, 221, 221, 255},
    /* YAMD_THEME_SPELL_ERROR */ {198, 40, 40, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {244, 248, 252, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {249, 250, 251, 255},
    /* YAMD_THEME_ALERT_NOTE */ {36, 132, 193, 255},
    /* YAMD_THEME_ALERT_TIP */ {38, 132, 83, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {122, 82, 188, 255},
    /* YAMD_THEME_ALERT_WARNING */ {168, 118, 20, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {198, 40, 40, 255}
};

static const yamd_rgba k_gothic[YAMD_THEME_TOKEN_COUNT] = {
    /* YAMD_THEME_BACKGROUND */ {252, 252, 252, 255},
    /* YAMD_THEME_CODE_BACKGROUND */ {242, 242, 242, 255},
    /* YAMD_THEME_CODE_HEADER_BACKGROUND */ {236, 236, 236, 255},
    /* YAMD_THEME_CODE_BORDER */ {212, 212, 212, 255},
    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {239, 239, 239, 255},
    /* YAMD_THEME_HIGHLIGHT_BACKGROUND */ {242, 233, 201, 255},
    /* YAMD_THEME_TABLE_HEAD_BACKGROUND */ {242, 242, 242, 255},
    /* YAMD_THEME_SELECTION_BACKGROUND */ {216, 208, 200, 255},
    /* YAMD_THEME_TEXT */ {17, 17, 17, 255},
    /* YAMD_THEME_TEXT_MUTED */ {111, 111, 111, 255},
    /* YAMD_THEME_HEADING */ {17, 17, 17, 255},
    /* YAMD_THEME_LINK */ {153, 0, 0, 255},
    /* YAMD_THEME_CODE_TEXT */ {34, 34, 34, 255},
    /* YAMD_THEME_CODE_COMMENT */ {111, 111, 111, 255},
    /* YAMD_THEME_CODE_KEYWORD */ {153, 0, 0, 255},
    /* YAMD_THEME_CODE_STRING */ {47, 93, 58, 255},
    /* YAMD_THEME_CODE_NUMBER */ {51, 51, 102, 255},
    /* YAMD_THEME_CODE_LITERAL */ {102, 51, 102, 255},
    /* YAMD_THEME_CODE_TYPE */ {122, 31, 31, 255},
    /* YAMD_THEME_QUOTE_BAR */ {153, 0, 0, 255},
    /* YAMD_THEME_RULE */ {204, 204, 204, 255},
    /* YAMD_THEME_TABLE_BORDER */ {204, 204, 204, 255},
    /* YAMD_THEME_SPELL_ERROR */ {176, 0, 0, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {248, 244, 244, 255},
    /* YAMD_THEME_TABLE_ALT_BACKGROUND */ {247, 247, 247, 255},
    /* YAMD_THEME_ALERT_NOTE */ {42, 96, 168, 255},
    /* YAMD_THEME_ALERT_TIP */ {44, 108, 72, 255},
    /* YAMD_THEME_ALERT_IMPORTANT */ {116, 68, 148, 255},
    /* YAMD_THEME_ALERT_WARNING */ {150, 108, 36, 255},
    /* YAMD_THEME_ALERT_CAUTION */ {174, 32, 34, 255}
};

static int theme_name_ci_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
        a++;
        b++;
    }
    return *a == *b;
}

int yamd_theme_init_named(yamd_theme *theme, const char *name) {
    if (!theme || !name) return 0;
    if (theme_name_ci_eq(name, "github")) {
        memcpy(theme->token, k_light, sizeof k_light);
        theme->kind = YAMD_THEME_LIGHT;
    } else if (theme_name_ci_eq(name, "night")) {
        memcpy(theme->token, k_dark, sizeof k_dark);
        theme->kind = YAMD_THEME_DARK;
    } else if (theme_name_ci_eq(name, "newsprint")) {
        memcpy(theme->token, k_newsprint, sizeof k_newsprint);
        theme->kind = YAMD_THEME_LIGHT;
    } else if (theme_name_ci_eq(name, "pixyll")) {
        memcpy(theme->token, k_pixyll, sizeof k_pixyll);
        theme->kind = YAMD_THEME_LIGHT;
    } else if (theme_name_ci_eq(name, "whitey")) {
        memcpy(theme->token, k_whitey, sizeof k_whitey);
        theme->kind = YAMD_THEME_LIGHT;
    } else if (theme_name_ci_eq(name, "gothic")) {
        memcpy(theme->token, k_gothic, sizeof k_gothic);
        theme->kind = YAMD_THEME_LIGHT;
    } else {
        return 0;
    }
    return 1;
}

const char *yamd_theme_token_name(yamd_theme_token token) {
    switch (token) {
    case YAMD_THEME_BACKGROUND: return "background";
    case YAMD_THEME_CODE_BACKGROUND: return "code-background";
    case YAMD_THEME_CODE_HEADER_BACKGROUND: return "code-header-background";
    case YAMD_THEME_CODE_BORDER: return "code-border";
    case YAMD_THEME_INLINE_CODE_BACKGROUND: return "inline-code-background";
    case YAMD_THEME_HIGHLIGHT_BACKGROUND: return "highlight-background";
    case YAMD_THEME_TABLE_HEAD_BACKGROUND: return "table-head-background";
    case YAMD_THEME_SELECTION_BACKGROUND: return "selection-background";
    case YAMD_THEME_TEXT: return "text";
    case YAMD_THEME_TEXT_MUTED: return "text-muted";
    case YAMD_THEME_HEADING: return "heading";
    case YAMD_THEME_LINK: return "link";
    case YAMD_THEME_CODE_TEXT: return "code-text";
    case YAMD_THEME_CODE_COMMENT: return "code-comment";
    case YAMD_THEME_CODE_KEYWORD: return "code-keyword";
    case YAMD_THEME_CODE_STRING: return "code-string";
    case YAMD_THEME_CODE_NUMBER: return "code-number";
    case YAMD_THEME_CODE_LITERAL: return "code-literal";
    case YAMD_THEME_CODE_TYPE: return "code-type";
    case YAMD_THEME_QUOTE_BAR: return "quote-bar";
    case YAMD_THEME_RULE: return "rule";
    case YAMD_THEME_TABLE_BORDER: return "table-border";
    case YAMD_THEME_SPELL_ERROR: return "spell-error";
    case YAMD_THEME_QUOTE_BACKGROUND: return "quote-background";
    case YAMD_THEME_TABLE_ALT_BACKGROUND: return "table-alt-background";
    case YAMD_THEME_ALERT_NOTE: return "alert-note";
    case YAMD_THEME_ALERT_TIP: return "alert-tip";
    case YAMD_THEME_ALERT_IMPORTANT: return "alert-important";
    case YAMD_THEME_ALERT_WARNING: return "alert-warning";
    case YAMD_THEME_ALERT_CAUTION: return "alert-caution";
    default: return "?";
    }
}

static int alert_kind_index(int kind) {
    return kind >= 1 && kind <= 5 ? kind - 1 : 0;
}

yamd_rgba yamd_theme_admonition_accent(const yamd_theme *theme, int kind) {
    static const yamd_theme_token tokens[5] = {
        YAMD_THEME_ALERT_NOTE, YAMD_THEME_ALERT_TIP, YAMD_THEME_ALERT_IMPORTANT,
        YAMD_THEME_ALERT_WARNING, YAMD_THEME_ALERT_CAUTION
    };
    return yamd_theme_color(theme, tokens[alert_kind_index(kind)]);
}

yamd_rgba yamd_theme_admonition_background(const yamd_theme *theme, int kind) {
    yamd_rgba page = yamd_theme_color(theme, YAMD_THEME_BACKGROUND);
    yamd_rgba accent = yamd_theme_admonition_accent(theme, kind);
    double t;
    if (!theme || page.a == 0 || accent.a == 0) return k_transparent;
    t = theme->kind == YAMD_THEME_DARK ? 0.16 : 0.08;
    page.r = (unsigned char)((double)page.r + ((double)accent.r - (double)page.r) * t + 0.5);
    page.g = (unsigned char)((double)page.g + ((double)accent.g - (double)page.g) * t + 0.5);
    page.b = (unsigned char)((double)page.b + ((double)accent.b - (double)page.b) * t + 0.5);
    return page;
}

const char *yamd_theme_admonition_title(int kind) {
    static const char *const titles[5] = { "Note", "Tip", "Important", "Warning", "Caution" };
    return titles[alert_kind_index(kind)];
}

yamd_rgba yamd_theme_color(const yamd_theme *theme, yamd_theme_token token) {
    if (!theme) return k_transparent;
    if ((unsigned)token >= (unsigned)YAMD_THEME_TOKEN_COUNT) return k_transparent;
    return theme->token[token];
}

yamd_theme_place yamd_theme_place_child(yamd_theme_place place, const yamd_box *box) {
    if (!box) return place;
    /* A code block inside a quote is still code: its text takes the code ink,
     * which is the stronger statement of the two. */
    if (box->role == YAMD_BOX_ROLE_CODE) return YAMD_PLACE_CODE;
    if (box->role == YAMD_BOX_ROLE_QUOTE) return YAMD_PLACE_QUOTE;
    if (box->role == YAMD_BOX_ROLE_TABLE) return YAMD_PLACE_TABLE;
    return place;
}

yamd_rgba yamd_theme_foreground(const yamd_theme *theme, const yamd_box *box,
                                yamd_theme_place place) {
    if (!theme) return k_transparent;
    /* A shown marker is always muted, even inside a link or a code span: it is
     * source the reader is editing, not the document's own text. */
    if (box && box->role == YAMD_BOX_ROLE_ERROR) return theme->token[YAMD_THEME_SPELL_ERROR];
    if (box && (box->style & YAMD_FONT_MARK)) return theme->token[YAMD_THEME_TEXT_MUTED];
    if (box && (box->style & YAMD_FONT_LINK)) return theme->token[YAMD_THEME_LINK];
    if (box && box->syntax != YAMD_SYNTAX_TEXT) {
        switch (box->syntax) {
        case YAMD_SYNTAX_COMMENT: return theme->token[YAMD_THEME_CODE_COMMENT];
        case YAMD_SYNTAX_KEYWORD: return theme->token[YAMD_THEME_CODE_KEYWORD];
        case YAMD_SYNTAX_STRING: return theme->token[YAMD_THEME_CODE_STRING];
        case YAMD_SYNTAX_NUMBER: return theme->token[YAMD_THEME_CODE_NUMBER];
        case YAMD_SYNTAX_LITERAL: return theme->token[YAMD_THEME_CODE_LITERAL];
        case YAMD_SYNTAX_TYPE: return theme->token[YAMD_THEME_CODE_TYPE];
        default: break;
        }
    }
    if (box && (box->style & YAMD_FONT_MONO)) return theme->token[YAMD_THEME_CODE_TEXT];
    if (place == YAMD_PLACE_CODE) return theme->token[YAMD_THEME_CODE_TEXT];
    if (box && box->role == YAMD_BOX_ROLE_HEADING) return theme->token[YAMD_THEME_HEADING];
    if (place == YAMD_PLACE_QUOTE) return theme->token[YAMD_THEME_TEXT_MUTED];
    if (box && box->role == YAMD_BOX_ROLE_RULE) return theme->token[YAMD_THEME_RULE];
    return theme->token[YAMD_THEME_TEXT];
}

yamd_rgba yamd_theme_background(const yamd_theme *theme, const yamd_box *box,
                                yamd_theme_place place) {
    if (!theme || !box) return k_transparent;
    if (box->role == YAMD_BOX_ROLE_CODE) return theme->token[YAMD_THEME_CODE_BACKGROUND];
    if (box->role == YAMD_BOX_ROLE_TABLE_HEAD) {
        return theme->token[YAMD_THEME_TABLE_HEAD_BACKGROUND];
    }
    /* Highlight beats inline code: both are surfaces, and the reader who marked
     * the word asked for the marker, not for the code tint. */
    if (box->style & YAMD_FONT_HIGHLIGHT) return theme->token[YAMD_THEME_HIGHLIGHT_BACKGROUND];
    if ((box->style & YAMD_FONT_MONO) && place != YAMD_PLACE_CODE) {
        return theme->token[YAMD_THEME_INLINE_CODE_BACKGROUND];
    }
    return k_transparent;
}

/* sRGB is piecewise: below 0.03928 the curve is linear, above it a 2.4 power.
 * Using the power alone for dark colours overstates their luminance and makes a
 * dark grey look like it has more contrast than it does. */
static double theme_linear(unsigned char channel) {
    double c = (double)channel / 255.0;
    if (c <= 0.04045) return c / 12.92;
    return pow((c + 0.055) / 1.055, 2.4);
}

double yamd_theme_luminance(yamd_rgba color) {
    return 0.2126 * theme_linear(color.r) + 0.7152 * theme_linear(color.g) +
           0.0722 * theme_linear(color.b);
}

double yamd_theme_contrast(yamd_rgba a, yamd_rgba b) {
    double la = yamd_theme_luminance(a);
    double lb = yamd_theme_luminance(b);
    double hi = la > lb ? la : lb;
    double lo = la > lb ? lb : la;
    return (hi + 0.05) / (lo + 0.05);
}
