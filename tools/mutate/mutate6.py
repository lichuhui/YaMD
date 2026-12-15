"""Historical single-mutation helper (M3): `mutate6.py`.

    python tools/mutate/mutate6.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

FILES = ['src/core/font_file.c', 'src/core/raster.c', 'src/core/font_chain.c', 'src/core/font.c']

muts = {
    # font_file.c: the closing edge is emitted again, so a square is 5 commands
    # and the edge is drawn twice.
    'noclose': ('src/core/font_file.c',
                '            if (pos + 1 < n) {\n                if (path_push(path, YAMD_PATH_LINE, xs[i0], ys[i0], 0.0, 0.0)) return;\n            }',
                '            if (path_push(path, YAMD_PATH_LINE, xs[i0], ys[i0], 0.0, 0.0)) return;'),
    # font_file.c: every format 12 lookup returns the group's first glyph.
    'cmap12flat': ('src/core/font_file.c',
                   '        return gid + (cp - start);',
                   '        return 1;'),
    # font_file.c: ignore indexToLocFormat and read two-byte offsets always.
    'loca16': ('src/core/font_file.c',
               '    if (face->index_to_loc_format == 0) {',
               '    if (1) {'),
    # font_file.c: every glyph reports the first advance in hmtx.
    'advslot0': ('src/core/font_file.c',
                 '    if (face_u16(face->data, face->len, face->hmtx_off + (size_t)slot * 4, &v)) return 0;',
                 '    if (face_u16(face->data, face->len, face->hmtx_off, &v)) return 0;'),
    # raster.c: no y flip - the outline is drawn upside down.
    'flipy': ('src/core/raster.c',
              '        double ey = dy - c->y1 * scale;',
              '        double ey = dy + c->y1 * scale;'),
    # raster.c: fill only where the winding is positive, so a counter fills in.
    'nonzero': ('src/core/raster.c',
                '                if (winding != 0) add_span(acc, width, crossings[i].x, crossings[i + 1].x);',
                '                if (winding > 0) add_span(acc, width, crossings[i].x, crossings[i + 1].x);'),
    # font_chain.c: a missing character is not counted.
    'nomiss': ('src/core/font_chain.c',
               '    ((yamd_font_chain *)chain)->misses++;',
               '    /* not counted */'),
    # font_chain.c: always the first face, whether or not it has the glyph.
    'firstface': ('src/core/font_chain.c',
                  '        if (g) {',
                  '        if (1) {'),
    # font.c: the chain is ignored, so measurement stays with the reference.
    'ignorechain': ('src/core/font.c',
                    '    e->em = fonts ? yamd_font_chain_advance(fonts, cp, 1.0) : font_em_compute(cp, mono);',
                    '    e->em = font_em_compute(cp, mono);'),
    # font.c: ascent and descent swapped.
    'swapv': ('src/core/font.c',
              '        m.ascent = yamd_font_chain_ascent(fonts, font_size);\n        m.descent = yamd_font_chain_descent(fonts, font_size);',
              '        m.ascent = yamd_font_chain_descent(fonts, font_size);\n        m.descent = yamd_font_chain_ascent(fonts, font_size);'),
}

def write(path, text):
    io.open(path, 'w', encoding='utf-8', newline='').write(text)

MUTATIONS = muts

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
