"""Historical single-mutation helper (M3): `mutate3.py`.

    python tools/mutate/mutate3.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

LAY = 'src/core/layout.c'
FONT = 'src/core/font.c'

WRAP_OLD = """        line = lay_code_line(s + start, end - start, ++number, gutter, code_x,
                             content + start, ctx->options);
        if (!line) goto fail;
        line->x = 0.0;
        line->y = y;
        y += line_h;
        if (line->w > widest) widest = line->w;
        yamd_box_append(block, line);
"""

WRAP_NEW = """        {
            size_t off = start;
            double avail = ctx->options->width - code_x;
            size_t fit = avail > 0.0 ? (size_t)(avail / digit_w) : 1;
            if (fit == 0) fit = 1;
            do {
                size_t take = end - off;
                if (take > fit) take = fit;
                line = lay_code_line(s + off, take, ++number, gutter, code_x,
                                     content + off, ctx->options);
                if (!line) goto fail;
                line->x = 0.0;
                line->y = y;
                y += line_h;
                if (line->w > widest) widest = line->w;
                yamd_box_append(block, line);
                off += take;
            } while (off < end);
        }
"""

# name -> (file, old, new)
muts = {
    'mono':   (FONT, '#define FONT_EM_MONO 0.6', '#define FONT_EM_MONO 0.5'),
    'inset':  (LAY, '#define LAY_CODE_INSET 8.0 ', '#define LAY_CODE_INSET 4.0 '),
    'gap':    (LAY, '#define LAY_CODE_GAP 12.0 ', '#define LAY_CODE_GAP 8.0 '),
    'digits': (LAY, 'for (k = lines; k >= 10; k /= 10) digits++;',
                    'for (k = lines; k >= 1000000; k /= 10) digits++;'),
    'leftnum': (LAY, 'LAY_CODE_INSET + gutter - label_w, label_w, leading / 2.0, 0, 0, options);',
                     'LAY_CODE_INSET + 0.0 * gutter, label_w, leading / 2.0, 0, 0, options);'),
    'wrap':   (LAY, WRAP_OLD, WRAP_NEW),
    'trail':  (LAY, 'if (*cursor >= len) *cursor = len + 1; /* a trailing terminator opens no line */',
                    'if (*cursor > len) *cursor = len + 1; /* a trailing terminator opens no line */'),
    'empty':  (LAY, '    if (i > len) return 0;', '    if (i >= len) return 0;'),
    'liney':  (LAY, '        line->y = y;', '        line->y = 0.0;'),
    'inlist': (LAY, 'lay_space(block, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);',
                    'lay_space(block, 0.0, LAY_PARAGRAPH_SPACE);'),
}

MUTATIONS = muts
FILES = sorted({v[0] for v in MUTATIONS.values()})

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
