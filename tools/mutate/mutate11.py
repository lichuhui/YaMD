"""Historical single-mutation helper (M3): `mutate11.py`.

    python tools/mutate/mutate11.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

FILES = {
    'docview': 'src/shell/doc_view.c',
    'shell': 'src/shell/shell.c',
}

muts = {
    # The page margin forgotten: the text starts at the window frame and the
    # surface runs to the edge.
    'nopad': ('docview',
              '    content = (double)w - 2.0 * DOC_VIEW_PADDING;',
              '    content = (double)w - DOC_VIEW_PADDING;'),
    # A width change keeps the old index: the document does not rewrap, it is
    # stretched.
    'noresize': ('docview',
                 '    if (!view->have_index || content != view->content_width) {',
                 '    if (!view->have_index) {'),
    # The scroll offset stops reaching the paint: every frame draws the top of
    # the document.
    'noclip': ('docview',
               '    ropts.origin_y = view->scroll_y;',
               '    ropts.origin_y = 0.0;'),
    # The index is never scrolled: it keeps its first screen.
    'noscroll': ('docview',
                 '    if (yamd_lazy_scroll(view->lazy, view->requested_scroll) != 0) return -1;',
                 '    if (yamd_lazy_scroll(view->lazy, 0.0) != 0) return -1;'),
    # The lazy box already carries its document top, so adding it again moves
    # every block twice (this is the bug the first version had).
    'doubletop': ('docview',
                  '        if (yamd_render_block(&view->theme, box, DOC_VIEW_PADDING, yamd_lazy_block_top(view->lazy, i),',
                  '        if (yamd_render_block(&view->theme, box, DOC_VIEW_PADDING,\n                              yamd_lazy_block_top(view->lazy, i) + box->y,'),
    # The theme is a fixed one: switching it changes nothing.
    'themefixed': ('docview',
                   '    yamd_theme_init(&view->theme, kind);',
                   '    yamd_theme_init(&view->theme, (kind, YAMD_THEME_LIGHT));'),
    # The pixel buffer stops following the rectangle's width.
    'nowidthcanvas': ('docview',
                      '    pw = (int)floor((double)w * scale + 0.5);',
                      '    pw = 400;'),
    # The picture is made and never drawn: the canvas shows the widget's own
    # background.
    'nopaint': ('docview',
                '    yamd_ui_image_paint(ui, view->image, x, y, w, h);',
                '    (void)x;\n    (void)y;'),
    # The frame never feeds the view: it keeps painting an empty document.
    'nosync': ('shell',
               '        (void)yamd_doc_view_sync(&shell->view, frame->doc);',
               '        (void)frame;'),
    # Reading mode is never taken: the canvas keeps drawing the source.
    'noshellreading': ('shell',
                       '    if (p->shell->render) {\n'
                       '        /* The rendered view paints its own pixels and hands them over as one',
                       '    if (p->shell->render && p->shell->render < 0) {\n'
                       '        /* The rendered view paints its own pixels and hands them over as one'),
}

MUTATIONS = {k: (FILES[v[0]], v[1], v[2]) for k, v in muts.items()}
TARGET_FILES = list(FILES.values())

if __name__ == "__main__":
    raise SystemExit(named_main(TARGET_FILES, MUTATIONS, sys.argv))
