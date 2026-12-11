/* Link reference definitions and label normalization (CommonMark 0.31.2,
 * "Link reference definitions"). Definitions are collected while the
 * paragraph that contains them is finalized; the paragraph keeps whatever
 * text follows them.
 */
#include "core/md_internal.h"

#include <string.h>

#include "md_casefold.inc"

static int md_is_label_space(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static size_t md_skip_spaces(const char *s, size_t i, size_t end) {
    while (i < end && (s[i] == ' ' || s[i] == '\t')) i++;
    return i;
}

static int md_at_line_end(const char *s, size_t i, size_t end) {
    return i >= end || s[i] == '\n';
}


static size_t md_put_utf8(unsigned int cp, char out[4]) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Decodes one entity starting at '&'. Returns bytes consumed and appends the
 * replacement to `out`; returns 0 when this is not a valid entity. */
size_t md_decode_entity(const char *s, size_t i, size_t end, yamd_md_buf *out) {
    size_t j = i + 1;
    if (j < end && s[j] == '#') {
        unsigned int value = 0;
        size_t digits = 0;
        int hex = 0;
        j++;
        if (j < end && (s[j] == 'x' || s[j] == 'X')) {
            hex = 1;
            j++;
        }
        while (j < end) {
            int c = (unsigned char)s[j];
            unsigned int digit;
            if (hex && c >= '0' && c <= '9') digit = (unsigned int)(c - '0');
            else if (hex && c >= 'a' && c <= 'f') digit = (unsigned int)(c - 'a' + 10);
            else if (hex && c >= 'A' && c <= 'F') digit = (unsigned int)(c - 'A' + 10);
            else if (!hex && c >= '0' && c <= '9') digit = (unsigned int)(c - '0');
            else break;
            if (value > 0x10FFFF) value = 0x110000;
            else value = value * (hex ? 16 : 10) + digit;
            digits++;
            j++;
        }
        if (digits == 0 || digits > (size_t)(hex ? 6 : 7) || j >= end || s[j] != ';') return 0;
        if (value == 0 || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF)) {
            value = 0xFFFD;
        }
        {
            char utf8[4];
            size_t n = md_put_utf8(value, utf8);
            if (!yamd_md_buf_append(out, utf8, n)) return 0;
        }
        return j + 1 - i;
    }
    while (j < end && j - i <= 33 && s[j] != ';' && s[j] != ' ' && s[j] != '\t' &&
           s[j] != '\n') {
        j++;
    }
    if (j < end && s[j] == ';' && j > i + 1) {
        size_t len = 0;
        const char *replacement = md_entity_lookup(s + i + 1, j - i - 1, &len);
        if (replacement) {
            if (!yamd_md_buf_append(out, replacement, len)) return 0;
            return j + 1 - i;
        }
    }
    return 0;
}

/* Processes backslash escapes and entities, returning an arena string. */
char *md_unescape_text(md_parser *p, const char *s, size_t len, size_t *out_len) {
    yamd_md_buf out;
    size_t i = 0;
    char *result;
    yamd_md_buf_init(&out);
    while (i < len) {
        if (s[i] == '\\' && i + 1 < len && md_is_ascii_punct((unsigned char)s[i + 1])) {
            if (!md_buf_putc(&out, s[i + 1])) goto fail;
            i += 2;
        } else if (s[i] == '&') {
            size_t used = md_decode_entity(s, i, len, &out);
            if (used) {
                i += used;
            } else if (!md_buf_putc(&out, s[i++])) {
                goto fail;
            }
        } else if (!md_buf_putc(&out, s[i++])) {
            goto fail;
        }
    }
    result = md_arena_strndup(&p->doc->arena, out.data ? out.data : "", out.len);
    *out_len = out.len;
    yamd_md_buf_free(&out);
    return result;
fail:
    yamd_md_buf_free(&out);
    p->doc->failed = 1;
    return NULL;
}

static int md_casefold_find(unsigned int cp, const char **folded, size_t *len) {
    size_t lo = 0, hi = (size_t)MD_CASEFOLD_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < k_md_casefold[mid].cp) hi = mid;
        else if (cp > k_md_casefold[mid].cp) lo = mid + 1;
        else {
            *folded = k_md_casefold[mid].folded;
            *len = strlen(k_md_casefold[mid].folded);
            return 1;
        }
    }
    return 0;
}

char *md_normalize_label(md_parser *p, const char *text, size_t len) {
    yamd_md_buf out;
    size_t i = 0;
    size_t start, end;
    char *result;
    while (i < len && md_is_label_space((unsigned char)text[i])) i++;
    start = i;
    i = len;
    while (i > start && md_is_label_space((unsigned char)text[i - 1])) i--;
    end = i;
    yamd_md_buf_init(&out);
    i = start;
    while (i < end) {
        unsigned char c = (unsigned char)text[i];
        if (md_is_label_space(c)) {
            while (i < end && md_is_label_space((unsigned char)text[i])) i++;
            if (!md_buf_putc(&out, ' ')) goto fail;
        } else {
            unsigned int cp = 0;
            size_t n = md_utf8_decode(text + i, end - i, &cp);
            if (n == 0) {
                if (!md_buf_putc(&out, (char)c)) goto fail;
                i++;
            } else if (cp < 0x80) {
                if (cp >= 'A' && cp <= 'Z') cp += 'a' - 'A';
                if (!md_buf_putc(&out, (char)cp)) goto fail;
                i += n;
            } else {
                const char *folded = NULL;
                size_t folded_len = 0;
                if (md_casefold_find(cp, &folded, &folded_len)) {
                    if (!yamd_md_buf_append(&out, folded, folded_len)) goto fail;
                } else if (!yamd_md_buf_append(&out, text + i, n)) {
                    goto fail;
                }
                i += n;
            }
        }
    }
    result = md_arena_strndup(&p->doc->arena, out.data ? out.data : "", out.len);
    yamd_md_buf_free(&out);
    return result;
fail:
    yamd_md_buf_free(&out);
    p->doc->failed = 1;
    return NULL;
}

const struct md_ref *md_lookup_ref(const yamd_md_document *doc, const char *label) {
    const struct md_ref *ref = doc->refs;
    while (ref) {
        if (strcmp(ref->label, label) == 0) return ref;
        ref = ref->next;
    }
    return NULL;
}

int md_scan_destination(const char *s, size_t *pos, size_t end, size_t *from, size_t *to) {
    size_t i = *pos;
    if (i < end && s[i] == '<') {
        size_t start = i + 1;
        i++;
        while (i < end) {
            if (s[i] == '\\' && i + 1 < end) {
                i += 2;
                continue;
            }
            if (s[i] == '\n' || s[i] == '<') return 0;
            if (s[i] == '>') {
                *from = start;
                *to = i;
                *pos = i + 1;
                return *to > *from ? 1 : 1;
            }
            i++;
        }
        return 0;
    }
    {
        size_t start = i;
        int depth = 0;
        while (i < end) {
            unsigned char c = (unsigned char)s[i];
            if (c == '\\' && i + 1 < end) {
                i += 2;
                continue;
            }
            if (c == '(') depth++;
            else if (c == ')') {
                if (depth == 0) break;
                depth--;
            } else if (c <= 0x20 || c == 0x7F) {
                break;
            }
            i++;
        }
        if (i == start || depth != 0) return 0;
        *from = start;
        *to = i;
        *pos = i;
        return 1;
    }
}

int md_scan_title(const char *s, size_t *pos, size_t end, size_t *from, size_t *to) {
    size_t i = *pos;
    char open, close;
    size_t start;
    if (i >= end) return 0;
    open = s[i];
    if (open == '"' || open == '\'') close = open;
    else if (open == '(') close = ')';
    else return 0;
    start = ++i;
    while (i < end) {
        if (s[i] == '\\' && i + 1 < end) {
            i += 2;
            continue;
        }
        if (s[i] == close) {
            *from = start;
            *to = i;
            *pos = i + 1;
            return 1;
        }
        if (s[i] == '\n' && i + 1 < end && s[i + 1] == '\n') return 0;
        i++;
    }
    return 0;
}

/* Parses one definition at `pos`. Returns the number of bytes consumed and
 * fills label/url/title (arena strings), or 0. */
static size_t md_parse_one_definition(md_parser *p, const char *s, size_t pos, size_t end,
                                      char **label, char **url, char **title) {
    size_t i = pos;
    size_t indent = 0;
    size_t label_start, label_end, label_len;
    size_t dest_from = 0, dest_to = 0;
    size_t after_dest, k;
    char *raw_label;

    while (i < end && s[i] == ' ' && indent < 4) {
        i++;
        indent++;
    }
    if (indent > 3 || i >= end || s[i] != '[') return 0;
    label_start = i + 1;
    i = label_start;
    while (i < end && s[i] != ']') {
        if (s[i] == '\\' && i + 1 < end) {
            i += 2;
            continue;
        }
        if (s[i] == '[') return 0;
        if (s[i] == '\n' && i + 1 < end && s[i + 1] == '\n') return 0;
        i++;
    }
    if (i >= end || s[i] != ']') return 0;
    label_end = i;
    label_len = label_end - label_start;
    if (label_len == 0 || label_len > 999) return 0;
    {
        size_t j = label_start;
        int nonspace = 0;
        while (j < label_end) {
            if (!md_is_label_space((unsigned char)s[j])) {
                nonspace = 1;
                break;
            }
            j++;
        }
        if (!nonspace) return 0;
    }
    i++;
    if (i >= end || s[i] != ':') return 0;
    i++;
    i = md_skip_spaces(s, i, end);
    if (i < end && s[i] == '\n') {
        i++;
        i = md_skip_spaces(s, i, end);
    }
    if (!md_scan_destination(s, &i, end, &dest_from, &dest_to)) return 0;
    after_dest = i;

    k = md_skip_spaces(s, i, end);
    {
        int had_newline = 0;
        size_t title_pos = k;
        size_t title_from = 0, title_to = 0;
        if (k < end && s[k] == '\n') {
            had_newline = 1;
            title_pos = md_skip_spaces(s, k + 1, end);
        }
        if ((k > after_dest || had_newline) && title_pos < end &&
            (s[title_pos] == '"' || s[title_pos] == '\'' || s[title_pos] == '(')) {
            size_t after_title = title_pos;
            if (md_scan_title(s, &after_title, end, &title_from, &title_to)) {
                size_t tail = md_skip_spaces(s, after_title, end);
                if (md_at_line_end(s, tail, end)) {
                    if (tail < end) tail++;
                    raw_label = md_arena_strndup(&p->doc->arena, s + label_start, label_len);
                    if (!raw_label) return 0;
                    *label = md_normalize_label(p, raw_label, label_len);
                    *url = md_unescape_text(p, s + dest_from, dest_to - dest_from, &label_len);
                    *title = md_unescape_text(p, s + title_from, title_to - title_from, &label_len);
                    return tail - pos;
                }
            }
            /* A malformed title invalidates the whole definition only when it
             * started on the destination's line; otherwise fall through to
             * the no-title form. */
            if (!had_newline) return 0;
        }
    }
    k = md_skip_spaces(s, after_dest, end);
    if (!md_at_line_end(s, k, end)) return 0;
    if (k < end) k++;
    raw_label = md_arena_strndup(&p->doc->arena, s + label_start, label_len);
    if (!raw_label) return 0;
    *label = md_normalize_label(p, raw_label, label_len);
    *url = md_unescape_text(p, s + dest_from, dest_to - dest_from, &label_len);
    *title = NULL;
    return k - pos;
}

size_t md_parse_reference_definitions_text(md_parser *p, const char *s, size_t len) {
    size_t pos = 0;
    size_t total = 0;
    if (!s || len == 0) return 0;
    for (;;) {
        char *label = NULL;
        char *url = NULL;
        char *title = NULL;
        size_t used = md_parse_one_definition(p, s, pos, len, &label, &url, &title);
        if (used == 0) break;
        if (p->doc->failed) return 0;
        if (md_lookup_ref(p->doc, label)) {
            pos += used;
            total += used;
            if (pos >= len) break;
            continue;
        }
        {
            struct md_ref *ref = (struct md_ref *)md_arena_alloc(&p->doc->arena, sizeof *ref);
            if (!ref) {
                p->doc->failed = 1;
                return 0;
            }
            ref->label = label;
            ref->url = url;
            ref->title = title;
            ref->next = p->doc->refs;
            p->doc->refs = ref;
        }
        pos += used;
        total += used;
        if (pos >= len) break;
    }
    return total;
}

size_t md_parse_reference_definitions(md_parser *p, yamd_md_node *paragraph) {
    return md_parse_reference_definitions_text(p, paragraph->literal, paragraph->literal_len);
}
