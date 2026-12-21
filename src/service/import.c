#include "service/import.h"
#include "service/i18n.h"

#include "service/file.h"
#include "service/import_docx.h"
#include "service/import_epub.h"
#include "service/import_html.h"
#include "service/import_latex.h"
#include "service/import_dokuwiki.h"
#include "service/import_mediawiki.h"
#include "service/import_opml.h"
#include "service/import_org.h"
#include "service/import_rst.h"
#include "service/import_textile.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void imp_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static int imp_ext_is(const char *ext, const char *want) {
    size_t i;
    for (i = 0; ext[i] && want[i]; i++) {
        unsigned char a = (unsigned char)ext[i], b = (unsigned char)want[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32);
        if (a != b) return 0;
    }
    return ext[i] == '\0' && want[i] == '\0';
}

yamd_import_format yamd_import_format_for_path(const char *path) {
    const char *base, *dot;
    if (!path || !path[0]) return YAMD_IMPORT_NONE;
    base = path;
    {
        const char *p;
        for (p = path; *p; p++)
            if (*p == '/' || *p == '\\') base = p + 1;
    }
    dot = strrchr(base, '.');
    if (!dot || dot == base) return YAMD_IMPORT_NONE;
    if (imp_ext_is(dot, ".html") || imp_ext_is(dot, ".htm") || imp_ext_is(dot, ".xhtml"))
        return YAMD_IMPORT_HTML;
    if (imp_ext_is(dot, ".docx")) return YAMD_IMPORT_DOCX;
    if (imp_ext_is(dot, ".tex") || imp_ext_is(dot, ".latex")) return YAMD_IMPORT_LATEX;
    if (imp_ext_is(dot, ".opml")) return YAMD_IMPORT_OPML;
    if (imp_ext_is(dot, ".epub")) return YAMD_IMPORT_EPUB;
    if (imp_ext_is(dot, ".rst") || imp_ext_is(dot, ".rest")) return YAMD_IMPORT_RST;
    if (imp_ext_is(dot, ".org")) return YAMD_IMPORT_ORG;
    if (imp_ext_is(dot, ".mediawiki") || imp_ext_is(dot, ".wiki"))
        return YAMD_IMPORT_MEDIAWIKI;
    if (imp_ext_is(dot, ".dokuwiki") || imp_ext_is(dot, ".doku")) return YAMD_IMPORT_DOKUWIKI;
    if (imp_ext_is(dot, ".textile")) return YAMD_IMPORT_TEXTILE;
    return YAMD_IMPORT_NONE;
}

const char *yamd_import_format_name(yamd_import_format format) {
    switch (format) {
    case YAMD_IMPORT_HTML: return "html";
    case YAMD_IMPORT_DOCX: return "docx";
    case YAMD_IMPORT_LATEX: return "latex";
    case YAMD_IMPORT_OPML: return "opml";
    case YAMD_IMPORT_EPUB: return "epub";
    case YAMD_IMPORT_RST: return "rst";
    case YAMD_IMPORT_ORG: return "org";
    case YAMD_IMPORT_MEDIAWIKI: return "mediawiki";
    case YAMD_IMPORT_DOKUWIKI: return "dokuwiki";
    case YAMD_IMPORT_TEXTILE: return "textile";
    default: return NULL;
    }
}

const char *yamd_import_format_label(yamd_import_format format) {
    switch (format) {
    case YAMD_IMPORT_HTML: return "HTML";
    case YAMD_IMPORT_DOCX: return "Word (DOCX)";
    case YAMD_IMPORT_LATEX: return "LaTeX";
    case YAMD_IMPORT_OPML: return "OPML";
    case YAMD_IMPORT_EPUB: return "ePub";
    case YAMD_IMPORT_RST: return "reStructuredText";
    case YAMD_IMPORT_ORG: return "Org";
    case YAMD_IMPORT_MEDIAWIKI: return "MediaWiki";
    case YAMD_IMPORT_DOKUWIKI: return "DokuWiki";
    case YAMD_IMPORT_TEXTILE: return "Textile";
    default: return NULL;
    }
}

int yamd_import_markdown(const unsigned char *data, size_t len, yamd_import_format format,
                         char **out, size_t *out_len, char *err, size_t err_cap) {
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!data && len > 0)) {
        imp_error(err, err_cap, "invalid input");
        return 0;
    }
    switch (format) {
    case YAMD_IMPORT_HTML:
        return yamd_import_html_to_markdown((const char *)data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_DOCX:
        return yamd_import_docx_to_markdown(data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_LATEX:
        return yamd_import_latex_to_markdown((const char *)data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_OPML:
        return yamd_import_opml_to_markdown((const char *)data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_EPUB:
        return yamd_import_epub_to_markdown(data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_RST:
        return yamd_import_rst_to_markdown((const char *)data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_ORG:
        return yamd_import_org_to_markdown((const char *)data, len, out, out_len, err, err_cap);
    case YAMD_IMPORT_MEDIAWIKI:
        return yamd_import_mediawiki_to_markdown((const char *)data, len, out, out_len, err,
                                                 err_cap);
    case YAMD_IMPORT_DOKUWIKI:
        return yamd_import_dokuwiki_to_markdown((const char *)data, len, out, out_len, err,
                                                err_cap);
    case YAMD_IMPORT_TEXTILE:
        return yamd_import_textile_to_markdown((const char *)data, len, out, out_len, err,
                                               err_cap);
    default:
        imp_error(err, err_cap, "unsupported import format");
        return 0;
    }
}

int yamd_import_file(const char *path, char **out, size_t *out_len, char *err, size_t err_cap) {
    const yamd_fs *fs;
    yamd_import_format format;
    char *data = NULL;
    size_t len = 0;
    yamd_fs_result r;
    int ok;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        imp_error(err, err_cap, "invalid path");
        return 0;
    }
    format = yamd_import_format_for_path(path);
    if (format == YAMD_IMPORT_NONE) {
        imp_error(err, err_cap, "unsupported import format");
        return 0;
    }
    fs = yamd_fs_active();
    if (!fs || !fs->read_file) {
        imp_error(err, err_cap, "file system unavailable");
        return 0;
    }
    r = fs->read_file(fs->user, path, &data, &len);
    if (r != YAMD_FS_OK || !data) {
        imp_error(err, err_cap, "cannot read %s", path);
        return 0;
    }
    ok = yamd_import_markdown((const unsigned char *)data, len, format, out, out_len, err,
                              err_cap);
    free(data);
    return ok;
}
