"""Mutations for the recovery-snapshot and autosave loops (TC-FILE-008/009).

Each mutation breaks one property the cases pin down: the immediate first
snapshot and its 10-second refresh, the snapshot container and restored state,
the recovered markers and cleanup on save, the autosave interval/skip/disable
rules, and the configuration key.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

APP = "src/shell/app.c"
REC = "src/service/recovery.c"
SET = "src/service/settings.c"
FILES = [APP, REC, SET]

MUTATIONS = [
    (
        "nofirstsnapshot",
        APP,
        "        if (!app->snapshot_armed) {\n"
        "            app->snapshot_armed = 1;\n"
        "            app->snapshot_next_at = now;\n"
        "        }",
        "        if (!app->snapshot_armed) {\n"
        "            app->snapshot_armed = 1;\n"
        "            app->snapshot_next_at = now + 10.0;\n"
        "        }",
        "TC-FILE-008",
        "the first dirty frame no longer writes a snapshot immediately",
    ),
    (
        "snapshotonlyonce",
        APP,
        "            app->snapshot_next_at = now + 10.0;\n"
        "        }\n"
        "    } else {\n"
        "        app->snapshot_armed = 0;",
        "            app->snapshot_next_at = now + 1000.0;\n"
        "        }\n"
        "    } else {\n"
        "        app->snapshot_armed = 0;",
        "TC-FILE-008",
        "the snapshot is not refreshed when the 10-second boundary passes",
    ),
    (
        "snapshottruncated",
        REC,
        "    put_u64(header + 56, (uint64_t)text_len);",
        "    put_u64(header + 56, (uint64_t)(text_len / 2));",
        "TC-FILE-008",
        "the snapshot header records half the text length",
    ),
    (
        "recoverednotmodified",
        APP,
        "    app->doc.modified = 1;\n"
        "    app->recovered = 1;",
        "    app->doc.modified = 0;\n"
        "    app->recovered = 1;",
        "TC-FILE-008",
        "a recovered document is treated as saved",
    ),
    (
        "recoveredtitleplain",
        APP,
        "             app->recovered ? \" (Recovered)\" : \"\", app->doc.modified ? \" *\" : \"\");",
        "             \"\", app->doc.modified ? \" *\" : \"\");",
        "TC-FILE-008",
        "the title no longer marks a recovered document",
    ),
    (
        "savenotremovesnapshot",
        APP,
        "        app_recovery_clear(app, 1);\n"
        "        app->recovered = 0;\n"
        "        app->autosave_armed = 0;\n"
        "        yamd_app_title(app);\n"
        "        return 1;\n"
        "    }",
        "        app->recovered = 0;\n"
        "        app->autosave_armed = 0;\n"
        "        yamd_app_title(app);\n"
        "        return 1;\n"
        "    }",
        "TC-FILE-008",
        "saving leaves the recovery snapshot file behind",
    ),
    (
        "autosavezerointervalon",
        APP,
        "    if (app->settings.auto_save_interval > 0 &&\n"
        "        app->doc.modified && app->doc.path && !app->recovered) {",
        "    if (app->doc.modified && app->doc.path && !app->recovered) {",
        "TC-FILE-009",
        "an interval of 0 still runs timed autosave",
    ),
    (
        "autosaveeveryframe",
        APP,
        "    if (!*armed) {\n"
        "        *armed = 1;\n"
        "        *next_at = now + delay;\n"
        "        return 0;\n"
        "    }",
        "    if (!*armed) {\n"
        "        *armed = 1;\n"
        "        *next_at = now;\n"
        "        return 0;\n"
        "    }",
        "TC-FILE-009",
        "autosave timer becomes due immediately instead of waiting the configured interval",
    ),
    (
        "autosaveclearssnapshotflag",
        APP,
        "            if (yamd_file_save(&app->doc, err, sizeof err)) {\n"
        "                app_recovery_clear(app, 1);\n"
        "                app->recovered = 0;",
        "            if (yamd_file_save(&app->doc, err, sizeof err)) {\n"
        "                app->snapshot_active = 0;\n"
        "                app->recovered = 0;",
        "TC-FILE-009",
        "a successful autosave forgets the snapshot without removing its file",
    ),
    (
        "autosaveoverwritesexternal",
        APP,
        "            if (yamd_file_save(&app->doc, err, sizeof err)) {\n"
        "                app_recovery_clear(app, 1);",
        "            if (yamd_file_save_overwrite(&app->doc, err, sizeof err)) {\n"
        "                app_recovery_clear(app, 1);",
        "TC-FILE-009",
        "autosave overwrites an externally changed file",
    ),
    (
        "settingignored",
        SET,
        "            parsed.auto_save_interval = value >= 0 ? value : 300;",
        "            (void)value;",
        "TC-FILE-009",
        "the auto_save_interval config key is parsed but ignored",
    ),
]


if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
