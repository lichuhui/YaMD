/* Theme tokens: the colours a document is drawn in, named so that the drawing
 * code never spells a colour out (docs/06 §6.5.4, TC-LAY-011).
 *
 * Two ideas hold this module together.
 *
 * 1. **A theme holds colours, not geometry.** Font size and spacing are layout
 *    options (core/layout.h), not theme tokens, because switching the theme must
 *    not move a single pixel: the document stays where the reader left it, the
 *    caret keeps its offset, the scroll position means the same thing. A theme
 *    that carried a font size would reflow the page on every switch, which is
 *    exactly the jump this module exists to avoid. So the theme is a pure
 *    colour table, and the layout never sees it.
 *
 * 2. **A token is a name, not a colour.** The drawing code asks "what is the
 *    code background here", never "#F6F8FA". That is what makes a second theme
 *    possible at all: if any surface were painted with a literal, dark mode
 *    would leave it white, and the bug would be a missing entry rather than a
 *    compile error. The pair (light, dark) is therefore written out in full,
 *    both tables side by side, and TC-LAY-011 checks that every token differs
 *    between them - a token that is the same in both tables is a token someone
 *    forgot to give a dark value.
 *
 * The resolver below maps a box (core/display.h) to the colour that draws it.
 * It is a function rather than a field on the box because that keeps the box
 * tree theme-free: the snapshot of a document is identical under both themes,
 * which is the testable form of "the layout did not change".
 */
#ifndef YAMD_CORE_THEME_H
#define YAMD_CORE_THEME_H

#include "core/display.h"
#include "core/font.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct yamd_rgba {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
} yamd_rgba;

typedef enum yamd_theme_token {
    /* Surfaces first, then ink, then the lines that separate blocks. */
    YAMD_THEME_BACKGROUND = 0,
    YAMD_THEME_CODE_BACKGROUND,
    YAMD_THEME_CODE_HEADER_BACKGROUND,
    YAMD_THEME_CODE_BORDER,
    YAMD_THEME_INLINE_CODE_BACKGROUND,
    YAMD_THEME_HIGHLIGHT_BACKGROUND,
    YAMD_THEME_TABLE_HEAD_BACKGROUND,
    YAMD_THEME_SELECTION_BACKGROUND,
    YAMD_THEME_TEXT,
    YAMD_THEME_TEXT_MUTED,
    YAMD_THEME_HEADING,
    YAMD_THEME_LINK,
    YAMD_THEME_CODE_TEXT,
    YAMD_THEME_CODE_COMMENT,
    YAMD_THEME_CODE_KEYWORD,
    YAMD_THEME_CODE_STRING,
    YAMD_THEME_CODE_NUMBER,
    YAMD_THEME_CODE_LITERAL,
    YAMD_THEME_CODE_TYPE,
    YAMD_THEME_QUOTE_BAR,
    YAMD_THEME_RULE,
    YAMD_THEME_TABLE_BORDER,
    YAMD_THEME_SPELL_ERROR,
    /* Tinted surface behind a quote's content, under its left bar. */
    YAMD_THEME_QUOTE_BACKGROUND,
    /* Subtle zebra fill on alternating body rows of a table. */
    YAMD_THEME_TABLE_ALT_BACKGROUND,
    /* GitHub Alert accents (FR-MD-017): note, tip, important, warning, caution. */
    YAMD_THEME_ALERT_NOTE,
    YAMD_THEME_ALERT_TIP,
    YAMD_THEME_ALERT_IMPORTANT,
    YAMD_THEME_ALERT_WARNING,
    YAMD_THEME_ALERT_CAUTION,
    YAMD_THEME_TOKEN_COUNT
} yamd_theme_token;

typedef enum yamd_theme_kind { YAMD_THEME_LIGHT = 0, YAMD_THEME_DARK } yamd_theme_kind;

typedef struct yamd_theme {
    yamd_theme_kind kind;
    yamd_rgba token[YAMD_THEME_TOKEN_COUNT];
} yamd_theme;

/* Fills every token. Every token of every built-in theme is opaque (a == 255):
 * an alpha of 0 means "do not paint", which the resolver reports for boxes that
 * own no surface, and a token that is accidentally transparent would paint
 * nothing rather than fail - so the tests require opaque tokens and let the
 * resolver be the only source of transparency. */
void yamd_theme_init(yamd_theme *theme, yamd_theme_kind kind);

/* Fills the built-in named theme ("github", "newsprint", "night", "pixyll",
 * "whitey" or "gothic"; case-insensitive). "github" and "night" use the default
 * light/dark tables; `theme->kind` is set to DARK for "night" and LIGHT for the
 * other five. Returns 1 on match, 0 for an unknown name (leaving `theme`
 * untouched when non-NULL). */
int yamd_theme_init_named(yamd_theme *theme, const char *name);

const char *yamd_theme_token_name(yamd_theme_token token);

/* The colour of one token. A NULL theme or an out-of-range token returns
 * transparent black rather than reading past the table: the caller is a
 * renderer on a hot path, and a wrong colour is easier to see than a crash. */
yamd_rgba yamd_theme_color(const yamd_theme *theme, yamd_theme_token token);

/* GitHub Alert callout presentation, shared by the screen renderer and PDF
 * export. `kind` is the parser's admonition number 1..5 (0 is an ordinary
 * quote). An out-of-range kind falls back to note. The accent is the theme's
 * opaque alert token; the surface is that accent mixed into the page
 * background (a soft tint in light themes, a quiet glow in dark ones); the
 * title is the canonical GitHub Alert label ("Note" .. "Caution"). */
yamd_rgba yamd_theme_admonition_accent(const yamd_theme *theme, int kind);
yamd_rgba yamd_theme_admonition_background(const yamd_theme *theme, int kind);
const char *yamd_theme_admonition_title(int kind);

/* Where a box sits, for the resolver. The traversal owns this, not the box: a
 * run inside a quote is muted because of its *ancestor*, and a box that
 * remembered its place would have to be rebuilt when it moved. */
typedef enum yamd_theme_place {
    YAMD_PLACE_BODY = 0,
    YAMD_PLACE_QUOTE,
    YAMD_PLACE_CODE,
    YAMD_PLACE_TABLE
} yamd_theme_place;

/* The place a child is drawn in, given the place of its parent. Descending into
 * a code block or a quote changes it; descending into a table body does not,
 * because a table cell holds ordinary prose. Keeping this here means the
 * renderer and the tests agree on what "inside a code block" means. */
yamd_theme_place yamd_theme_place_child(yamd_theme_place place, const yamd_box *box);

/* The ink a box is drawn with, and the surface behind it. A surface whose alpha
 * is 0 means "no fill": the box shows its parent's background. */
yamd_rgba yamd_theme_foreground(const yamd_theme *theme, const yamd_box *box,
                                yamd_theme_place place);
yamd_rgba yamd_theme_background(const yamd_theme *theme, const yamd_box *box,
                                yamd_theme_place place);

/* WCAG 2.1 relative luminance and contrast ratio. Here rather than in the tests
 * because a theme editor needs the same arithmetic to warn about unreadable
 * pairs; the tests pin it against the two values that are not a matter of
 * opinion: black on white is 21, and the AA threshold for body text is 4.5. */
double yamd_theme_luminance(yamd_rgba color);
double yamd_theme_contrast(yamd_rgba a, yamd_rgba b);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_THEME_H */
