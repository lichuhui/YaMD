"""Mutations for ordered-list nesting round-trips (TC-WYS-010).

Run from anywhere:  python tools/mutate/mutate40.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

RULES = "src/core/edit_rules.c"
FILES = [RULES]

MUTATIONS = [
    (
        "orderedindentkeepnumber",
        RULES,
        "            changed = shift_item_lines(doc, item, 1, step, item->ordered ? 1 : 0);",
        "            changed = shift_item_lines(doc, item, 1, step, 0);",
        "TC-WYS-010",
        "indenting an ordered item keeps its old number, so '   2. two' stays a lazy continuation",
    ),
    (
        "orderedoutdentnonumber",
        RULES,
        "                        if (on > 0 && on < 100000000) new_number = on + 1;",
        "                        if (on > 0 && on < 1) new_number = on + 1;",
        "TC-WYS-010",
        "outdenting a nested ordered item removes the indent but leaves the nested number 1",
    ),
    (
        "orderedindentownpadding",
        RULES,
        "            if (item->prev->padding > 0) step = (size_t)item->prev->padding;",
        "            if (item->prev->padding > 0) step = (size_t)item->padding;",
        "TC-WYS-010",
        "indent step uses the item's own padding, which is wrong after '10.' shrinks to '1.'",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
