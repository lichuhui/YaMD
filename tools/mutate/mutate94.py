"""Mutations for the export workflow limitations (TC-IO-013/015/016/017/018,
TC-PREF-001): background export progress/cancel, default export folder and
direct Export with last settings, multi-line fragments, per-format theme,
front matter export overrides and the atomic writer's cancel checks."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IO = "src/service/io.c"
IM = "src/service/image_manage.c"
ST = "src/service/settings.c"
SH = "src/shell/shell.c"
AP = "src/shell/app.c"
FILES = [IO, IM, ST, SH, AP]
C13 = "TC-IO-013"
C15 = "TC-IO-015"
C16 = "TC-IO-016"
C17 = "TC-IO-017"
C18 = "TC-IO-018"
CP = "TC-PREF-001"

MUTATIONS = [
    # ---- io.c: strict export skips front matter ----
    ('io_strict_no_skip', IO,
     '        skip = io_skip_front_matter(src, src_len);',
     '        skip = 0;',
     C18, 'strict export renders the front matter block as content'),
    ('io_skip_first_line', IO,
     '    if (!io_line_is(s, end, "---")) return 0;',
     '    if (!io_line_is(s, end, "---")) return len;',
     'TC-IO-001', 'a strict document without front matter is skipped entirely'),
    ('io_skip_closing', IO,
     '            return end < len ? end + 1 : len;\n        pos = end < len ? end + 1 : len;',
     '            return 0;\n        pos = end < len ? end + 1 : len;',
     C18, 'front matter is never skipped in strict mode'),

    # ---- io.c: atomic writer cancel checks ----
    ('io_write_cancel_first', IO,
     '    if (cancelled && cancelled(cancel_user)) {\n'
     '        io_error(err, err_cap, "cancelled");\n'
     '        return 0;\n'
     '    }\n'
     '    fs = yamd_fs_active();',
     '    if (0) {\n'
     '        io_error(err, err_cap, "cancelled");\n'
     '        return 0;\n'
     '    }\n'
     '    fs = yamd_fs_active();',
     C13, 'the writer never polls cancel before writing'),
    ('io_write_cancel_second', IO,
     '    if (cancelled && cancelled(cancel_user)) {\n'
     '        if (fs->discard) fs->discard(fs->user, tmp);\n'
     '        io_error(err, err_cap, "cancelled");\n'
     '        return 0;\n'
     '    }',
     '    if (0) {\n'
     '        if (fs->discard) fs->discard(fs->user, tmp);\n'
     '        io_error(err, err_cap, "cancelled");\n'
     '        return 0;\n'
     '    }',
     C13, 'a cancel after the temporary file is written is ignored'),
    ('io_write_cancel_msg', IO,
     '        if (fs->discard) fs->discard(fs->user, tmp);\n'
     '        io_error(err, err_cap, "cancelled");',
     '        if (fs->discard) fs->discard(fs->user, tmp);\n'
     '        io_error(err, err_cap, "canceled");',
     C13, 'the writer reports the wrong cancel message'),

    # ---- io.c: front matter export overrides ----
    ('io_fm_format_apply', IO,
     '        if (f >= 0) {\n            options->format = f;\n            applied++;\n        }',
     '        if (f >= 0) {\n            options->format = YAMD_EXPORT_HTML;\n            applied++;\n        }',
     C18, 'front matter format never changes the format'),
    ('io_fm_format_guard', IO,
     '        if (f >= 0) {\n            options->format = f;',
     '        if (f < 0) {\n            options->format = f;',
     C18, 'front matter format is applied only when unknown'),
    ('io_fm_theme_trim_start', IO,
     '        while (a < end && (val[a] == \' \' || val[a] == \'\\t\')) a++;',
     '        while (0) a++;',
     C18, 'leading spaces in the front matter theme name are kept'),
    ('io_fm_theme_trim_end', IO,
     '        while (end > a && (val[end - 1] == \' \' || val[end - 1] == \'\\t\')) end--;',
     '        while (0) end--;',
     C18, 'trailing spaces in the front matter theme name are kept'),
    ('io_fm_theme_copy', IO,
     '                snprintf(options->theme, sizeof options->theme, "%s", trimmed);',
     '                snprintf(options->theme, sizeof options->theme, "%s", val);',
     C18, 'the untrimmed theme value is stored'),
    ('io_fm_theme_valid', IO,
     '            if (io_theme_name_valid(trimmed)) {',
     '            if (1) {',
     C18, 'an unsafe front matter theme name is accepted'),
    ('io_theme_slash', IO,
     '        if (c < 0x20 || c == 0x7F || c == \'/\' || c == \'\\\\\' || c == \':\') return 0;',
     '        if (c < 0x20 || c == 0x7F || c == \'\\\\\' || c == \':\') return 0;',
     C18, 'a theme name with a slash is accepted'),
    ('io_theme_dotdot', IO,
     '    if (strstr(s, "..")) return 0;',
     '    if (0) return 0;',
     C18, 'a theme name containing .. is accepted'),
    ('io_fm_include_theme', IO,
     '        options->include_theme = b;\n        applied++;',
     '        options->include_theme = !b;\n        applied++;',
     C18, 'front matter include-theme is applied inverted'),
    ('io_fm_outline', IO,
     '        options->outline = b;\n        applied++;',
     '        options->outline = 0;\n        applied++;',
     C18, 'front matter outline true is ignored'),
    ('io_fm_embed', IO,
     '        options->embed_images = b;\n        applied++;',
     '        options->embed_images = 0;\n        applied++;',
     C18, 'front matter embed-images true is ignored'),
    ('io_fm_strict', IO,
     '        options->strict = b;\n        applied++;',
     '        options->strict = 1;\n        applied++;',
     C18, 'front matter strict false is ignored'),
    ('io_fm_head_extra', IO,
     '            snprintf(options->head_extra, sizeof options->head_extra, "%s", val);',
     '            snprintf(options->body_extra, sizeof options->body_extra, "%s", val);',
     C18, 'the front matter head fragment lands in body_extra'),
    ('io_fm_body_extra', IO,
     '            snprintf(options->body_extra, sizeof options->body_extra, "%s", val);',
     '            snprintf(options->head_extra, sizeof options->head_extra, "%s", val);',
     C18, 'the front matter body fragment lands in head_extra'),
    ('io_bool_yes', IO,
     '    if (io_ci_equal(v, "true") || io_ci_equal(v, "yes") || io_ci_equal(v, "on") ||',
     '    if (io_ci_equal(v, "true") || io_ci_equal(v, "yez") || io_ci_equal(v, "on") ||',
     C18, 'the boolean word yes is not recognized'),
    ('io_bool_off', IO,
     '    if (io_ci_equal(v, "false") || io_ci_equal(v, "no") || io_ci_equal(v, "off") ||',
     '    if (io_ci_equal(v, "false") || io_ci_equal(v, "no") || io_ci_equal(v, "of") ||',
     C18, 'the boolean word off is not recognized'),

    # ---- image_manage.c: generic front matter getter ----
    ('im_fm_get_found', IM,
     '    (void)im_fm_get_value(&fm, src, key, out, cap, &found);\n    return found;',
     '    (void)im_fm_get_value(&fm, src, key, out, cap, &found);\n    return 1;',
     C18, 'an absent front matter key reports present'),

    # ---- settings.c: export_theme and export_dir ----
    ('st_export_dir_load', ST,
     '            if (raw_len > 0 && !settings_expand_path(raw, base_dir, parsed.export_dir,\n'
     '                                                     sizeof parsed.export_dir))\n'
     '                goto fail;',
     '            if (raw_len == 0 && !settings_expand_path(raw, base_dir, parsed.export_dir,\n'
     '                                                    sizeof parsed.export_dir))\n'
     '                goto fail;',
     CP, 'a configured export folder is not loaded'),
    ('st_export_theme_clean', ST,
     '                snprintf(parsed.export_opts.theme, sizeof parsed.export_opts.theme, "%s",\n'
     '                         cleaned);',
     '                snprintf(parsed.export_opts.theme, sizeof parsed.export_opts.theme, "%s",\n'
     '                         raw);',
     CP, 'the export theme name is not trimmed'),
    ('st_export_theme_valid', ST,
     '            } else if (strlen(raw) == raw_len &&\n'
     '                       yamd_settings_clean_theme_name(raw, cleaned, sizeof cleaned)) {\n'
     '                snprintf(parsed.export_opts.theme, sizeof parsed.export_opts.theme, "%s",\n'
     '                         cleaned);\n'
     '            }',
     '            } else if (strlen(raw) == raw_len &&\n'
     '                       (yamd_settings_clean_theme_name(raw, cleaned, sizeof cleaned) ||\n'
     '                        (snprintf(cleaned, sizeof cleaned, "%s", raw), 1))) {\n'
     '                snprintf(parsed.export_opts.theme, sizeof parsed.export_opts.theme, "%s",\n'
     '                         cleaned);\n'
     '            }',
     CP, 'an unsafe export theme name from config is accepted'),
    ('st_save_export_theme', ST,
     '    if (ok) ok = settings_put_escaped(f, settings->export_opts.theme);',
     '    if (ok) ok = settings_put_escaped(f, "");',
     CP, 'the export theme is not written'),
    ('st_save_export_dir', ST,
     '    if (ok) ok = settings_put_escaped(f, settings->export_dir);',
     '    if (ok) ok = settings_put_escaped(f, "");',
     CP, 'the export folder is not written'),

    # ---- shell.c: export dialog theme, multi-line fragments, status bar, prefs ----
    ('sh_dialog_theme_id', SH,
     '        (void)cui_input_ex(ctx, "export-theme", shell->export_work.theme,\n'
     '                           sizeof shell->export_work.theme, &io);',
     '        (void)cui_input_ex(ctx, "export-theme2", shell->export_work.theme,\n'
     '                           sizeof shell->export_work.theme, &io);',
     C16, 'the export theme input has the wrong id'),
    ('sh_dialog_theme_field', SH,
     '        (void)cui_input_ex(ctx, "export-theme", shell->export_work.theme,\n'
     '                           sizeof shell->export_work.theme, &io);',
     '        (void)cui_input_ex(ctx, "export-theme", shell->export_work.head_extra,\n'
     '                           sizeof shell->export_work.head_extra, &io);',
     C16, 'the export theme input edits the head fragment'),
    ('sh_dialog_head_textarea', SH,
     '        (void)cui_textarea_ex(ctx, "export-head-extra", shell->export_work.head_extra,\n'
     '                              sizeof shell->export_work.head_extra, &io);',
     '        (void)cui_input_ex(ctx, "export-head-extra", shell->export_work.head_extra,\n'
     '                           sizeof shell->export_work.head_extra, &io);',
     C16, 'the head fragment is a single-line input again'),
    ('sh_status_export_branch', SH,
     '    if (frame->export_active) {\n'
     '        /* A background export takes the saved-state slot: progress with a',
     '    if (0) {\n'
     '        /* A background export takes the saved-state slot: progress with a',
     C13, 'the status bar never shows export progress'),
    ('sh_status_export_cancel', SH,
     '        if (cui_status_bar_item_ex(ctx, "Cancel export", &io)) shell->export_cancel_request = 1;',
     '        if (cui_status_bar_item_ex(ctx, "Cancel export", &io)) shell->export_cancel_request = 0;',
     C13, 'the status bar Cancel export item does nothing'),
    ('sh_pref_export_dir_id', SH,
     '    (void)cui_input_ex(ctx, "export-dir", shell->preferences_export_dir,\n'
     '                       sizeof shell->preferences_export_dir, &io);',
     '    (void)cui_input_ex(ctx, "export-dir2", shell->preferences_export_dir,\n'
     '                       sizeof shell->preferences_export_dir, &io);',
     C17, 'the export folder input has the wrong id'),

    # ---- app.c: background job worker and memory ----
    ('ap_job_text_len', AP,
     '    text = yamd_doc_text(&app->doc);\n    len = text ? app->doc.len : 0;',
     '    text = yamd_doc_text(&app->doc);\n    len = 0;',
     C13, 'the worker renders an empty document snapshot'),
    ('ap_job_title', AP,
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";\n'
     '    snprintf(job->title, sizeof job->title, "%s", base);',
     '    base = "Document";\n'
     '    snprintf(job->title, sizeof job->title, "%s", base);',
     C13, 'the worker ignores the document name for the HTML title'),
    ('ap_job_base_dir', AP,
     '    if (app->doc.path && app->doc.path[0])\n'
     '        (void)yamd_workspace_root_from_document(app->doc.path, job->base_dir,\n'
     '                                               sizeof job->base_dir);',
     '    if (app->doc.path && app->doc.path[0]) job->base_dir[0] = \'\\0\';',
     C16, 'embedded images lose the document base directory'),
    ('ap_job_themes_dir', AP,
     '    if (app->settings_path[0])\n'
     '        (void)yamd_theme_dir_from_config(app->settings_path, job->themes_dir,\n'
     '                                         sizeof job->themes_dir);',
     '    if (app->settings_path[0]) job->themes_dir[0] = \'\\0\';',
     C16, 'the worker never finds the themes directory'),
    ('ap_job_theme_override', AP,
     '    if (o->theme[0]) {\n'
     '        snprintf(job->theme_name, sizeof job->theme_name, "%s", o->theme);\n'
     '    } else {',
     '    if (0) {\n'
     '        snprintf(job->theme_name, sizeof job->theme_name, "%s", o->theme);\n'
     '    } else {',
     C16, 'the per-export theme override is ignored'),
    ('ap_job_theme_dark', AP,
     '        const char *name = app->shell.dark ? app->settings.dark_theme : app->settings.light_theme;',
     '        const char *name = app->settings.light_theme;',
     C16, 'dark mode exports the light theme CSS'),
    ('ap_worker_outline', AP,
     '    ho.outline = job->opts.outline ? 1 : 0;',
     '    ho.outline = 0;',
     C16, 'the worker ignores the outline option'),
    ('ap_worker_embed', AP,
     '    ho.embed_images = job->opts.embed_images ? 1 : 0;',
     '    ho.embed_images = 0;',
     C16, 'the worker ignores the embed-images option'),
    ('ap_worker_strict', AP,
     '    ho.strict = job->opts.strict ? 1 : 0;',
     '    ho.strict = 0;',
     C16, 'the worker ignores the strict option'),
    ('ap_worker_head', AP,
     '    ho.head_extra = job->opts.head_extra[0] ? job->opts.head_extra : NULL;',
     '    ho.head_extra = NULL;',
     C16, 'the worker ignores the extra head fragment'),
    ('ap_worker_body', AP,
     '    ho.body_extra = job->opts.body_extra[0] ? job->opts.body_extra : NULL;',
     '    ho.body_extra = NULL;',
     C16, 'the worker ignores the extra body fragment'),
    ('ap_worker_base_dir', AP,
     '    if (job->opts.embed_images && job->base_dir[0]) ho.base_dir = job->base_dir;',
     '    if (0) ho.base_dir = job->base_dir;',
     C16, 'the worker never passes the base directory for images'),
    ('ap_worker_theme_gate', AP,
     '    if (job->opts.include_theme && job->themes_dir[0] &&',
     '    if (job->themes_dir[0] &&',
     C16, 'theme CSS is embedded even when Include theme styles is off'),
    ('ap_worker_theme_css', AP,
     '        ho.css = css;',
     '        ho.css = NULL;',
     C16, 'the theme CSS read by the worker is dropped'),
    ('ap_worker_gate_or', AP,
     '    if (app_export_cancel_check(job) || (job->gate && job->gate(job->gate_user))) {',
     '    if (app_export_cancel_check(job) && (job->gate && job->gate(job->gate_user))) {',
     C13, 'a cancelling gate is ignored when the cancel flag is not set'),
    ('ap_worker_progress_50', AP,
     '    app_export_progress_set(job, 50);',
     '    app_export_progress_set(job, 20);',
     C13, 'progress at the gate is below 50'),
    ('ap_worker_cancel_flag', AP,
     '        if (app_export_cancel_check(job)) {\n'
     '            job->cancelled = 1;\n'
     '        } else {',
     '        if (0) {\n'
     '            job->cancelled = 1;\n'
     '        } else {',
     C13, 'a cancelled write is reported as a write failure'),

    # ---- app.c: validation and job submission ----
    ('ap_validate_format', AP,
     '    if (!yamd_export_format_available(o->format)) {\n'
     '        const char *label = yamd_export_format_label(o->format);',
     '    if (0) {\n'
     '        const char *label = yamd_export_format_label(o->format);',
     C16, 'unavailable formats are accepted by the export job'),
    ('ap_validate_format_msg', AP,
     '        snprintf(app->message, sizeof app->message, "%s export is not available yet",\n'
     '                 label ? label : "This");\n'
     '        return 0;\n'
     '    }\n'
     '    if (o->theme[0]',
     '        snprintf(app->message, sizeof app->message, "%s export is not available yet",\n'
     '                 label ? "This" : "This");\n'
     '        return 0;\n'
     '    }\n'
     '    if (o->theme[0]',
     C16, 'the unavailable-format message omits the format name'),
    ('ap_validate_theme', AP,
     '    if (o->theme[0] && !yamd_settings_clean_theme_name(o->theme, cleaned, sizeof cleaned)) {',
     '    if (o->theme[0] && yamd_settings_clean_theme_name(o->theme, cleaned, sizeof cleaned) == 2) {',
     C16, 'an unsafe export theme name is accepted'),
    ('ap_validate_theme_msg', AP,
     '        snprintf(app->message, sizeof app->message, "Invalid export theme name");',
     '        snprintf(app->message, sizeof app->message, "Invalid theme name");',
     C16, 'the invalid-theme error message is wrong'),
    ('ap_start_msg', AP,
     '    snprintf(app->message, sizeof app->message, "Exporting %s...", job->name);',
     '    snprintf(app->message, sizeof app->message, "Export %s...", job->name);',
     C13, 'the running message does not say Exporting'),
    ('ap_apply_cancel_msg', AP,
     '        snprintf(app->message, sizeof app->message, "Export cancelled");',
     '        snprintf(app->message, sizeof app->message, "Cancelled");',
     C13, 'the cancel message is wrong'),
    ('ap_apply_remember_flag', AP,
     '    if (job->remember) {\n'
     '        app->settings.export_opts = job->opts;',
     '    if (1) {\n'
     '        app->settings.export_opts = job->opts;',
     C18, 'every export overwrites the saved last settings'),
    ('ap_apply_remember_opts', AP,
     '    if (job->remember) {\n'
     '        app->settings.export_opts = job->opts;',
     '    if (job->remember) {\n'
     '        app->settings.export_opts.format = job->opts.format;',
     C16, 'the remembered export loses its options'),
    ('ap_apply_save_config', AP,
     '        if (app->settings_path[0] && !yamd_settings_save(&app->settings, app->settings_path))\n'
     '            yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);',
     '        if (0)\n'
     '            yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);',
     C16, 'the last export is never written to config.jsonc'),
    ('ap_poll_clear_job', AP,
     '            app->export_job = NULL;\n'
     '            app_export_apply(app, job);',
     '            app_export_apply(app, job);',
     C13, 'the finished export job is never cleared'),
    ('ap_poll_apply', AP,
     '            app->export_job = NULL;\n'
     '            app_export_apply(app, job);',
     '            app->export_job = NULL;\n'
     '            (void)job;',
     C13, 'the finished export result is never applied'),
    ('ap_cancel_api_idle', AP,
     'int yamd_app_cancel_export(yamd_app *app) {\n'
     '    if (!app || !app->export_job) return 0;',
     'int yamd_app_cancel_export(yamd_app *app) {\n'
     '    if (!app || !app->export_job) return 1;',
     C13, 'cancelling with no export reports success'),
    ('ap_progress_name', AP,
     '    if (name) *name = job->name;',
     '    if (name) *name = NULL;',
     C13, 'the export progress does not report the target name'),

    # ---- app.c: command and pending requests ----
    ('ap_cmd_busy', AP,
     '        if (app->export_job) {\n'
     '            snprintf(app->message, sizeof app->message, "An export is already running");\n'
     '            return 0;\n'
     '        }\n'
     '        app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);',
     '        if (0) {\n'
     '            snprintf(app->message, sizeof app->message, "An export is already running");\n'
     '            return 0;\n'
     '        }\n'
     '        app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);',
     C13, 'a second export can start while one is running'),
    ('ap_cmd_effective', AP,
     '        app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);\n'
     '        if (app->shell.export_work.format < 0 ||',
     '        app->shell.export_work = app->settings.export_opts;\n'
     '        if (app->shell.export_work.format < 0 ||',
     C18, 'the dialog opens without the front matter overrides'),
    ('ap_cmd_sanitize', AP,
     '        if (app->shell.export_work.format < 0 ||\n'
     '            app->shell.export_work.format >= YAMD_EXPORT_FORMAT_COUNT)\n'
     '            app->shell.export_work.format = YAMD_EXPORT_HTML;',
     '        if (app->shell.export_work.format < 0 &&\n'
     '            app->shell.export_work.format >= YAMD_EXPORT_FORMAT_COUNT)\n'
     '            app->shell.export_work.format = YAMD_EXPORT_HTML;',
     C16, 'an invalid saved format is not replaced by HTML'),
    ('ap_mode2_effective', AP,
     '            app_export_effective(app, &app->settings.export_opts, &app->shell.export_work);\n'
     '            if (app_export_validate(app, &app->shell.export_work)) {',
     '            app->shell.export_work = app->settings.export_opts;\n'
     '            if (app_export_validate(app, &app->shell.export_work)) {',
     C18, 'Export with last settings ignores the front matter overrides'),
    ('ap_mode2_exists', AP,
     '                    !app_path_exists(path)) {',
     '                    1) {',
     C17, 'Export with last settings overwrites an existing target without asking'),
    ('ap_mode2_direct_remember', AP,
     '                    (void)app_export_start(app, path, &app->shell.export_work, 0);',
     '                    (void)app_export_start(app, path, &app->shell.export_work, 1);',
     C18, 'the direct Export with last settings saves front matter overrides'),
    ('ap_mode2_remember_zero', AP,
     '                    app->shell.export_remember = 0;\n'
     '                    (void)app_open_export_picker(app);',
     '                    app->shell.export_remember = 1;\n'
     '                    (void)app_open_export_picker(app);',
     C18, 'the existing-target fallback remembers front matter overrides'),
    ('ap_mode1_remember_one', AP,
     '            app->shell.export_remember = 1;\n'
     '            (void)app_open_export_picker(app);',
     '            app->shell.export_remember = 0;\n'
     '            (void)app_open_export_picker(app);',
     C16, 'a dialog export no longer remembers the last settings'),
    ('ap_pending_remember_arg', AP,
     '            (void)app_export_start(app, path, &app->shell.export_work,\n'
     '                                   app->shell.export_remember);',
     '            (void)app_export_start(app, path, &app->shell.export_work, 1);',
     C18, 'the picker fallback always remembers the export'),
    ('ap_cancel_drain', AP,
     '    if (app->shell.export_cancel_request) {\n'
     '        app->shell.export_cancel_request = 0;\n'
     '        (void)yamd_app_cancel_export(app);\n'
     '    }',
     '    if (app->shell.export_cancel_request) {\n'
     '        app->shell.export_cancel_request = 0;\n'
     '        (void)0;\n'
     '    }',
     C13, 'the status bar Cancel export click never cancels the job'),

    # ---- app.c: effective options, default path, public export, picker ----
    ('ap_effective_fm', AP,
     '    (void)yamd_export_apply_front_matter(text ? text : "", text ? app->doc.len : 0, out);',
     '    (void)0;',
     C18, 'the effective export options ignore front matter'),
    ('ap_default_path_exportdir', AP,
     '    if (app->settings.export_dir[0]) {\n'
     '        d = app->settings.export_dir;\n'
     '    } else if (app->doc.path && app->doc.path[0]) {',
     '    if (0) {\n'
     '        d = app->settings.export_dir;\n'
     '    } else if (app->doc.path && app->doc.path[0]) {',
     C17, 'the default export path ignores the export folder'),
    ('ap_default_path_docdir', AP,
     '    } else if (app->doc.path && app->doc.path[0]) {\n'
     '        if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir)) d = dir;\n'
     '    } else if (app->workspace.root[0]) {\n'
     '        d = app->workspace.root;\n'
     '    }',
     '    } else if (app->doc.path && app->doc.path[0]) {\n'
     '        if (yamd_workspace_root_from_document(app->doc.path, dir, sizeof dir)) d = ".";\n'
     '    } else if (app->workspace.root[0]) {\n'
     '        d = app->workspace.root;\n'
     '    }',
     C16, 'the default export path ignores the document folder'),
    ('ap_default_path_untitled', AP,
     '    if (!d || !d[0]) return 0;\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled.md";',
     '    if (!d || !d[0]) return 0;\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "untitled.md";',
     C17, 'an untitled direct export uses a lower-case file name'),
    ('ap_default_path_ext', AP,
     '    ext = yamd_export_format_extension(format);\n    if (!ext) return 0;',
     '    ext = yamd_export_format_extension(format == YAMD_EXPORT_HTML ? YAMD_EXPORT_PDF : format);\n'
     '    if (!ext) return 0;',
     C17, 'the direct export extension is .pdf instead of .html'),
    ('ap_path_exists_stat', AP,
     '        return fs->stat_file(fs->user, path, &size, &mtime) == YAMD_FS_OK;',
     '        return fs->stat_file(fs->user, path, &size, &mtime) != YAMD_FS_OK;',
     C17, 'existing targets are treated as missing'),
    ('ap_public_effective', AP,
     '    app_export_effective(app, &app->settings.export_opts, &eff);\n'
     '    if (!app_export_validate(app, &eff)) return 0;',
     '    eff = app->settings.export_opts;\n'
     '    if (!app_export_validate(app, &eff)) return 0;',
     C18, 'the synchronous export ignores front matter overrides'),
    ('ap_public_work', AP,
     '    app_export_work(job);\n    ok = job->ok;',
     '    (void)0;\n    ok = job->ok;',
     C15, 'the synchronous export never renders or writes'),
    ('ap_picker_exportdir', AP,
     '    if (app->settings.export_dir[0]) {\n'
     '        snprintf(dir, sizeof dir, "%s", app->settings.export_dir);\n'
     '        d = dir;\n'
     '    } else if (app->doc.path && app->doc.path[0]) {',
     '    if (0) {\n'
     '        snprintf(dir, sizeof dir, "%s", app->settings.export_dir);\n'
     '        d = dir;\n'
     '    } else if (app->doc.path && app->doc.path[0]) {',
     C17, 'the save picker ignores the export folder'),
    ('ap_picker_untitled', AP,
     '    if (!d) d = ".";\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled.md";',
     '    if (!d) d = ".";\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "untitled.md";',
     C17, 'the picker suggests a lower-case untitled name'),
    ('ap_picker_open', AP,
     '    app->shell.export_picker_open = true;\n    return 1;\n}\n\n/* Save As',
     '    app->shell.export_picker_open = false;\n    return 1;\n}\n\n/* Save As',
     C15, 'the picker opener does not open the picker'),

    # ---- app.c: Preferences Export page ----
    ('ap_pref_invalid_folder', AP,
     '            if (*p == \'\\r\' || *p == \'\\n\') {\n'
     '                snprintf(app->message, sizeof app->message, "Invalid export folder");\n'
     '                return 0;\n'
     '            }',
     '            if (0) {\n'
     '                snprintf(app->message, sizeof app->message, "Invalid export folder");\n'
     '                return 0;\n'
     '            }',
     C17, 'a newline in the export folder is accepted'),
    ('ap_pref_save_dir_raw', AP,
     '    snprintf(next.export_dir, sizeof next.export_dir, "%s", export_dir);',
     '    snprintf(next.export_dir, sizeof next.export_dir, "%s", sh->preferences_export_dir);',
     C17, 'the export folder is saved untrimmed'),
    ('ap_pref_prefill', AP,
     '        snprintf(app->shell.preferences_export_dir, sizeof app->shell.preferences_export_dir,\n'
     '                 "%s", app->settings.export_dir);',
     '        app->shell.preferences_export_dir[0] = \'\\0\';',
     C17, 'the Preferences Export page does not prefill the export folder'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
