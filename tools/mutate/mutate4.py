"""Historical single-mutation helper (M3): `mutate4.py`.

    python tools/mutate/mutate4.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

LAY = 'src/core/layout.c'
MDB = 'src/core/md_block.c'

ALIGN_OLD = """            if (align == 3 || align == 2) {
                yamd_box *line;
                for (line = cells[i]->first_child; line; line = line->next) {
                    double slack = content_w - line->w;
                    if (slack <= 0.0) continue;
                    line->x = align == 3 ? slack : slack / 2.0;
                }
            }
            cell_box->x = x;
            cell_box->y = 0.0;
            cell_box->w = col_w[i];
            cell_box->h = row_h + 2.0 * LAY_TABLE_CELL_PAD_Y;
            cells[i]->x = LAY_TABLE_CELL_PAD_X;
            cells[i]->y = LAY_TABLE_CELL_PAD_Y;
"""

# The discriminated mutation: align the content block instead of its lines. A
# single-line cell cannot tell the two apart - a wrapped right-aligned cell can.
ALIGN_BLOCK = """            if (align == 3 || align == 2) {
                double slack = content_w - cells[i]->w;
                if (slack > 0.0) {
                    cells[i]->x = LAY_TABLE_CELL_PAD_X + (align == 3 ? slack : slack / 2.0);
                }
            } else {
                cells[i]->x = LAY_TABLE_CELL_PAD_X;
            }
            cell_box->x = x;
            cell_box->y = 0.0;
            cell_box->w = col_w[i];
            cell_box->h = row_h + 2.0 * LAY_TABLE_CELL_PAD_Y;
            cells[i]->y = LAY_TABLE_CELL_PAD_Y;
"""

muts = {
    # `+ 0.0 * d` and `0.0 * line_h` keep the compiler quiet under /WX (an unused
    # local is an error here); the value is what the mutation claims it is.
    'equal': (LAY, 'col_w[i] = width * (double)(d > 0 ? d : 1) / (double)total;',
                   'col_w[i] = width / (double)columns + 0.0 * (double)d;'),
    'padx': (LAY, '#define LAY_TABLE_CELL_PAD_X 8.0 ', '#define LAY_TABLE_CELL_PAD_X 4.0 '),
    'pady': (LAY, '#define LAY_TABLE_CELL_PAD_Y 4.0 ', '#define LAY_TABLE_CELL_PAD_Y 0.0 '),
    'noright': (LAY, 'if (align == 3 || align == 2) {', 'if (align == 2) {'),
    'block': (LAY, ALIGN_OLD, ALIGN_BLOCK),
    'center': (LAY, 'line->x = align == 3 ? slack : slack / 2.0;', 'line->x = slack;'),
    'rowh': (LAY, '            if (cells[laid]->h > row_h) row_h = cells[laid]->h;\n', ''),
    'celltop': (LAY, '            cells[i]->y = LAY_TABLE_CELL_PAD_Y;',
                     '            cells[i]->y = 0.0;'),
    'inlist': (LAY, """    box->baseline = box->first_child ? box->first_child->baseline : y;
    lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return box;

fail:""",
                    """    box->baseline = box->first_child ? box->first_child->baseline : y;
    lay_space(box, 0.0, LAY_PARAGRAPH_SPACE);
    return box;

fail:"""),
    'dashstore': (MDB, '        dashes[i] = run;', '        dashes[i] = 1;'),
}

MUTATIONS = muts
FILES = sorted({v[0] for v in MUTATIONS.values()})

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
