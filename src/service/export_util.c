#include "service/export_util.h"

#include "core/md.h"

#include <string.h>

void yamd_export_xml_escape(yamd_md_buf *out, const char *s, size_t len, int attr) {
    size_t i;
    if (!s) return;
    for (i = 0; i < len; i++) {
        const char *rep = NULL;
        switch (s[i]) {
        case '&': rep = "&amp;"; break;
        case '<': rep = "&lt;"; break;
        case '>': rep = "&gt;"; break;
        case '"': if (attr) rep = "&quot;"; break;
        case '\'': if (attr) rep = "&#39;"; break;
        default: break;
        }
        if (rep) {
            (void)yamd_md_buf_puts(out, rep);
        } else {
            (void)yamd_md_buf_append(out, s + i, 1);
        }
    }
}

static int util_ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        unsigned char a = (unsigned char)*s++;
        unsigned char b = (unsigned char)*prefix++;
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

int yamd_export_url_safe(const char *url) {
    const char *p = url;
    if (!url || !url[0]) return 0;
    while (*p && (unsigned char)*p <= ' ') p++;
    if (!*p) return 0;
    if (util_ci_prefix(p, "javascript:") || util_ci_prefix(p, "vbscript:") ||
        util_ci_prefix(p, "data:"))
        return 0;
    return 1;
}

void yamd_export_plain_text(const yamd_md_node *node, yamd_md_buf *out) {
    const yamd_md_node *child;
    if (!node) return;
    switch (node->type) {
    case YAMD_MD_TEXT:
    case YAMD_MD_CODE:
    case YAMD_MD_HTML_INLINE:
    case YAMD_MD_MATH_INLINE:
        if (node->literal && node->literal_len)
            (void)yamd_md_buf_append(out, node->literal, node->literal_len);
        return;
    case YAMD_MD_SOFTBREAK:
        (void)yamd_md_buf_append(out, " ", 1);
        return;
    case YAMD_MD_LINEBREAK:
        (void)yamd_md_buf_append(out, "\n", 1);
        return;
    default:
        break;
    }
    for (child = node->first_child; child; child = child->next)
        yamd_export_plain_text(child, out);
}
