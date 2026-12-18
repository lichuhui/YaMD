"""Mutations for the multi-format Export dialog (TC-IO-016, TC-IO-015,
TC-PREF-001): the format table and option defaults, the theme cascade reader,
the export settings in config.jsonc, the dialog controls and the app's
export flow with last-settings memory."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import runner

IO = "src/service/io.c"
TH = "src/service/theme.c"
ST = "src/service/settings.c"
SH = "src/shell/shell.c"
AP = "src/shell/app.c"
FILES = [IO, TH, ST, SH, AP]
C15 = "TC-IO-015"
C16 = "TC-IO-016"
CP = "TC-PREF-001"

MUTATIONS = [
    # ---- format table and option defaults (io.c) ----
    ('io_default_theme_off', IO,
     '    options->format = YAMD_EXPORT_HTML;\n    options->include_theme = 1;',
     '    options->format = YAMD_EXPORT_HTML;\n    options->include_theme = 0;',
     C16, 'default options omit the theme CSS (FR-IO-008 wants it on)'),
    ('io_default_format_pdf', IO,
     '    options->format = YAMD_EXPORT_HTML;\n    options->include_theme = 1;',
     '    options->format = YAMD_EXPORT_PDF;\n    options->include_theme = 1;',
     C16, 'default format is not HTML'),
    ('io_default_outline_on', IO,
     '    options->outline = 0;\n    options->embed_images = 0;',
     '    options->outline = 1;\n    options->embed_images = 0;',
     C16, 'default options turn the outline on'),
    ('io_default_embed_on', IO,
     '    options->embed_images = 0;\n    options->strict = 0;',
     '    options->embed_images = 1;\n    options->strict = 0;',
     C16, 'default options embed local images'),
    ('io_default_strict_on', IO,
     '    options->strict = 0;\n}',
     '    options->strict = 1;\n}',
     C16, 'default options enable strict GFM'),
    ('io_valid_excludes_last', IO,
     '    return format >= 0 && format < YAMD_EXPORT_FORMAT_COUNT;',
     '    return format >= 0 && format < YAMD_EXPORT_FORMAT_COUNT - 1;',
     C16, 'the last format (MediaWiki) is treated as invalid'),
    ('io_name_html', IO,
     '    {"html", "HTML", "html", 1},',
     '    {"htm", "HTML", "html", 1},',
     C16, 'the stored HTML format name is wrong'),
    ('io_label_pdf', IO,
     '    {"pdf", "PDF", "pdf", 0},',
     '    {"pdf", "Pdf", "pdf", 0},',
     C16, 'the PDF format label is wrong'),
    ('io_ext_html', IO,
     '    {"html", "HTML", "html", 1},',
     '    {"html", "HTML", "htm", 1},',
     C15, 'the HTML default extension is .htm instead of .html'),
    ('io_from_name_last', IO,
     '    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT; i++)\n'
     '        if (strcmp(name, k_io_formats[i].name) == 0) return i;',
     '    for (i = 0; i < YAMD_EXPORT_FORMAT_COUNT - 1; i++)\n'
     '        if (strcmp(name, k_io_formats[i].name) == 0) return i;',
     C16, 'the last format name is not recognized'),
    ('io_from_name_null', IO,
     '    if (!name) return -1;',
     '    if (!name) return 0;',
     C16, 'a NULL format name maps to HTML instead of failing'),
    ('io_available_inverted', IO,
     '    return io_format_valid(format) ? k_io_formats[format].available : 0;',
     '    return io_format_valid(format) ? !k_io_formats[format].available : 0;',
     C16, 'availability is inverted (PDF available, HTML not)'),
    ('io_available_guard', IO,
     '    return io_format_valid(format) ? k_io_formats[format].available : 0;',
     '    return format > 0 && format < YAMD_EXPORT_FORMAT_COUNT\n'
     '               ? k_io_formats[format].available\n               : 0;',
     C16, 'HTML is reported as unavailable'),
    ('io_name_guard', IO,
     '    return io_format_valid(format) ? k_io_formats[format].name : NULL;',
     '    return format > 0 && format < YAMD_EXPORT_FORMAT_COUNT\n'
     '               ? k_io_formats[format].name\n               : NULL;',
     C16, 'the HTML format has no stored name'),

    # ---- theme cascade reader (theme.c) ----
    ('th_cascade_order', TH,
     '        if (i == 1)\n'
     '            snprintf(path, sizeof path, "%s/base.user.css", themes_dir);\n'
     '        else if (i == 0)\n'
     '            snprintf(path, sizeof path, "%s/%s.css", themes_dir, theme_name);\n'
     '        else\n'
     '            snprintf(path, sizeof path, "%s/%s.user.css", themes_dir, theme_name);',
     '        if (i == 2)\n'
     '            snprintf(path, sizeof path, "%s/base.user.css", themes_dir);\n'
     '        else if (i == 0)\n'
     '            snprintf(path, sizeof path, "%s/%s.css", themes_dir, theme_name);\n'
     '        else\n'
     '            snprintf(path, sizeof path, "%s/%s.user.css", themes_dir, theme_name);',
     C16, 'the cascade order puts base.user.css after the theme user file'),
    ('th_cascade_theme_name_ignored', TH,
     '            snprintf(path, sizeof path, "%s/%s.css", themes_dir, theme_name);',
     '            snprintf(path, sizeof path, "%s/github.css", themes_dir);',
     C16, 'the dark theme reads github.css instead of its own file'),
    ('th_cascade_user_suffix', TH,
     '            snprintf(path, sizeof path, "%s/%s.user.css", themes_dir, theme_name);',
     '            snprintf(path, sizeof path, "%s/%s.css", themes_dir, theme_name);',
     C16, 'the theme user override file is never read'),
    ('th_cascade_unsafe_name', TH,
     '    if (!out || !out_len || !themes_dir || !themes_dir[0]) return 0;\n'
     '    if (!css_safe_theme_name(theme_name)) return 0;',
     '    if (!out || !out_len || !themes_dir || !themes_dir[0]) return 0;\n'
     '    if (!theme_name) return 0;',
     C16, 'an unsafe theme name is accepted and reads base.user.css'),
    ('th_cascade_found_never', TH,
     '        if (css_read_file(path, &buf, &len) != 0) continue;\n        found = 1;',
     '        if (css_read_file(path, &buf, &len) != 0) continue;\n        found = 0;',
     C16, 'the cascade reader reports failure after reading files'),
    ('th_cascade_separator', TH,
     "        if (acc_len > 0) acc[acc_len++] = '\\n';\n",
     '        if (acc_len > 0) acc_len += 0;\n',
     C16, 'cascade files are concatenated without a newline separator'),
    ('th_cascade_copy_len', TH,
     '        if (len > 0) memcpy(acc + acc_len, buf, len);\n        acc_len += len;',
     '        if (len == 0) memcpy(acc + acc_len, buf, len);\n        acc_len += len;',
     C16, 'the file contents are not copied into the cascade text'),
    ('th_cascade_len', TH,
     '        acc_len += len;\n        acc[acc_len] = \'\\0\';',
     '        acc_len += 0;\n        acc[acc_len] = \'\\0\';',
     C16, 'the reported cascade length is wrong'),

    # ---- settings (settings.c) ----
    ('st_default_export_opts', ST,
     '    yamd_export_options_defaults(&settings->export_opts);',
     '    settings->export_opts.format = YAMD_EXPORT_HTML;',
     CP, 'the default export options lose include_theme'),
    ('st_load_format_ignored', ST,
     '            if (format >= 0) parsed.export_opts.format = format;',
     '            if (format < 0) parsed.export_opts.format = format;',
     CP, 'a configured export format is ignored'),
    ('st_load_format_invalid', ST,
     '            if (format >= 0) parsed.export_opts.format = format;',
     '            if (format >= -1) parsed.export_opts.format = format;',
     CP, 'an unknown export format overrides the default'),
    ('st_load_include_theme', ST,
     '            parsed.export_opts.include_theme = value;',
     '            parsed.export_opts.include_theme = 1;',
     CP, 'export_include_theme false is not honored'),
    ('st_load_outline', ST,
     '            parsed.export_opts.outline = value;',
     '            parsed.export_opts.outline = !value;',
     CP, 'export_outline is read inverted'),
    ('st_load_embed_images', ST,
     '            parsed.export_opts.embed_images = value;',
     '            parsed.export_opts.embed_images = 0;',
     CP, 'export_embed_images true is not honored'),
    ('st_load_strict', ST,
     '            parsed.export_opts.strict = value;',
     '            parsed.export_opts.strict = 0;',
     CP, 'export_strict true is not honored'),
    ('st_load_head_len', ST,
     '            if (strlen(raw) == raw_len && raw_len < sizeof parsed.export_opts.head_extra)\n'
     '                snprintf(parsed.export_opts.head_extra,',
     '            if (strlen(raw) == raw_len)\n'
     '                snprintf(parsed.export_opts.head_extra,',
     CP, 'an over-long head fragment is truncated instead of ignored'),
    ('st_load_body_field', ST,
     '                snprintf(parsed.export_opts.body_extra,\n'
     '                         sizeof parsed.export_opts.body_extra, "%s", raw);',
     '                snprintf(parsed.export_opts.head_extra,\n'
     '                         sizeof parsed.export_opts.head_extra, "%s", raw);',
     CP, 'export_body_extra overwrites head_extra instead of body_extra'),
    ('st_save_format', ST,
     '        ok = fprintf(f, "  \\"export_format\\": \\"%s\\",\\n", yamd_export_format_name(format)) > 0;',
     '        ok = fprintf(f, "  \\"export_format\\": \\"%s\\",\\n", yamd_export_format_name(YAMD_EXPORT_PDF)) > 0;',
     CP, 'the saved export format is not the current one'),
    ('st_save_include_theme', ST,
     '        ok = fputs(settings->export_opts.include_theme\n'
     '                       ? "  \\"export_include_theme\\": true,\\n"\n'
     '                       : "  \\"export_include_theme\\": false,\\n",',
     '        ok = fputs(!settings->export_opts.include_theme\n'
     '                       ? "  \\"export_include_theme\\": true,\\n"\n'
     '                       : "  \\"export_include_theme\\": false,\\n",',
     CP, 'the saved include_theme flag is inverted'),
    ('st_save_outline', ST,
     '        ok = fputs(settings->export_opts.outline ? "  \\"export_outline\\": true,\\n"\n'
     '                                                 : "  \\"export_outline\\": false,\\n",',
     '        ok = fputs(!settings->export_opts.outline ? "  \\"export_outline\\": true,\\n"\n'
     '                                                  : "  \\"export_outline\\": false,\\n",',
     CP, 'the saved outline flag is inverted'),
    ('st_save_embed_images', ST,
     '        ok = fputs(settings->export_opts.embed_images\n'
     '                       ? "  \\"export_embed_images\\": true,\\n"\n'
     '                       : "  \\"export_embed_images\\": false,\\n",',
     '        ok = fputs(!settings->export_opts.embed_images\n'
     '                       ? "  \\"export_embed_images\\": true,\\n"\n'
     '                       : "  \\"export_embed_images\\": false,\\n",',
     CP, 'the saved embed_images flag is inverted'),
    ('st_save_strict', ST,
     '        ok = fputs(settings->export_opts.strict ? "  \\"export_strict\\": true,\\n"\n'
     '                                                : "  \\"export_strict\\": false,\\n",',
     '        ok = fputs(!settings->export_opts.strict ? "  \\"export_strict\\": true,\\n"\n'
     '                                                 : "  \\"export_strict\\": false,\\n",',
     CP, 'the saved strict flag is inverted'),
    ('st_save_head_extra', ST,
     '    if (ok) ok = settings_put_escaped(f, settings->export_opts.head_extra);',
     '    if (ok) ok = settings_put_escaped(f, settings->export_opts.body_extra);',
     CP, 'the saved head fragment holds the body fragment'),
    ('st_save_body_extra', ST,
     '    if (ok) ok = settings_put_escaped(f, settings->export_opts.body_extra);',
     '    if (ok) ok = settings_put_escaped(f, "");',
     CP, 'the saved body fragment is lost'),

    # ---- export dialog (shell.c) ----
    ('sh_dialog_title', SH,
     '    if (!cui_dialog_begin(ctx, "Export", &shell->export_dialog_open, &opts)) return;',
     '    if (!cui_dialog_begin(ctx, "Export HTML", &shell->export_dialog_open, &opts)) return;',
     C15, 'the dialog title is wrong'),
    ('sh_dialog_scope', SH,
     '    cui_push_id(ctx, "export");',
     '    cui_push_id(ctx, "export-dialog");',
     C15, 'the dialog id scope is wrong'),
    ('sh_dialog_not_built', SH,
     '        build_upload_result_dialog(shell, ui);\n        build_export_dialog(shell, ui);',
     '        build_upload_result_dialog(shell, ui);\n        (void)0;',
     C15, 'the Export dialog is never built'),
    ('sh_dialog_format_click', SH,
     '        if (cui_button_ex(ctx, yamd_export_format_label(i), &cb))\n'
     '            shell->export_work.format = i;',
     '        if (cui_button_ex(ctx, yamd_export_format_label(i), &cb))\n'
     '            shell->export_work.format = 0;',
     C16, 'clicking a format never changes the selection'),
    ('sh_dialog_format_reset', SH,
     '    format = shell->export_work.format;\n'
     '    if (format < 0 || format >= YAMD_EXPORT_FORMAT_COUNT) format = YAMD_EXPORT_HTML;\n'
     '    available = yamd_export_format_available(format);\n'
     '    cui_box_end(ctx);',
     '    format = shell->export_work.format;\n'
     '    if (format >= 0 || format < YAMD_EXPORT_FORMAT_COUNT) format = YAMD_EXPORT_HTML;\n'
     '    available = yamd_export_format_available(format);\n'
     '    cui_box_end(ctx);',
     C16, 'the options pane and Export button stay on HTML after selecting another format'),
    ('sh_dialog_options_gate', SH,
     '    if (format == YAMD_EXPORT_HTML) {',
     '    if (format != YAMD_EXPORT_HTML) {',
     C16, 'the HTML options are shown for unavailable formats instead of HTML'),
    ('sh_dialog_include_theme', SH,
     '        if (cui_switch_ex(ctx, "Include theme styles", &b, NULL))\n'
     '            shell->export_work.include_theme = b ? 1 : 0;',
     '        if (cui_switch_ex(ctx, "Include theme styles", &b, NULL))\n'
     '            shell->export_work.include_theme = b ? 0 : 1;',
     C16, 'the Include theme styles switch writes the opposite value'),
    ('sh_dialog_outline', SH,
     '        if (cui_switch_ex(ctx, "Outline sidebar", &b, NULL))\n'
     '            shell->export_work.outline = b ? 1 : 0;',
     '        if (cui_switch_ex(ctx, "Outline sidebar", &b, NULL))\n'
     '            shell->export_work.outline = b ? 0 : 1;',
     C16, 'the Outline sidebar switch writes the opposite value'),
    ('sh_dialog_embed_images', SH,
     '        if (cui_switch_ex(ctx, "Embed local images", &b, NULL))\n'
     '            shell->export_work.embed_images = b ? 1 : 0;',
     '        if (cui_switch_ex(ctx, "Embed local images", &b, NULL))\n'
     '            shell->export_work.outline = b ? 1 : 0;',
     C16, 'the Embed local images switch writes the outline field'),
    ('sh_dialog_strict', SH,
     '        if (cui_switch_ex(ctx, "Strict GFM", &b, NULL))\n'
     '            shell->export_work.strict = b ? 1 : 0;',
     '        if (cui_switch_ex(ctx, "Strict GFM", &b, NULL))\n'
     '            shell->export_work.strict = b ? 0 : 1;',
     C16, 'the Strict GFM switch writes the opposite value'),
    ('sh_dialog_head_input', SH,
     '        (void)cui_input_ex(ctx, "export-head-extra", shell->export_work.head_extra,\n'
     '                           sizeof shell->export_work.head_extra, &io);',
     '        (void)cui_input_ex(ctx, "export-head-extra", shell->export_work.body_extra,\n'
     '                           sizeof shell->export_work.body_extra, &io);',
     C16, 'typing into Extra <head> content edits the body fragment'),
    ('sh_dialog_body_input', SH,
     '        (void)cui_input_ex(ctx, "export-body-extra", shell->export_work.body_extra,\n'
     '                           sizeof shell->export_work.body_extra, &io);',
     '        (void)cui_input_ex(ctx, "export-body-extra", shell->export_work.head_extra,\n'
     '                           sizeof shell->export_work.head_extra, &io);',
     C16, 'typing into Extra <body> content edits the head fragment'),
    ('sh_dialog_export_enabled', SH,
     '    cb.disabled = !available;',
     '    cb.disabled = 0;',
     C16, 'the Export button stays enabled for unavailable formats'),
    ('sh_dialog_export_mode', SH,
     '    if (cui_button_ex(ctx, "Export", &cb)) {\n'
     '        shell->export_request_pending = 1;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     '    if (cui_button_ex(ctx, "Export", &cb)) {\n'
     '        shell->export_request_pending = 2;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     C16, 'Export behaves like Export with last settings'),
    ('sh_dialog_last_mode', SH,
     '    if (cui_button_ex(ctx, "Export with last settings", &cb)) {\n'
     '        shell->export_request_pending = 2;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     '    if (cui_button_ex(ctx, "Export with last settings", &cb)) {\n'
     '        shell->export_request_pending = 1;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     C16, 'Export with last settings uses the dialog edits instead of the saved settings'),
    ('sh_dialog_export_not_closed', SH,
     '    if (cui_button_ex(ctx, "Export", &cb)) {\n'
     '        shell->export_request_pending = 1;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     '    if (cui_button_ex(ctx, "Export", &cb)) {\n'
     '        shell->export_request_pending = 1;\n'
     '        shell->export_dialog_open = true;\n'
     '    }',
     C15, 'Export leaves the dialog open'),
    ('sh_dialog_last_not_closed', SH,
     '    if (cui_button_ex(ctx, "Export with last settings", &cb)) {\n'
     '        shell->export_request_pending = 2;\n'
     '        shell->export_dialog_open = false;\n'
     '    }',
     '    if (cui_button_ex(ctx, "Export with last settings", &cb)) {\n'
     '        shell->export_request_pending = 2;\n'
     '        shell->export_dialog_open = true;\n'
     '    }',
     C16, 'Export with last settings leaves the dialog open'),
    ('sh_dialog_close', SH,
     '    if (cui_button_ex(ctx, "Close", &cb)) shell->export_dialog_open = false;',
     '    if (cui_button_ex(ctx, "Close", &cb)) shell->export_dialog_open = true;',
     C16, 'the Close button does not close the dialog'),

    # ---- app command and pending requests (app.c) ----
    ('app_export_dialog_guard', AP,
     '            app->shell.export_dialog_open || app->shell.export_picker_open)\n'
     '            return 0;\n        app->shell.export_work = app->settings.export_opts;',
     '            app->shell.export_picker_open)\n'
     '            return 0;\n        app->shell.export_work = app->settings.export_opts;',
     C15, 'Export can be opened a second time while its dialog is open'),
    ('app_export_copies_settings', AP,
     '        app->shell.export_work = app->settings.export_opts;',
     '        yamd_export_options_defaults(&app->shell.export_work);',
     C16, 'the dialog does not start from the saved last export'),
    ('app_export_sanitize_format', AP,
     '        if (app->shell.export_work.format < 0 ||\n'
     '            app->shell.export_work.format >= YAMD_EXPORT_FORMAT_COUNT)\n'
     '            app->shell.export_work.format = YAMD_EXPORT_HTML;',
     '        if (app->shell.export_work.format < 0 &&\n'
     '            app->shell.export_work.format >= YAMD_EXPORT_FORMAT_COUNT)\n'
     '            app->shell.export_work.format = YAMD_EXPORT_HTML;',
     C16, 'an invalid saved format is not replaced by HTML'),
    ('app_export_opens_dialog', AP,
     '        app->shell.export_dialog_open = true;\n        return 1;',
     '        app->shell.export_dialog_open = false;\n        return 1;',
     C15, 'the Export command never opens the dialog'),
    ('app_export_request_cleared', AP,
     '        int mode = app->shell.export_request_pending;\n'
     '        app->shell.export_request_pending = 0;',
     '        int mode = app->shell.export_request_pending;\n'
     '        app->shell.export_request_pending = 1;',
     C15, 'the export request is never cleared'),
    ('app_export_request_mode2', AP,
     '        if (mode == 2) app->shell.export_work = app->settings.export_opts;',
     '        if (mode == 1) app->shell.export_work = app->settings.export_opts;',
     C16, 'Export uses the saved settings while Export with last settings uses the edits'),
    ('app_export_request_mode_any', AP,
     '        if (mode == 2) app->shell.export_work = app->settings.export_opts;',
     '        if (mode >= 1) app->shell.export_work = app->settings.export_opts;',
     C16, 'Export throws away the dialog edits before opening the picker'),
    ('app_export_request_picker', AP,
     '        (void)app_open_export_picker(app);\n    }\n'
     '    if (app->shell.export_pending) {',
     '        (void)0;\n    }\n'
     '    if (app->shell.export_pending) {',
     C15, 'the export request never opens the save picker'),
    ('app_export_pending_settings_opts', AP,
     '        if (path[0])\n'
     '            (void)app_export_html_with(app, path, &app->shell.export_work, 1);',
     '        if (path[0])\n'
     '            (void)app_export_html_with(app, path, &app->settings.export_opts, 1);',
     C16, 'the picker exports the old settings instead of the dialog edits'),
    ('app_export_pending_remember', AP,
     '        if (path[0])\n'
     '            (void)app_export_html_with(app, path, &app->shell.export_work, 1);',
     '        if (path[0])\n'
     '            (void)app_export_html_with(app, path, &app->shell.export_work, 0);',
     C16, 'a successful dialog export is not remembered as the last settings'),

    # ---- the export action (app.c) ----
    ('app_export_doc_format_guard', AP,
     '    if (o->format != YAMD_EXPORT_HTML) {\n'
     '        const char *label = yamd_export_format_label(o->format);',
     '    if (0) {\n'
     '        const char *label = yamd_export_format_label(o->format);',
     C16, 'unavailable formats are exported as HTML instead of refused'),
    ('app_export_doc_label', AP,
     '        snprintf(err, err_cap, "%s export is not available yet", label ? label : "This");',
     '        snprintf(err, err_cap, "%s export is not available yet", label ? "This" : "This");',
     C16, 'the unavailable-format error omits the format name'),
    ('app_export_doc_outline', AP,
     '    opts.outline = o->outline ? 1 : 0;',
     '    opts.outline = 0;',
     C16, 'the outline option never reaches the HTML export'),
    ('app_export_doc_embed', AP,
     '    opts.embed_images = o->embed_images ? 1 : 0;',
     '    opts.embed_images = 0;',
     C16, 'the embed-images option never reaches the HTML export'),
    ('app_export_doc_strict', AP,
     '    opts.strict = o->strict ? 1 : 0;',
     '    opts.strict = 0;',
     C16, 'the strict option never reaches the HTML export'),
    ('app_export_doc_head', AP,
     '    opts.head_extra = o->head_extra[0] ? o->head_extra : NULL;',
     '    opts.head_extra = NULL;',
     C16, 'the extra head fragment never reaches the HTML export'),
    ('app_export_doc_body', AP,
     '    opts.body_extra = o->body_extra[0] ? o->body_extra : NULL;',
     '    opts.body_extra = NULL;',
     C16, 'the extra body fragment never reaches the HTML export'),
    ('app_export_doc_base_dir', AP,
     '        opts.base_dir = base_dir;',
     '        opts.base_dir = NULL;',
     C16, 'embedded local images are resolved against the working directory'),
    ('app_export_doc_theme_gate', AP,
     '    if (o->include_theme && app->settings_path[0] &&',
     '    if (app->settings_path[0] &&',
     C16, 'theme CSS is embedded even when Include theme styles is off'),
    ('app_export_doc_theme_name', AP,
     '        const char *name = app->shell.dark ? app->settings.dark_theme : app->settings.light_theme;',
     '        const char *name = app->settings.light_theme;',
     C16, 'dark mode still exports the light theme CSS'),
    ('app_export_doc_theme_css', AP,
     '        if (yamd_theme_read_cascade(themes_dir, name, &css, &css_len)) opts.css = css;',
     '        if (yamd_theme_read_cascade(themes_dir, name, &css, &css_len)) opts.css = NULL;',
     C16, 'the theme CSS read from the cascade is not given to the export'),
    ('app_export_title_base', AP,
     '    yamd_html_export_options_init(&opts);\n'
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled";',
     '    yamd_html_export_options_init(&opts);\n'
     '    base = "Document";',
     C15, 'the exported HTML title ignores the document name'),
    ('app_export_no_name_msg', AP,
     '        if (app) snprintf(app->message, sizeof app->message, "no file name given");\n'
     '        return 0;\n'
     '    }\n'
     '    if (!app_export_document(app, path, o, err, sizeof err)) {',
     '        if (app) snprintf(app->message, sizeof app->message, "missing export path");\n'
     '        return 0;\n'
     '    }\n'
     '    if (!app_export_document(app, path, o, err, sizeof err)) {',
     C15, 'the missing-path error message is wrong'),
    ('app_export_remember', AP,
     '    if (remember) {\n        app->settings.export_opts = *o;',
     '    if (remember) {\n        app->settings.export_opts.format = o->format;',
     C16, 'the remembered export loses its options'),
    ('app_export_save_settings', AP,
     '        if (app->settings_path[0] && !yamd_settings_save(&app->settings, app->settings_path))\n'
     '            yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);',
     '        if (0)\n'
     '            yamd_log_write(YAMD_LOG_WARN, "cannot write %s", app->settings_path);',
     C16, 'the last export is never written to config.jsonc'),
    ('app_export_success_msg', AP,
     '    snprintf(app->message, sizeof app->message, "Exported %s", yamd_file_base_name(path));',
     '    snprintf(app->message, sizeof app->message, "Exported");',
     C15, 'the success message omits the exported file name'),
    ('app_export_error_msg', AP,
     '    if (!app_export_document(app, path, o, err, sizeof err)) {\n'
     '        snprintf(app->message, sizeof app->message, "%s", err);',
     '    if (!app_export_document(app, path, o, err, sizeof err)) {\n'
     '        app->message[0] = \'\\0\';',
     C15, 'a failed export reports no error message'),

    # ---- the picker opener (app.c) ----
    ('app_picker_unavailable_guard', AP,
     '    if (!yamd_export_format_available(format)) {\n'
     '        const char *label = yamd_export_format_label(format);',
     '    if (0) {\n'
     '        const char *label = yamd_export_format_label(format);',
     C16, 'the picker opens for an unavailable format'),
    ('app_picker_label', AP,
     '        snprintf(app->message, sizeof app->message, "%s export is not available yet",\n'
     '                 label ? label : "This");',
     '        snprintf(app->message, sizeof app->message, "%s export is not available yet",\n'
     '                 label ? "This" : "This");',
     C16, 'the unavailable-format picker error omits the format name'),
    ('app_picker_ext', AP,
     '    strncat(name, ext, sizeof name - strlen(name) - 1);',
     '    strncat(name, "htm", sizeof name - strlen(name) - 1);',
     C15, 'the suggested export name uses .htm instead of .html'),
    ('app_picker_untitled', AP,
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "Untitled.md";\n'
     '    snprintf(name, sizeof name, "%s", base);\n'
     '    dot = strrchr(name, \'.\');\n'
     '    if (dot && dot != name) *dot = \'\\0\';\n'
     '    ext = yamd_export_format_extension(format);',
     '    base = app->doc.path ? yamd_file_base_name(app->doc.path) : "untitled.md";\n'
     '    snprintf(name, sizeof name, "%s", base);\n'
     '    dot = strrchr(name, \'.\');\n'
     '    if (dot && dot != name) *dot = \'\\0\';\n'
     '    ext = yamd_export_format_extension(format);',
     C15, 'an untitled document suggests a lower-case file name'),
    ('app_picker_strip', AP,
     '    dot = strrchr(name, \'.\');\n'
     '    if (dot && dot != name) *dot = \'\\0\';\n'
     '    ext = yamd_export_format_extension(format);',
     '    dot = strrchr(name, \'.\');\n'
     '    if (dot && dot == name) *dot = \'\\0\';\n'
     '    ext = yamd_export_format_extension(format);',
     C15, 'the markdown extension is not stripped from the suggested name'),
    ('app_picker_start', AP,
     '    snprintf(app->shell.export_picker_start, sizeof app->shell.export_picker_start, "%s", d);',
     '    snprintf(app->shell.export_picker_start, sizeof app->shell.export_picker_start, "%s", ".");',
     C15, 'the export picker does not start in the document directory'),
    ('app_picker_open', AP,
     '    app->shell.export_picker_open = true;\n    return 1;\n}\n\n/* Save As',
     '    app->shell.export_picker_open = false;\n    return 1;\n}\n\n/* Save As',
     C15, 'the picker opener does not open the picker'),
]

if __name__ == "__main__":
    raise SystemExit(runner.run_suite(MUTATIONS, FILES))
