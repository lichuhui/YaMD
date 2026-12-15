"""Historical single-mutation helper (M3): `mutate.py`.

    python tools/mutate/mutate1.py <name|restore>

Baseline is `git show HEAD:<file>`; the touched files must match HEAD
before a mutation applies, and `restore` only rewrites a file whose
content is one of this script's mutations applied to HEAD.
"""
import sys

from runner import named_main

p = 'src/core/layout.c'
muts = {
 'fallback': ("    if (lay_is_word(prev) && lay_is_word(cur)) return 0;\n    return 1;",
              "    if (lay_is_word(prev) && lay_is_word(cur)) return 0;\n    return 0;"),
 'word':     ("    if (lay_is_word(prev) && lay_is_word(cur)) return 0;",
              "    if (lay_is_word(prev) && lay_is_word(cur) && prev != 'a') return 0;"),
 'closing':  ("    if (lay_is_closing(cur)) return 0;",
              "    if (lay_is_closing(cur) && cur != 0xFF0C) return 0;"),
 'opening':  ("    if (lay_is_opening(prev)) return 0;",
              "    if (lay_is_opening(prev) && prev != 0xFF08) return 0;"),
 'space':    ("    if (lay_is_space(prev)) return 1;",
              "    if (lay_is_space(prev) && prev != ' ') return 1;"),
}

MUTATIONS = {k: ('src/core/layout.c', v[0], v[1]) for k, v in muts.items()}
FILES = ['src/core/layout.c']

if __name__ == "__main__":
    raise SystemExit(named_main(FILES, MUTATIONS, sys.argv))
