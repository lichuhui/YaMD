"""Mutations for round 136: device-pixel-aligned document canvas painting
(TC-VIEW-005) and glyph-cache memo invalidation on table rehash (TC-VIEW-006)."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

VIEW = "src/shell/doc_view.c"
CACHE = "src/core/glyph_cache.c"
FILES = [VIEW, CACHE]
C5 = "TC-VIEW-005"
C6 = "TC-VIEW-006"

MUTATIONS = [
    ('view_snap_x_floor', VIEW,
     '        float px0 = floorf(x * sx + 0.5f);',
     '        float px0 = floorf(x * sx);',
     C5, 'horizontal origin is truncated instead of rounded to a device pixel'),
    ('view_snap_y_floor', VIEW,
     '        float py0 = floorf(y * sx + 0.5f);',
     '        float py0 = floorf(y * sx);',
     C5, 'vertical origin is truncated instead of rounded to a device pixel'),
    ('view_snap_x_keep_fraction', VIEW,
     '        float px0 = floorf(x * sx + 0.5f);',
     '        float px0 = x * sx + 0.5f;',
     C5, 'horizontal origin keeps a fractional device coordinate'),
    ('view_snap_y_keep_fraction', VIEW,
     '        float py0 = floorf(y * sx + 0.5f);',
     '        float py0 = y * sx + 0.5f;',
     C5, 'vertical origin keeps a fractional device coordinate'),
    ('view_width_unsnapped', VIEW,
     '        yamd_ui_image_paint(ui, view->image, px0 / sx, py0 / sx, (float)pw / sx,\n                            (float)ph / sx);',
     '        yamd_ui_image_paint(ui, view->image, px0 / sx, py0 / sx, w,\n                            (float)ph / sx);',
     C5, 'painted width keeps the fractional logical width'),
    ('view_height_unsnapped', VIEW,
     '        yamd_ui_image_paint(ui, view->image, px0 / sx, py0 / sx, (float)pw / sx,\n                            (float)ph / sx);',
     '        yamd_ui_image_paint(ui, view->image, px0 / sx, py0 / sx, (float)pw / sx,\n                            h);',
     C5, 'painted height keeps the fractional logical height'),
    ('cache_rehash_generation_removed', CACHE,
     '    cache->generation++;\n    cache->slots = slots;',
     '    cache->slots = slots;',
     C6, 'rehash keeps memos pointing into the freed slot array'),
    ('cache_rehash_entries_dropped', CACHE,
     '    for (i = 0; i < cache->capacity; i++) {\n        glyph_entry *old = &cache->slots[i];\n        if (!old->face) continue;\n        *find_slot(slots, capacity, old->face, old->gid, old->px, old->pad) = *old;\n    }',
     '    for (i = 0; i < cache->capacity; i++) {\n        glyph_entry *old = &cache->slots[i];\n        if (!old->face) continue;\n        (void)find_slot(slots, capacity, old->face, old->gid, old->px, old->pad);\n    }',
     C6, 'rehash drops all old glyph entries'),
    ('cache_memo_generation_test', CACHE,
     '        if (m->face == face && m->gid == gid && m->px == px_per_em && m->pad == pad &&\n            m->generation == cache->generation) {',
     '        if (m->face == face && m->gid == gid && m->px == px_per_em && m->pad == pad &&\n            m->generation != cache->generation) {',
     C6, 'memo hits only when its generation is stale'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
