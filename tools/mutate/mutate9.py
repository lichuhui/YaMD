"""Historical single-mutation helper (M3): `mutate9.py`.

    python tools/mutate/mutate9.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

# Every file a mutation touches is restored from its own baseline first: the
# previous round lost `font.c` once and every later mutation failed in the same
# place, which is a red board that proves nothing.
FILES = {
    'theme': 'src/core/theme.c',
    'display': 'src/core/display.c',
    'layout': 'src/core/layout.c',
}

muts = {
    # A code block with no surface: the code sits on the page colour and the
    # background assertion fails.
    'nocodebg': ('theme',
                 '    if (box->role == YAMD_BOX_ROLE_CODE) return theme->token[YAMD_THEME_CODE_BACKGROUND];',
                 '    if (box->role == YAMD_BOX_ROLE_CODE) return k_transparent;'),
    # A dark value somebody copied from the light table: the token looks fine in
    # isolation and is invisible in one of the two themes.
    'pairmiss': ('theme',
                 '    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {42, 48, 58, 255},',
                 '    /* YAMD_THEME_INLINE_CODE_BACKGROUND */ {239, 241, 243, 255},'),
    # A token left transparent: the text is drawn with nothing.
    'alpha0': ('theme',
               '        memcpy(theme->token, k_light, sizeof k_light);',
               '        memcpy(theme->token, k_light, sizeof k_light);\n        theme->token[YAMD_THEME_TEXT].a = 0;'),
    # A heading painted with the body ink: two tokens, one value.
    'dupink': ('theme',
               '    /* YAMD_THEME_HEADING */ {31, 35, 40, 255},',
               '    /* YAMD_THEME_HEADING */ {36, 41, 47, 255},'),
    # Dark body text that is too dim for the dark page.
    'dimtext': ('theme',
                '    /* YAMD_THEME_TEXT */ {201, 209, 217, 255},',
                '    /* YAMD_THEME_TEXT */ {90, 90, 90, 255},'),
    # The sRGB curve without its linear toe: black on white stops being 21:1.
    'linear': ('theme',
               '    if (c <= 0.04045) return c / 12.92;',
               '    if (c <= 0.04045) return pow((c + 0.055) / 1.055, 2.4);'),
    # Muted ink checked before heading ink: a heading inside a quote turns grey.
    'quoterule': ('theme',
                  '    if (box && box->role == YAMD_BOX_ROLE_HEADING) return theme->token[YAMD_THEME_HEADING];\n    if (place == YAMD_PLACE_QUOTE) return theme->token[YAMD_THEME_TEXT_MUTED];',
                  '    if (place == YAMD_PLACE_QUOTE) return theme->token[YAMD_THEME_TEXT_MUTED];\n    if (box && box->role == YAMD_BOX_ROLE_HEADING) return theme->token[YAMD_THEME_HEADING];'),
    # A link drawn as body text: the one place the theme is most obviously
    # different is the one that stops working.
    'nolink': ('theme',
               '    if (box && (box->style & YAMD_FONT_LINK)) return theme->token[YAMD_THEME_LINK];',
               '    if (box && (box->style & YAMD_FONT_LINK)) return theme->token[YAMD_THEME_TEXT];'),
    # Inline-code tint applied inside a code block too: a band on every span.
    # The comparison against 99 keeps `place` referenced - deleting the whole
    # guard would trip C4100 (unreferenced formal parameter) and the mutation
    # would fail to build, which says nothing about the test.
    'codeinline': ('theme',
                   '    if ((box->style & YAMD_FONT_MONO) && place != YAMD_PLACE_CODE) {',
                   '    if ((box->style & YAMD_FONT_MONO) && place != (yamd_theme_place)99) {'),
    # The token lookup ignores the theme: everything is drawn in light colours.
    'hardcolor': ('theme',
                  '    return theme->token[token];',
                  '    return k_light[token];'),
    # A code block that does not announce itself: its text never takes code ink.
    'placecode': ('theme',
                  '    if (box->role == YAMD_BOX_ROLE_CODE) return YAMD_PLACE_CODE;',
                  '    if (box->role == YAMD_BOX_ROLE_CODE) return place;'),
    # Every table row is a body row: the header surface never appears.
    'rolemiss': ('layout',
                 '        row_box->role = row == node->first_child ? YAMD_BOX_ROLE_TABLE_HEAD : YAMD_BOX_ROLE_TABLE_ROW;',
                 '        row_box->role = YAMD_BOX_ROLE_TABLE_ROW;'),
    # A quote labelled as a list.
    'noquote': ('layout',
                '            box->role = YAMD_BOX_ROLE_QUOTE;',
                '            box->role = YAMD_BOX_ROLE_LIST;'),
}

MUTATIONS = {k: (FILES[v[0]], v[1], v[2]) for k, v in muts.items()}
TARGET_FILES = list(FILES.values())

if __name__ == "__main__":
    raise SystemExit(named_main(TARGET_FILES, MUTATIONS, sys.argv))
