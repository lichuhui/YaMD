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
    /* YAMD_THEME_QUOTE_BAR */ {208, 215, 222, 255},
    /* YAMD_THEME_RULE */ {208, 215, 222, 255},
    /* YAMD_THEME_TABLE_BORDER */ {208, 215, 222, 255},
    /* YAMD_THEME_SPELL_ERROR */ {207, 34, 46, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {237, 243, 250, 255}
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
    /* YAMD_THEME_QUOTE_BAR */ {48, 54, 61, 255},
    /* YAMD_THEME_RULE */ {48, 54, 61, 255},
    /* YAMD_THEME_TABLE_BORDER */ {48, 54, 61, 255},
    /* YAMD_THEME_SPELL_ERROR */ {248, 81, 73, 255},
    /* YAMD_THEME_QUOTE_BACKGROUND */ {23, 31, 43, 255}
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
    default: return "?";
    }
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
