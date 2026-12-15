"""Historical single-mutation helper (M3): `mutate2.py`.

    python tools/mutate/mutate2.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

p = 'src/core/layout.c'
muts = {
 'h1scale':  ('static const double lay_heading_scale[6] = { 2.0, 1.5, 1.25, 1.0, 1.0, 1.0 };',
              'static const double lay_heading_scale[6] = { 1.75, 1.5, 1.25, 1.0, 1.0, 1.0 };'),
 'hspace':   ('#define LAY_HEADING_SPACE_ABOVE 0.6',
              '#define LAY_HEADING_SPACE_ABOVE 0.5'),
 'quote':    ('#define LAY_QUOTE_INDENT 24.0', '#define LAY_QUOTE_INDENT 16.0'),
 'gap':      ('#define LAY_MARKER_GAP 8.0 ', '#define LAY_MARKER_GAP 0.0 '),
 'loose':    ('#define LAY_LOOSE_ITEM_SPACE 8.0 ', '#define LAY_LOOSE_ITEM_SPACE 0.0 '),
 'rule':     ('#define LAY_RULE_THICKNESS 1.0', '#define LAY_RULE_THICKNESS 2.0'),
 'para':     ('#define LAY_PARAGRAPH_SPACE 12.0    /*', '#define LAY_PARAGRAPH_SPACE 10.0    /*'),
 'liney':    ('    line->y = block->last_child ? block->last_child->y + block->last_child->h : 0.0;',
              '    line->y = 0.0;'),
}

MUTATIONS = {k: ('src/core/layout.c', v[0], v[1]) for k, v in muts.items()}
FILES = ['src/core/layout.c']

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
