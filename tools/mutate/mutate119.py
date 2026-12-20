"""Mutations for round 141: CJK-friendly emphasis flanking (TC-MD-006 /
TC-MD-003 / TC-LAY-017) - CJK classification table and the relaxed flanking
rules for punctuation inside Chinese text."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

MD = "src/core/md.c"
INLINE = "src/core/md_inline.c"
UNICODE = "src/core/md_unicode.inc"
FILES = [MD, INLINE, UNICODE]
CM = "TC-MD-006"
CS = "TC-MD-003"
CL = "TC-LAY-017"

MUTATIONS = [
    ('cjk_never', MD,
     '''int md_is_cjk_char(unsigned int cp) {
    if (cp < 0x80) return 0;
    return md_in_ranges(k_md_cjk_ranges,
                        sizeof k_md_cjk_ranges / sizeof k_md_cjk_ranges[0], cp);
}''',
     '''int md_is_cjk_char(unsigned int cp) {
    (void)cp;
    return 0;
}''',
     CL, 'CJK characters are never recognised, so view runs keep literal **'),
    ('cjk_ascii_true', MD,
     '''int md_is_cjk_char(unsigned int cp) {
    if (cp < 0x80) return 0;''',
     '''int md_is_cjk_char(unsigned int cp) {
    if (cp < 0x80) return 1;''',
     CS, 'ASCII letters and punctuation are classified as CJK, breaking Latin flanking'),
    ('cjk_range_missing_colon', UNICODE,
     '    { 0x0FF01, 0x0FFBE },',
     '    { 0x0FF01, 0x0FF19 },\n    { 0x0FF1B, 0x0FFBE },',
     CM, 'full-width colon is dropped from the CJK range table'),
    ('flank_before_nonpunct_counts_cjk', INLINE,
     '        int before_nonpunct = before_punct && !before_cjk;',
     '        int before_nonpunct = before_punct;',
     CM, 'CJK punctuation still blocks a closing delimiter as non-CJK punctuation'),
    ('flank_after_nonpunct_counts_cjk', INLINE,
     '        int after_nonpunct = after_punct && !after_cjk;',
     '        int after_nonpunct = after_punct;',
     CM, 'CJK punctuation still blocks an opening delimiter as non-CJK punctuation'),
    ('flank_open_drop_before_cjk', INLINE,
     '''        can_open = !after_ws && (!after_nonpunct || before_ws || before_nonpunct ||
                                 before_cjk || before_ivs);''',
     '''        can_open = !after_ws && (!after_nonpunct || before_ws || before_nonpunct ||
                                 before_ivs);''',
     CM, 'a CJK character before the opening delimiter no longer relaxes flanking'),
    ('flank_close_drop_after_cjk', INLINE,
     '''        can_close = !before_ws && (!before_nonpunct || after_ws || after_nonpunct ||
                                   after_cjk);''',
     '''        can_close = !before_ws && (!before_nonpunct || after_ws || after_nonpunct);''',
     CM, 'a CJK character after the closing delimiter no longer relaxes flanking'),
    ('underscore_open_relaxed', INLINE,
     '        can_open = left && (!right || before_punct);',
     '        can_open = left;',
     CM, 'intraword underscore opening restriction is removed'),
    ('underscore_close_relaxed', INLINE,
     '        can_close = right && (!left || after_punct);',
     '        can_close = right;',
     CM, 'intraword underscore closing restriction is removed'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
