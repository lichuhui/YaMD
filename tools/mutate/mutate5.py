"""Historical single-mutation helper (M3): `mutate5.py`.

    python tools/mutate/mutate5.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

LAZY = 'src/core/lazy.c'

# The release branch of lazy_place, which three mutations rewrite differently.
RELEASE = """        if (doc->boxes[i]) {
            yamd_box_free(doc->boxes[i]);
            doc->boxes[i] = NULL;
            doc->laid--;
        }
"""

muts = {
    # Lay out three screens of context instead of one: TC-LAY-009 bounds it.
    'context': ('#define LAZY_CONTEXT_SCREENS 1.0', '#define LAZY_CONTEXT_SCREENS 3.0'),
    # Never release: the boxes of the whole document stay alive.
    'keepall': (RELEASE, """        if (doc->boxes[i]) {
            doc->boxes[i]->x = 0.0;
            doc->boxes[i]->y = doc->tops[i];
        }
"""),
    # Release the box *and* the number: the total then depends on scroll history.
    'forget': (RELEASE + """    }
}
""", """        if (doc->boxes[i]) {
            yamd_box_free(doc->boxes[i]);
            doc->boxes[i] = NULL;
            doc->laid--;
            doc->advance[i] = lazy_estimate(doc, doc->nodes[i]);
            doc->measured[i] = 0;
        }
    }
    lazy_reindex(doc);
}
"""),
    # No scroll anchoring: what is on screen moves when a block above is measured.
    'noanchor': ('if (top < doc->scroll) doc->scroll += doc->advance[i] - before;',
                 '(void)top;'),
    # Anchor only for blocks entirely above the viewport: a block straddling the
    # top edge still moves the content under the reader.
    'bottomcond': ('if (top < doc->scroll)', 'if (top + before <= doc->scroll)'),
    # Do not keep a reader at the end at the end.
    'nopin': ('        lazy_pin(doc);\n', '        /* unpinned */\n'),
    # Estimate "newlines + 1" lines: every paragraph becomes two lines tall.
    'estplus': ("if (end > begin && doc->src[end - 1] != '\\n') lines += 1.0;",
                'if (end > begin) lines += 1.0;'),
    # Count the space below the last block: the total stops matching a column's.
    'spanlast': ('if (index + 1 < doc->count) span += box->margin_bottom;',
                 'span += box->margin_bottom + 0.0 * (double)doc->count;'),
    # Place every box at the document top.
    'placey': ('doc->boxes[i]->y = doc->tops[i];', 'doc->boxes[i]->y = 0.0;'),
    # No context above the viewport: nothing above is ever measured, so nothing
    # is anchored and the visible top sits on an estimate.
    'novisible': ('double from = doc->scroll - doc->viewport * LAZY_CONTEXT_SCREENS;',
                  'double from = doc->scroll;'),
}

MUTATIONS = {k: (LAZY, v[0], v[1]) for k, v in muts.items()}
FILES = [LAZY]

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
