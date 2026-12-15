"""Historical single-mutation helper (M3): `mutate8.py`.

    python tools/mutate/mutate8.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

TARGET = 'src/core/layout.c'

muts = {
    # An image that is dropped is a line with a hole in it.
    'noimg': ('    if (options->image_size && options->image_size(options->image_ctx, node->url, len, &w, &h)) {',
              '    if (options->image_size && options->width < 0.0 && options->image_size(options->image_ctx, node->url, len, &w, &h)) {'),
    # A tall picture must raise the baseline; leaving the text baseline alone
    # clips the text and understates the row.
    'flatline': ('        if (items[scan].image && items[scan].height > baseline) baseline = items[scan].height;',
                 '        if (items[scan].image && items[scan].height > baseline) baseline = baseline;'),
    # Wider than the column: the rows below depend on the scaling.
    'noscale': ('    if (w > options->width) {',
                '    if (w > options->width && options->width < 0.0) {'),
    # The picture's bottom edge is what sits on the baseline.
    'picbase': ('            pic->y = baseline - pic->h;',
                '            pic->y = baseline;'),
    # Neighbours are placed by the running advance.
    'picx': ('            pic->x = (line->last_child ? line->last_child->x + line->last_child->w : 0.0);\n            pic->y = baseline - pic->h;',
             '            pic->x = 0.0;\n            pic->y = baseline - pic->h;'),
    # The descent below the baseline belongs to the row.
    'belowwrong': ('    line->h = baseline + below;',
                   '    line->h = baseline + below * 0.0;'),
    # Text follows the raised baseline too, or it floats above the picture.
    'runy': ('        run->y = baseline - vertical.ascent;',
             '        run->y = leading / 2.0;'),
    # An image contributes its width to the line.
    'imgw': ('    atom.advance = w;',
             '    atom.advance = 0.0;'),
    # ... and its height.
    'imgh': ('    atom.height = h;',
             '    atom.height = 0.0;'),
    # An image is a character, not a line break.
    'imghard': ('        atom.image = 1;\n        atom.advance = w;',
                '        atom.hard = 1;\n        atom.image = 1;\n        atom.advance = w;'),
}

MUTATIONS = {k: (TARGET, v[0], v[1]) for k, v in muts.items()}
FILES = [TARGET]

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
