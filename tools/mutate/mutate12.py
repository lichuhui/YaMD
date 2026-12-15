"""Historical single-mutation helper (M3): `mutate12.py`.

    python tools/mutate/mutate12.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

FILES = {
    'shell': 'src/shell/shell.c',
    'docview': 'src/shell/doc_view.c',
    'app': 'src/shell/app.c',
    'glyph': 'src/core/glyph_cache.c',
    'lazy': 'src/core/lazy.c',
}

muts = {
    # The status bar goes back to scanning the buffer from byte 0 for the
    # caret's line: on 10 MB with the caret at the end that is 33 ms per frame.
    'statusbarscan': ('shell',
                      '    yamd_doc_line_col(doc, doc->caret, &line, &col);',
                      '    yamd_text_line_col(yamd_doc_text(doc), doc->len, doc->caret, &line, &col);'),
    # The painter asks every block of the document whether it has a box again:
    # 118,000 calls to paint 39 blocks.
    'rangewalk': ('docview',
                  '    yamd_lazy_visible_range(view->lazy, &first, &last);\n'
                  '    view->visited = 0;\n'
                  '    for (i = first; i < last; i++) {',
                  '    yamd_lazy_visible_range(view->lazy, &first, &last);\n'
                  '    view->visited = 0;\n'
                  '    for (i = 0; i < view->blocks; i++) {'),
    # The same, one layer down: the index reports the whole document as the
    # range that holds boxes.
    'rangeall': ('lazy',
                 '    if (lo) *lo = from;\n    if (hi) *hi = to;',
                 '    if (lo) *lo = 0;\n    if (hi) *hi = doc->count;'),
    # No cache: every glyph is rasterized from its outline on every frame.
    'cacheoff': ('docview',
                 '    ropts.glyph_cache = view->glyphs;',
                 '    ropts.glyph_cache = NULL;'),
    # A cache that never hits: the outline is read again for every glyph of
    # every frame, which the miss counter reports without a clock.
    'cachealwaysmiss': ('glyph',
                        '    if (entry->face) {\n        fill_slot(entry, slot);\n        return 0;',
                        '    if (0) {\n        fill_slot(entry, slot);\n        return 0;'),
    # The wheel is declined: the canvas never scrolls, and the frame loop
    # measures a still document.
    'scrollstub': ('app',
                   '            return yamd_doc_view_scroll_by(&app->shell.view, delta) == 0;',
                   '            return 0;'),
    # CUI's sign taken as the document's: positive `dy` scrolls the content up,
    # so a wheel-down at the top of the document scrolls nothing.
    'scrollsign': ('app',
                   '        const double delta = -(double)ev->dy * 3.0 * line;',
                   '        const double delta = (double)ev->dy * 3.0 * line;'),
    # One line per notch instead of three.
    'wheelline': ('app',
                  '        const double delta = -(double)ev->dy * 3.0 * line;',
                  '        const double delta = -(double)ev->dy * 1.0 * line;'),
}

MUTATIONS = {k: (FILES[v[0]], v[1], v[2]) for k, v in muts.items()}
TARGET_FILES = list(FILES.values())

if __name__ == "__main__":
    raise SystemExit(named_main(TARGET_FILES, MUTATIONS, sys.argv))
