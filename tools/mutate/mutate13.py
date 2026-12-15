"""Historical single-mutation helper (M3): `mutate13.py`.

    python tools/mutate/mutate13.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

M = {
    # The view parses every block's inlines up front: the open goes back to
    # 600 ms and TC-LAY-014's budget is missed.
    'eager': ('src/shell/doc_view.c',
              '    md_options.defer_inlines = 1;',
              '    md_options.defer_inlines = 0;'),
    # The parser never marks a leaf as pending, so nothing is ever deferred -
    # the same "no inlines" but reached from the other side.
    'nomark': ('src/core/md_block.c',
               '        node->inlines_pending = 1;',
               '        node->inlines_pending = 0;'),
    # Table cells are not marked either: a table is a block whose children are
    # rows of cells, and the cells are the leaves.
    'nocell': ('src/core/md_block.c',
               '        cell->inlines_pending = p->doc->options.defer_inlines ? 1 : 0;',
               '        cell->inlines_pending = 0;'),
    # The index never asks for the inlines it is about to lay out: the deferred
    # blocks get boxes with no words in them.
    'noensure': ('src/core/lazy.c',
                 '        if (yamd_md_ensure_inlines(doc->md, doc->nodes[i]) != 0) return -1;',
                 '        if (0) return -1;'),
    # The pending test is ignored, so a second ask parses a second set of
    # children.
    'twice': ('src/core/md_block.c',
              '            if (p->only_pending && !child->inlines_pending) continue;',
              '            if (0) continue;'),
    # A deferred document is parsed eagerly at the end of the block pass: the
    # parse costs what it did before the slice.
    'nodefer': ('src/core/md_block.c',
                '        if (!doc->options.defer_inlines || root != doc->root) md_walk_inlines(&parser, root);',
                '        md_walk_inlines(&parser, root);'),
    # The block spans are written the wrong way round: the index estimates
    # heights from end-start inverted.
    'spanswap': ('src/core/md.c',
                 '        doc->top_spans[count * 2] = child->start;\n'
                 '        doc->top_spans[count * 2 + 1] = child->end;',
                 '        doc->top_spans[count * 2] = child->end;\n'
                 '        doc->top_spans[count * 2 + 1] = child->start;'),
    # The dense table is read one block off.
    'blockoff': ('src/core/md.c',
                 '    if (start) *start = doc->top_spans[index * 2];',
                 '    if (start) *start = doc->top_spans[((size_t)index + 1) * 2];'),
    # The block count is one short: the last block of every document is never
    # given a box.
    'blockcount': ('src/core/md.c',
                   '    return doc ? (int)doc->top_count : 0;',
                   '    return doc && doc->top_count ? (int)doc->top_count - 1 : 0;'),
    # The byte order mark is no longer stripped from the document's text.
    'bom': ('src/service/file.c',
            '    if (len >= 3 && (unsigned char)data[0] == 0xEF && (unsigned char)data[1] == 0xBB &&\n'
            '        (unsigned char)data[2] == 0xBF) {\n'
            '        bom = 1;\n'
            '        offset = 3;\n'
            '    }',
            '    if (0) {\n'
            '        bom = 1;\n'
            '        offset = 3;\n'
            '    }'),
    # The line scan looks for the newline but not for a lone carriage return:
    # a CR-only document becomes one line whose literal holds the whole file.
    'cr': ('src/core/md_block.c',
           '                if (cr) i = (size_t)(cr - doc->source);\n'
           '                else if (lf) i = (size_t)(lf - doc->source);\n'
           '                else i = to;',
           '                (void)limit; (void)cr;\n'
           '                if (lf) i = (size_t)(lf - doc->source);\n'
           '                else i = to;'),
    # The utf8 fast path skips a word without testing it.
    'utf8skip': ('src/core/utf8.c',
                 '            if (word & UINT64_C(0x8080808080808080)) break;',
                 '            if (0) break;'),
}

FILES = sorted({v[0] for v in M.values()})

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, M, sys.argv))
