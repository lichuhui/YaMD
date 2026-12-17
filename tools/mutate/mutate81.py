"""Mutations for image reference updates when an image file is moved to the
trash and when that file operation is undone (TC-IMG-114): both directions
rewrite relative/./ and <img src> destinations across active and inactive tabs."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

AP = "src/shell/app.c"
FILES = [AP]

MUTATIONS = [
    ('app_trash_skips_ref_update', AP,
     "            (void)yamd_app_update_image_refs(app, path, out);\n            app_select_file(app, \"\");",
     "            app_select_file(app, \"\");",
     'TC-IMG-114',
     'moving an image to the trash leaves document references pointing at the old path'),
    ('app_trash_undo_skips_ref_update', AP,
     "        if (ok) {\n            (void)yamd_app_update_image_refs(app, app->fs_undo.to, app->fs_undo.from);\n            app_select_file(app, app->fs_undo.from);\n        }",
     "        if (ok) {\n            app_select_file(app, app->fs_undo.from);\n        }",
     'TC-IMG-114',
     'undoing the trash restores the file but leaves references pointing at the trash copy'),
    ('ref_rewrite_ignores_old_path', AP,
     "        if (!yamd_image_path_equal(ref->path, old_path)) continue;",
     "        (void)old_path;\n        if (yamd_image_path_equal(ref->path, new_path)) continue;",
     'TC-IMG-114',
     'reference rewriting skips the file that was moved (matching the new path instead of the old one)'),
    ('ref_rewrite_drops_dot_prefix', AP,
     "        style.image_path_dot_prefix = ref->dot_prefix;",
     "        style.image_path_dot_prefix = 0;",
     'TC-IMG-114',
     'rewritten references lose the original ./ prefix'),
    ('ref_rewrite_forces_absolute', AP,
     "        style.image_path_relative = !ref->absolute;",
     "        style.image_path_relative = 0;",
     'TC-IMG-114',
     'rewritten references become absolute paths instead of staying relative'),
    ('ref_update_skips_inactive_tabs', AP,
     "        if (i == app->active_tab) continue;\n        if (app_update_image_refs_doc(&app->tabs[i].doc, old_path, new_path)) changed = 1;",
     "        if (i != app->active_tab) continue;\n        if (app_update_image_refs_doc(&app->tabs[i].doc, old_path, new_path)) changed = 1;",
     'TC-IMG-114',
     'only the active document is rewritten while other open tabs keep stale references'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
