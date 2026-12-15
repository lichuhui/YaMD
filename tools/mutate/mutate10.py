"""Historical single-mutation helper (M3): `mutate10.py`.

    python tools/mutate/mutate10.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

FILES = {
    'canvas': 'src/core/canvas.c',
    'render': 'src/core/render.c',
}

muts = {
    # Truncation instead of rounding: every 25.6-point block paints 25 rows and
    # the table's bottom edge lands one row too high.
    'truncate': ('canvas',
                 '    return (int)floor(v + 0.5);',
                 '    return (int)v;'),
    # The blend weights the destination by the source alpha. Black at 64/255
    # over white then lands on 128 instead of 191.
    'blenddir': ('canvas',
                 '    dst_weight = da * (255u - sa) / 255u;',
                 '    dst_weight = da * sa / 255u;'),
    # A blit that always samples the first column: a solid image cannot tell,
    # which is why the fixture has four quadrants.
    'imgcol': ('canvas',
               '            int sx = px * iw / dw;',
               '            int sx = 0;'),
    'imgrow': ('canvas',
               '        int sy = py * ih / dh;',
               '        int sy = 0;'),
    # Canvas row 0 is no longer document y = origin_y: the clip still says
    # "visible" but the paint lands at the wrong place.
    'originy': ('render',
                '    yamd_canvas_fill(ctx->canvas, x * ctx->scale, (y - ctx->origin_y) * ctx->scale,',
                '    yamd_canvas_fill(ctx->canvas, x * ctx->scale, y * ctx->scale,'),
    # Only the top half of the clip: a block below the viewport still paints.
    'cliptop': ('render',
                '    return top + height > origin && top < origin + ctx->options->viewport;',
                '    return top + height > origin;'),
    # A code surface only as wide as its longest line: a short block becomes a
    # patch on the page instead of a band across the column.
    'codeboxw': ('render',
                 '        ren_fill(ctx, ax, ay, avail - ax, box->h,',
                 '        ren_fill(ctx, ax, ay, (avail - ax) * 0.5, box->h,'),
    # The cell's right edge drawn at its left edge: the grid line belongs to the
    # cell that ends at it, and now every interior line is missing.
    'cellright': ('render',
                  '        ren_fill(ctx, ax + box->w - REN_LINE, ay, REN_LINE, box->h, border);',
                  '        ren_fill(ctx, ax, ay, REN_LINE, box->h, border);'),
    # A thematic break painted with the body ink.
    'ruleink': ('render',
                '        ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_RULE));',
                '        ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_TEXT));'),
    # The quote bar twice as wide: it reaches under the text it marks.
    'quotebar': ('render',
                 '#define REN_QUOTE_BAR 4.0',
                 '#define REN_QUOTE_BAR 8.0'),
    # The table header loses its surface: one theme token that silently stops
    # being used.
    'noheadbg': ('render',
                 '    case YAMD_BOX_ROLE_CODE:\n    case YAMD_BOX_ROLE_TABLE_HEAD:',
                 '    case YAMD_BOX_ROLE_CODE:'),
    # A surface that exists in one theme only: the rule is painted in light and
    # skipped in dark. This is what "switching the theme changes colour and
    # nothing else" is for - the mask assertion, not the colour compare.
    'maskonly': ('render',
                 '    case YAMD_BOX_ROLE_RULE:\n        ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_RULE));\n        break;',
                 '    case YAMD_BOX_ROLE_RULE:\n        if (ctx->theme->token[YAMD_THEME_BACKGROUND].r > 128) {\n            ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_RULE));\n        }\n        break;'),
    # A renderer that measured every glyph at the body size: the heading test is
    # the only one that can see it.
    'bodysize': ('render',
                 '    double pen;\n    double size = run->size > 0.0 ? run->size : run->h;',
                 '    double pen;\n    double size = 16.0;'),
    # The penalty for forgetting the run's baseline: the glyph sits half a box
    # low, which is what a renderer that centred the ink would look like.
    'baseline': ('render',
                 '    double baseline = ay + run->baseline;',
                 '    double baseline = ay + run->h * 0.5;'),
}

MUTATIONS = {k: (FILES[v[0]], v[1], v[2]) for k, v in muts.items()}
TARGET_FILES = list(FILES.values())

if __name__ == "__main__":
    raise SystemExit(named_main(TARGET_FILES, MUTATIONS, sys.argv))
