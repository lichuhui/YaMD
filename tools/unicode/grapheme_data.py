#!/usr/bin/env python3
"""Generate src/core/grapheme_data.h from the Unicode Character Database.

Usage:
    python3 tools/unicode/grapheme_data.py \
        GraphemeBreakProperty.txt emoji-data.txt DerivedCoreProperties.txt \
        src/core/grapheme_data.h

The three inputs are the files of the same Unicode version under
ucd/auxiliary, ucd/emoji and ucd/ respectively. Only the properties the
grapheme rules in core/grapheme.c read are emitted:

  * Grapheme_Cluster_Break (GraphemeBreakProperty.txt)
  * Extended_Pictographic (emoji-data.txt)
  * Indic_Conjunct_Break (DerivedCoreProperties.txt, UAX #29 GB9c)

The output is a sorted range table per property, so lookup is a binary
search at run time.
"""
import sys
from pathlib import Path

GCB_NAMES = [
    'Other', 'CR', 'LF', 'Control', 'Extend', 'ZWJ', 'Regional_Indicator',
    'Prepend', 'SpacingMark', 'L', 'V', 'T', 'LV', 'LVT',
]
INCB_VALUES = {'Consonant': 1, 'Linker': 2, 'Extend': 3}


def parse_property(path, wanted):
    """Yields (lo, hi, value) for lines whose property column is wanted."""
    for raw in Path(path).read_text(encoding='utf-8').splitlines():
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        parts = [part.strip() for part in line.split(';')]
        if len(parts) < 2 or parts[1] not in wanted:
            continue
        field = parts[0]
        if '..' in field:
            lo, hi = (int(x, 16) for x in field.split('..'))
        else:
            lo = hi = int(field, 16)
        yield lo, hi, parts[2] if len(parts) > 2 else parts[1]


def parse_incb(path):
    """InCB lines are `range ; InCB; Value`, unlike the two-column tables."""
    for raw in Path(path).read_text(encoding='utf-8').splitlines():
        line = raw.split('#', 1)[0].strip()
        if not line:
            continue
        parts = [part.strip() for part in line.split(';')]
        if len(parts) < 3 or parts[1] != 'InCB' or parts[2] not in INCB_VALUES:
            continue
        field = parts[0]
        if '..' in field:
            lo, hi = (int(x, 16) for x in field.split('..'))
        else:
            lo = hi = int(field, 16)
        yield lo, hi, INCB_VALUES[parts[2]]


def merge(ranges):
    """Sorts and merges adjacent ranges of the same value."""
    out = []
    for lo, hi, value in sorted(ranges):
        if out and out[-1][2] == value and lo <= out[-1][1] + 1:
            out[-1] = (out[-1][0], max(out[-1][1], hi), value)
        else:
            out.append((lo, hi, value))
    return out


def main(argv):
    if len(argv) != 5:
        print(__doc__)
        return 2
    gcb_path, emoji_path, core_path, out_path = argv[1:]

    gcb = merge(parse_property(gcb_path, set(GCB_NAMES[1:])))
    emoji = merge((lo, hi, 'Extended_Pictographic')
                  for lo, hi, value in parse_property(emoji_path, {'Extended_Pictographic'}))
    incb = merge(parse_incb(core_path))

    lines = [
        '/* Generated from Unicode 17.0.0:',
        ' *   auxiliary/GraphemeBreakProperty.txt',
        ' *   emoji/emoji-data.txt (Extended_Pictographic)',
        ' *   DerivedCoreProperties.txt (Indic_Conjunct_Break)',
        ' * Do not edit by hand; regenerate with tools/unicode/grapheme_data.py. */',
        '#ifndef YAMD_CORE_GRAPHEME_DATA_H',
        '#define YAMD_CORE_GRAPHEME_DATA_H',
        '',
        '#include <stdint.h>',
        '',
        'typedef struct yamd_grapheme_range {',
        '    uint32_t lo, hi;',
        '    unsigned char prop;',
        '} yamd_grapheme_range;',
        '',
        'enum {',
    ]
    for index, name in enumerate(GCB_NAMES):
        enum_name = name.upper().replace('REGIONAL_INDICATOR', 'RI')
        lines.append('    YAMD_GCB_%s = %d,' % (enum_name, index))
    lines += [
        '};',
        '',
        'enum {',
        '    YAMD_INCB_NONE = 0,',
        '    YAMD_INCB_CONSONANT = 1,',
        '    YAMD_INCB_LINKER = 2,',
        '    YAMD_INCB_EXTEND = 3,',
        '};',
        '',
        'static const yamd_grapheme_range k_grapheme_ranges[] = {',
    ]
    for lo, hi, value in gcb:
        lines.append('    {0x%X, 0x%X, YAMD_GCB_%s},' %
                     (lo, hi, value.upper().replace('REGIONAL_INDICATOR', 'RI')))
    lines += ['};', '', 'static const yamd_grapheme_range k_extended_pictographic[] = {']
    for lo, hi, _ in emoji:
        lines.append('    {0x%X, 0x%X, 0},' % (lo, hi))
    lines += ['};', '', 'static const yamd_grapheme_range k_incb_ranges[] = {']
    for lo, hi, value in incb:
        lines.append('    {0x%X, 0x%X, %d},' % (lo, hi, value))
    lines += ['};', '', '#endif /* YAMD_CORE_GRAPHEME_DATA_H */', '']

    Path(out_path).write_text('\n'.join(lines), encoding='utf-8')
    print('grapheme ranges: %d, emoji ranges: %d, InCB ranges: %d' %
          (len(gcb), len(emoji), len(incb)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
