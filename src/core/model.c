/* See core/model.h for what this layer is for and why the seam rule is what it
 * is. Everything here is a pure function of the tree and the source bytes. */
#include "core/model.h"
#include "core/image_md.h"

#include "core/font.h"
#include "core/grapheme.h"
#include "core/md.h"

#include <stdlib.h>
#include <string.h>

void yamd_atoms_init(yamd_atoms *atoms) {
    if (!atoms) return;
    atoms->items = NULL;
    atoms->count = 0;
    atoms->cap = 0;
}

void yamd_atoms_free(yamd_atoms *atoms) {
    if (!atoms) return;
    free(atoms->items);
    atoms->items = NULL;
    atoms->count = 0;
    atoms->cap = 0;
}

static int atoms_grow(yamd_atoms *atoms) {
    int cap = atoms->cap ? atoms->cap * 2 : 16;
    yamd_atom *items = (yamd_atom *)realloc(atoms->items, (size_t)cap * sizeof *items);
    if (!items) return -1;
    atoms->items = items;
    atoms->cap = cap;
    return 0;
}

/* An empty atom covers nothing, so it is never emitted: emitting one would put
 * a zero-length entry in a sequence whose whole contract is "the ranges tile the
 * block", and the cover check would have to special-case it. */
static int atom_push(yamd_atoms *atoms, yamd_atom_kind kind, size_t start, size_t end,
                     const char *text, size_t text_len, unsigned style,
                     const yamd_md_node *node) {
    yamd_atom *item;
    if (end <= start) return 0;
    if (atoms->count == atoms->cap && atoms_grow(atoms)) return -1;
    item = &atoms->items[atoms->count++];
    item->kind = kind;
    item->start = start;
    item->end = end;
    item->text = text;
    item->text_len = text_len;
    item->style = style;
    item->node = node;
    return 0;
}

/* The inline style a node adds to its parent's. This must say the same thing as
 * lay_inline_style in core/layout.c: two answers to "what style is bold" would
 * draw text the model then refuses to find under the caret. The layout starts
 * consuming atoms in M4's text view, at which point this becomes the only
 * answer and that copy goes away. */
static unsigned model_inline_style(unsigned style, yamd_md_type type) {
    switch (type) {
    case YAMD_MD_STRONG: return style | YAMD_FONT_BOLD;
    case YAMD_MD_EMPH: return style | YAMD_FONT_ITALIC;
    case YAMD_MD_CODE: return style | YAMD_FONT_MONO;
    case YAMD_MD_DEL: return style | YAMD_FONT_STRIKE;
    case YAMD_MD_HIGHLIGHT: return style | YAMD_FONT_HIGHLIGHT;
    case YAMD_MD_LINK: return style | YAMD_FONT_LINK;
    default: return style;
    }
}

/* For a leaf whose display text is its own source: a code block, an HTML block,
 * a front matter region. Not NUL-terminated, so the length comes back too. */
static const char *model_slice(const char *src, size_t src_len, size_t start, size_t end,
                               size_t *out_len) {
    if (!src || start >= src_len) {
        *out_len = 0;
        return NULL;
    }
    if (end > src_len) end = src_len;
    *out_len = end - start;
    return src + start;
}

static int model_push_text(yamd_atoms *out, const char *src, size_t src_len, size_t start,
                           size_t end, const char *text, size_t text_len, unsigned style,
                           const yamd_md_node *node) {
    if (!text) text = model_slice(src, src_len, start, end, &text_len);
    return atom_push(out, YAMD_ATOM_TEXT, start, end, text, text_len, style, node);
}

/* A task item's marker range is `- [ ] `, and the checkbox in it is an object
 * the reader can click, not a character. The parser records the state on the
 * item (`task`) but not where the box is, so the box is found in the marker
 * bytes - the only place a `[ ]`/`[x]` can be, since the item's content does not
 * start until after it. */
static int model_emit_seam(const char *src, size_t src_len, size_t start, size_t end,
                           const yamd_md_node *owner, yamd_atoms *out) {
    if (owner->type == YAMD_MD_ITEM && owner->task && end > start + 2 && src) {
        size_t i;
        for (i = start; i + 2 < end && i + 2 < src_len; i++) {
            if (src[i] == '[' && (src[i + 1] == ' ' || src[i + 1] == 'x' || src[i + 1] == 'X') &&
                src[i + 2] == ']') {
                if (i > start && atom_push(out, YAMD_ATOM_MARK, start, i, NULL, 0, 0, owner))
                    return -1;
                if (atom_push(out, YAMD_ATOM_WIDGET, i, i + 3, NULL, 0, 0, owner)) return -1;
                if (i + 3 < end) {
                    if (atom_push(out, YAMD_ATOM_MARK, i + 3, end, NULL, 0, 0, owner)) return -1;
                }
                return 0;
            }
        }
    }
    return atom_push(out, YAMD_ATOM_MARK, start, end, NULL, 0, 0, owner);
}

static int model_emit(const char *src, size_t src_len, const yamd_md_node *node, unsigned style,
                      yamd_atoms *out) {
    const yamd_md_node *child;
    size_t cursor;

    style = model_inline_style(style, node->type);

    switch (node->type) {
    case YAMD_MD_HTML_INLINE: {
        const char *tag = node->literal;
        size_t tag_len = node->literal_len;
        yamd_img_tag parsed;
        if ((!tag || tag_len == 0) && src && node->start < src_len) {
            tag = src + node->start;
            tag_len = (node->end < src_len ? node->end : src_len) - node->start;
        }
        if (tag && yamd_img_tag_parse(tag, tag_len, &parsed))
            return atom_push(out, YAMD_ATOM_WIDGET, node->start, node->end, NULL, 0, style, node);
        return model_push_text(out, src, src_len, node->start, node->end, node->literal,
                               node->literal_len, style, node);
    }
    case YAMD_MD_TEXT:
        return model_push_text(out, src, src_len, node->start, node->end, node->literal,
                               node->literal_len, style, node);
    case YAMD_MD_CODE: {
        /* The node's range holds its backticks; the content does not. The count
         * is read from the source rather than stored because the parser keeps
         * only the stripped literal, and CommonMark guarantees the closing run
         * is as long as the opening one. */
        size_t ticks = 0;
        while (src && node->start + ticks < node->end && node->start + ticks < src_len &&
               src[node->start + ticks] == '`')
            ticks++;
        if (ticks > 0 && node->end - node->start >= ticks * 2 && src) {
            if (atom_push(out, YAMD_ATOM_MARK, node->start, node->start + ticks, NULL, 0, style,
                          node))
                return -1;
            if (model_push_text(out, src, src_len, node->start + ticks, node->end - ticks,
                                node->literal, node->literal_len, style, node))
                return -1;
            return atom_push(out, YAMD_ATOM_MARK, node->end - ticks, node->end, NULL, 0, style,
                             node);
        }
        return model_push_text(out, src, src_len, node->start, node->end, node->literal,
                               node->literal_len, style, node);
    }
    case YAMD_MD_SOFTBREAK:
        /* A soft break reads as a space (CommonMark §6.7). The bytes behind it
         * may hold more than the break - inside a block quote the next line's
         * `> ` maps here too - so it stays one marker and shows one space. */
        return atom_push(out, YAMD_ATOM_MARK, node->start, node->end, " ", 1, style, node);
    case YAMD_MD_LINEBREAK:
        return atom_push(out, YAMD_ATOM_MARK, node->start, node->end, NULL, 0, style, node);
    case YAMD_MD_SUB:
    case YAMD_MD_SUP: {
        /* A leaf whose source is one '~' or '^' on each side of its literal:
         * MARK / TEXT / MARK tiles the node, hides the delimiters when rendered
         * and shows them again when the caret enters the script. */
        if (src && node->end - node->start >= 3) {
            if (atom_push(out, YAMD_ATOM_MARK, node->start, node->start + 1, NULL, 0, style,
                          node))
                return -1;
            if (model_push_text(out, src, src_len, node->start + 1, node->end - 1,
                                node->literal, node->literal_len,
                                style | (node->type == YAMD_MD_SUB ? YAMD_FONT_SUB
                                                                   : YAMD_FONT_SUP),
                                node))
                return -1;
            return atom_push(out, YAMD_ATOM_MARK, node->end - 1, node->end, NULL, 0, style,
                             node);
        }
        return model_push_text(out, src, src_len, node->start, node->end, node->literal,
                               node->literal_len, style, node);
    }
    case YAMD_MD_IMAGE:
    case YAMD_MD_MATH_INLINE:
    case YAMD_MD_FOOTNOTE_REF:
    case YAMD_MD_MATH_BLOCK:
    case YAMD_MD_DIAGRAM_BLOCK:
    case YAMD_MD_THEMATIC_BREAK:
        /* Drawn as an object. The image's alt text and the formula's tree are
         * not part of the rendered state, so the atom swallows them whole -
         * that is also what makes "select the picture" one atom wide. */
        return atom_push(out, YAMD_ATOM_WIDGET, node->start, node->end, NULL, 0, style, node);
    case YAMD_MD_HTML_BLOCK: {
        size_t ts = 0, te = 0;
        if (src && yamd_img_tag_block_range(src, node->start, node->end, &ts, &te)) {
            if (ts > node->start &&
                atom_push(out, YAMD_ATOM_MARK, node->start, ts, NULL, 0, style, node))
                return -1;
            if (atom_push(out, YAMD_ATOM_WIDGET, ts, te, NULL, 0, style, node)) return -1;
            if (te < node->end &&
                atom_push(out, YAMD_ATOM_MARK, te, node->end, NULL, 0, style, node))
                return -1;
            return 0;
        }
        return model_push_text(out, src, src_len, node->start, node->end, NULL, 0, style, node);
    }
    case YAMD_MD_CODE_BLOCK:
    case YAMD_MD_FRONT_MATTER:
        /* Shown as its own source, fences included: a code block is always in its
         * editing state (docs/03 §3.5.1), so hiding the fence would hide bytes
         * the reader is editing. */
        return model_push_text(out, src, src_len, node->start, node->end, NULL, 0, style, node);
    default:
        break;
    }

    cursor = node->start;
    for (child = node->first_child; child; child = child->next) {
        if (child->end <= child->start) continue;
        if (child->start < cursor) continue; /* overlap; the cover check reports it */
        if (child->start > cursor) {
            if (model_emit_seam(src, src_len, cursor, child->start, node, out)) return -1;
        }
        if (model_emit(src, src_len, child, style, out)) return -1;
        if (child->end > cursor) cursor = child->end;
    }
    if (cursor < node->end) {
        if (model_emit_seam(src, src_len, cursor, node->end, node, out)) return -1;
    }
    return 0;
}

/* How many source bytes the character at `src_at` was spelled with. Most atoms
 * take the quick path: their range is exactly their text, so one text byte came
 * from one source byte. The other two spellings are CommonMark's: a backslash
 * escape is two bytes for one character, and an entity is everything up to and
 * including its semicolon. Both are read from the source rather than stored,
 * because the parser keeps only the decoded literal. */
static size_t model_char_src_len(const char *src, size_t src_len, const yamd_atom *atom,
                                 size_t src_at, size_t text_len) {
    size_t i;
    if (atom->end - atom->start == atom->text_len) return text_len;
    if (!src || src_at >= src_len || src_at >= atom->end) return text_len;
    /* The bound on the entity scan is a policy, not an array bound: no entity
     * name is longer than this, and an unterminated "&" must not turn one
     * character into the rest of the block. */
    if (src[src_at] == '&') {
        for (i = src_at + 1; i < atom->end && i < src_len && i - src_at <= 32; i++) {
            if (src[i] == ';') return i - src_at + 1;
        }
    }
    if (src[src_at] == '\\' && src_at + 1 < atom->end) return 2;
    /* A run of spaces folds to one space in inline text: map that single space
     * character to the whole source space run. */
    if (src[src_at] == ' ') {
        size_t q = src_at + 1;
        while (q < atom->end && q < src_len && src[q] == ' ') q++;
        return q - src_at;
    }
    return text_len;
}

int yamd_atom_next(const char *src, size_t src_len, const yamd_atom *atom, size_t *text_at,
                   size_t *src_at, yamd_atom_char *out) {
    size_t t, s, next_t, next_s;

    if (!atom || !atom->text || !text_at || !src_at) return 0;
    t = *text_at;
    s = *src_at;
    if (t >= atom->text_len) return 0;
    next_t = yamd_grapheme_next(atom->text, atom->text_len, t);
    if (next_t <= t) next_t = t + 1;
    if (s >= atom->end) return -1;
    next_s = s + model_char_src_len(src, src_len, atom, s, next_t - t);
    if (next_s > atom->end) next_s = atom->end;
    if (out) {
        out->text_at = t;
        out->text_len = next_t - t;
        out->src_at = s;
        out->src_len = next_s - s;
    }
    *text_at = next_t;
    *src_at = next_s;
    return 1;
}

int yamd_model_block(const yamd_md_document *doc, const yamd_md_node *block, yamd_atoms *out) {
    size_t src_len = 0;
    const char *src;
    if (!doc || !block || !out) return -1;
    yamd_md_settle_node((yamd_md_document *)doc, (yamd_md_node *)block);
    src = yamd_md_source(doc, &src_len);
    return model_emit(src, src_len, block, YAMD_FONT_REGULAR, out);
}

int yamd_atoms_cover(const yamd_atoms *atoms, size_t start, size_t end, yamd_atom_gap *out) {
    size_t cursor = start;
    int i;
    if (!atoms) return -1;
    for (i = 0; i < atoms->count; i++) {
        const yamd_atom *a = &atoms->items[i];
        if (a->start > cursor) {
            /* A hole: the bytes between cursor and a->start have no atom. */
            if (out) {
                out->at = cursor;
                out->overlap = 0;
            }
            return 1;
        }
        if (a->start < cursor) {
            /* Two atoms claim the same bytes - the one behind starts before the
             * cover reached it. */
            if (out) {
                out->at = a->start;
                out->overlap = 1;
            }
            return 1;
        }
        cursor = a->end;
    }
    if (cursor != end) {
        /* Short of the end, or past it: an atom that runs out of its block would
         * let a caret land in the next block's bytes, which is just as wrong as
         * a hole. */
        if (out) {
            out->at = cursor < end ? cursor : end;
            out->overlap = 0;
        }
        return 1;
    }
    return 0;
}

int yamd_model_check(yamd_md_document *doc, yamd_model_violation *out) {
    yamd_atoms atoms;
    int i, count, result = 0;

    if (!doc) return -1;
    yamd_atoms_init(&atoms);
    count = yamd_md_block_count(doc);
    for (i = 0; i < count && result == 0; i++) {
        size_t start = 0, end = 0;
        yamd_md_node *block = yamd_md_block_at(doc, i, &start, &end);
        if (!block) continue;
        if (yamd_md_ensure_inlines(doc, block) != 0) {
            result = -1;
            break;
        }
        atoms.count = 0;
        if (yamd_model_block(doc, block, &atoms) != 0) {
            result = -1;
            break;
        }
        {
            yamd_atom_gap gap;
            result = yamd_atoms_cover(&atoms, start, end, &gap);
            if (result > 0 && out) {
                out->block = block;
                out->gap = gap;
            }
        }
    }
    yamd_atoms_free(&atoms);
    return result;
}
